// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/spellarea/spell_area_module.h"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/gameres.h"
#include "core/live_options.h"
#include "core/log.h"
#include "core/tick.h"
#include "engine/area_search.h"
#include "engine/combat.h"
#include "engine/gl_world.h"
#include "engine/frame.h"
#include "engine/lua.h"
#include "engine/reach.h"
#include "engine/render.h"
#include "engine/soft_draw.h"
#include "engine/sprites.h"
#include "engine/ui_point.h"
#include "modules/dev/lua_bridge.h"
#include "modules/spellarea/spell_area.h"

namespace pstf::spellarea {
namespace {

struct Settings {
  bool on = false;
  bool dim = true;  // the ground outside goes dark; else only the glow inside
  int dark = 45;  // %
  bool marks = true;
} g_set;

struct Taken {
  int32_t id = -1;
  bool friendly = false;  // on the caster's side
};
// What is shown now.
struct Shown {
  bool on = false;
  int32_t caster = -1;
  std::string res;
  Area area;
  std::vector<Taken> taken;
} g_now;
Shown g_last;          // fades out after the aim is over
float g_alpha = 0;
uint32_t g_ms = 0;
uint64_t g_frames = 0;  // drawn frames (probe)
bool g_draw_failed = false;

// PSTF_SpellAreaAim: a test's aim instead of the mouse.
struct Fake {
  bool on = false;
  int32_t caster = -1, target = -1;
  std::string res;
  Pos at;
} g_fake;

std::unique_ptr<GameRes> g_res;
std::map<int, AreaRow> g_pro;  // areas read from .PRO files (radius 0 = none)

GameRes& Res() {
  if (!g_res) {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring dir(path);
    g_res = std::make_unique<GameRes>(dir.substr(0, dir.find_last_of(L'\\')));
  }
  return *g_res;
}

// PROJECTL.IDS is only read by the engine for projectiles it has no class for; the one PST:EE item of that kind and other mods'
// spells find their file through it.
const AreaRow* ProArea(int projectile) {
  const auto it = g_pro.find(projectile);
  if (it != g_pro.end()) return it->second.radius ? &it->second : nullptr;
  AreaRow row{};
  const std::vector<uint8_t> ids = Res().Read("PROJECTL", kResIds);
  const std::string name = ProjectileName(std::string(ids.begin(), ids.end()), projectile);
  if (!name.empty() && AreaFromPro(Res().Read(name, kResPro), &row))
    Log("spellarea: projectile %d (%s): radius %d from its .PRO file", projectile, name.c_str(), row.radius);
  row.projectile = projectile;
  const AreaRow& kept = g_pro[projectile] = row;
  return kept.radius ? &kept : nullptr;
}
const AreaRow* RowOf(int projectile) {
  if (const AreaRow* r = FindArea(projectile)) return r;
  return IsSingle(projectile) ? nullptr : ProArea(projectile);
}

struct Use {
  const AreaRow* row = nullptr;
  int level = 1;
  int target = 0;  // the ability's target type
  int range = 0;
};
Use UseOf(int32_t caster, const engine::AimedUse& u) {
  Use out;
  if (u.kind == engine::AimedUse::None) return out;
  out.level = engine::WizardCasterLevel(caster);
  std::string spell = u.res;
  int projectile = 0;
  if (u.kind == engine::AimedUse::Item) {
    const ItemFacts* f = Res().Item(u.res);
    if (!f || u.ability < 0 || u.ability >= static_cast<int>(f->abilities.size())) return out;
    const ItemAbility& a = f->abilities[static_cast<size_t>(u.ability)];
    out.target = a.target, out.range = a.range, projectile = a.projectile, spell = a.casts;
    if (a.casts_level > 0) out.level = a.casts_level;
  }
  if (!spell.empty()) {
    const SpellFacts* f = Res().Spell(spell);
    if (!f) return out;
    projectile = f->ProjectileAt(out.level);
    if (u.kind == engine::AimedUse::Spell) out.target = f->target, out.range = f->range;
  }
  out.row = FindAreaOfSpell(spell);
  if (!out.row) out.row = RowOf(projectile);
  return out;
}

void FindTaken(Shown* s) {
  s->taken.clear();
  engine::SpriteInfo me;
  if (!engine::GetSprite(s->caster, &me)) return;
  std::vector<Circle> centres = s->area.circles;
  for (const auto& c : engine::AllSprites()) {
    if (c.area != me.area || !c.alive || !c.renderable) continue;
    const Creature who{c.ea, static_cast<uint8_t>(std::max(0, engine::CreatureGeneral(c.id))), c.id == s->caster,
                       static_cast<uint8_t>(std::max(0, engine::SpriteGender(c.id))), engine::DerivedStat(c.id, 38 /* STATS.IDS INT */)};
    if (!Takes(s->area.who, s->area.only, me.ea, who)) continue;
    bool in = false;
    if (!s->area.poly.empty()) in = Inside(s->area, {c.x, c.y});  // GetAllInPoly looks at no walls
    for (const Circle& k : centres)
      if (!in && InCircle(k, {c.x, c.y})) in = !s->area.sight || engine::SeesPoint(s->caster, k.at.x, k.at.y, c.x, c.y, k.r);
    if (in) s->taken.push_back({c.id, (c.ea <= 30) == (me.ea <= 30)});
  }
}

bool Show(Shown* s, int32_t caster, const engine::AimedUse& u, const Use& use, Pos at) {
  engine::SpriteInfo me;
  if (!use.row || !engine::GetSprite(caster, &me)) return false;
  s->on = true, s->caster = caster, s->res = u.res;
  s->area = AreaOf(*use.row, {me.x, me.y}, at, use.level, std::max(0, engine::CreatureFacing(caster)));
  if (s->area.empty()) return s->on = false;
  FindTaken(s);
  return true;
}

// The spell or item the player holds over the world, or a party member's cast that has no aiming of its own (on itself).
Shown Look() {
  Shown s;
  if (g_fake.on) {
    engine::AimedUse u;
    u.kind = engine::AimedUse::Spell, u.res = g_fake.res;
    if (!Res().Spell(u.res)) u.kind = engine::AimedUse::Item;
    engine::SpriteInfo t;
    Pos at = g_fake.at;
    if (g_fake.target != -1 && engine::GetSprite(g_fake.target, &t)) at = {t.x, t.y};
    Show(&s, g_fake.caster, u, UseOf(g_fake.caster, u), at);
    return s;
  }
  const std::vector<int32_t> party = engine::PartyIds();
  constexpr int kModeAttack = 12, kModeTalk = 18, kModePick = 24, kModeThief = 28;  // CGameSprite::OnActionButton win 1403D52D0
  const int mode = engine::GameCursorMode();
  if (engine::GameCursorState() != 0 && mode != kModeAttack && mode != kModeTalk && mode != kModePick && mode != kModeThief &&
      !engine::CursorOverUi()) {
    Pos at;
    if (engine::CursorWorld(&at.x, &at.y)) {
      engine::SpriteInfo t;
      const int32_t picked = engine::PickedId();
      const bool on_someone = picked != -1 && engine::GetSprite(picked, &t);
      for (int32_t id : party) {
        if (!engine::IsSelected(id)) continue;
        const engine::AimedUse u = engine::AimedUseOf(id);
        const Use use = UseOf(id, u);
        if (!use.row) continue;
        if (use.target == 1 && !on_someone && use.row->centre == Centre::Aim) continue;  // it needs a creature
        if (Show(&s, id, u, use, on_someone ? Pos{t.x, t.y} : at)) return s;
      }
    }
  }
  for (int32_t id : party) {
    const engine::AimedUse u = engine::OrderedUseOf(id);
    if (u.kind == engine::AimedUse::None) continue;
    const Use use = UseOf(id, u);
    engine::SpriteInfo me;
    if (use.row && (use.target == 5 || use.target == 7) && engine::GetSprite(id, &me) && Show(&s, id, u, use, {me.x, me.y})) return s;
  }
  return s;
}

std::string TakenText(const Shown& s) {
  std::string out;
  char b[16];
  for (const Taken& t : s.taken) std::snprintf(b, sizeof b, "%s%X%s", out.empty() ? "" : " ", static_cast<unsigned>(t.id), t.friendly ? "+" : ""), out += b;
  return out;
}

void LogChange() {
  static std::string last;
  std::string say;
  if (g_now.on) {
    char b[128];
    if (!g_now.area.poly.empty()) std::snprintf(b, sizeof b, "cone");
    else std::snprintf(b, sizeof b, "%d circle(s) r %d", static_cast<int>(g_now.area.circles.size()), g_now.area.circles.front().r);
    say = g_now.res + " by " + std::to_string(g_now.caster) + ": " + b + ", takes " + (g_now.taken.empty() ? "nobody" : TakenText(g_now));
  }
  if (say == last) return;
  last = say;
  if (!say.empty()) Log("spellarea: shows %s", say.c_str());
}

bool Active() { return g_set.on && !g_draw_failed; }

void PreDraw() {
  const uint32_t now = GetTickCount();
  const float dt = g_ms ? std::min(0.1f, float(now - g_ms) / 1000.0f) : 0.016f;
  g_ms = now;
  g_now = Active() && !engine::CinematicCamera() ? Look() : Shown{};
  LogChange();
  if (g_now.on) g_last = g_now;
  g_alpha = std::clamp(g_alpha + (g_now.on ? dt / 0.12f : -dt / 0.16f), 0.0f, 1.0f);
  if (g_alpha > 0) engine::ArmWorldComposite();
  else g_last = Shown{};
}

engine::GroundArea Ground(const Area& a) {
  engine::GroundArea g;
  for (const Circle& c : a.circles) {
    if (g.circles == 8) break;
    g.x[g.circles] = float(c.at.x), g.y[g.circles] = float(c.at.y), g.r[g.circles] = float(c.r);
    ++g.circles;
  }
  if (a.poly.size() == 3) {
    g.triangle = true;
    for (int i = 0; i < 3; ++i) g.px[i] = float(a.poly[size_t(i)].x), g.py[i] = float(a.poly[size_t(i)].y);
  }
  return g;
}

// Embers for what harms, blood red where friends would be hit too, verdigris for what helps.
void ToneOf(const Shown& s, float night, float rgb[3]) {
  static const float kEmber[3] = {1.0f, 0.66f, 0.28f}, kBlood[3] = {0.95f, 0.24f, 0.13f}, kVerdigris[3] = {0.36f, 0.80f, 0.62f};
  bool hurts_friend = false;
  for (const Taken& t : s.taken) hurts_friend |= t.friendly;
  const float* c = Helps(s.area) ? kVerdigris : hurts_friend ? kBlood : kEmber;
  // the lighting pass takes the floor and this light on it into moonlight at night: less green and blue puts the colour back
  rgb[0] = c[0], rgb[1] = c[1] * (1.0f - 0.34f * night), rgb[2] = c[2] * (1.0f - 0.40f * night);
}
float NightAt(int x, int y) {
  float tint[3] = {1, 1, 1};
  engine::SceneTint(engine::WorldPassArea(), x, y, tint);
  return std::clamp((1.0f - tint[0]) / 0.5f, 0.0f, 1.0f);
}

void Failed() {
  g_draw_failed = true;
  Log("spellarea: the area shader is not available; spell areas are off");
}

void DrawFloor() {
  if (!Active() || g_alpha <= 0 || !g_last.on) return;
  const float shown = engine::SceneShown(engine::WorldPassArea());
  if (shown < 0.04f) return;
  ++g_frames;
  const Pos at = g_last.area.poly.empty() ? g_last.area.circles.front().at : g_last.area.poly.front();
  const float night = NightAt(at.x, at.y), a = g_alpha * shown, t = float(GetTickCount() % 3600000u) / 1000.0f;
  float rgb[3];
  ToneOf(g_last, night, rgb);
  if (!engine::DrawAreaGlow(Ground(g_last.area), rgb, g_set.dim ? 0.35f : 1.0f, a, t)) return Failed();
  if (!g_set.marks) return;
  std::vector<engine::PathMarkDraw> marks;
  for (const Taken& k : g_last.taken) {
    const bool helps = Helps(g_last.area) && k.friendly;
    engine::SpriteInfo s;
    if (!engine::GetSprite(k.id, &s) || !s.renderable) continue;
    if (!k.friendly && engine::PartyVisBits(k.id) == 0) continue;  // in the fog: the ring would give it away
    int x = s.x, y = s.y;
    engine::InterpDrawPos(k.id, &x, &y);
    const float n = NightAt(x, y);
    const float c[3] = {helps ? 0.36f : 1.0f, (helps ? 0.86f : k.friendly ? 0.20f : 0.72f) * (1.0f - 0.34f * n),
                        (helps ? 0.66f : k.friendly ? 0.12f : 0.32f) * (1.0f - 0.40f * n)};
    marks.push_back({engine::PathMark::Ring, float(x), float(y), 27.0f, {c[0], c[1], c[2]}, a});
  }
  engine::DrawPathMarks(marks.data(), static_cast<int>(marks.size()), t);
}

void DrawOver() {
  if (!Active() || !g_set.dim || g_alpha <= 0 || !g_last.on) return;
  const float shown = engine::SceneShown(engine::WorldPassArea());
  if (shown < 0.04f) return;
  if (!engine::DrawAreaShade(Ground(g_last.area), float(g_set.dark) / 100.0f * g_alpha * shown)) Failed();
}

void Apply(std::string_view id, int v) {
  if (id == "spellarea.preview") g_set.on = v != 0;
  if (id == "spellarea.dim_outside") g_set.dim = v != 0;
  if (id == "spellarea.dark") g_set.dark = std::clamp(v, 10, 80);
  if (id == "spellarea.marks") g_set.marks = v != 0;
  Log("spellarea: %.*s = %d", static_cast<int>(id.size()), id.data(), v);
}

bool EnvOn(const char* name) {
  char v[8] = {};
  return GetEnvironmentVariableA(name, v, sizeof v) > 0 && v[0] == '1';
}

std::vector<engine::AreaSearch> g_searches;  // since the last PSTF_AreaSearches()

void LogSearches(uint64_t) {
  for (auto& s : engine::TakeAreaSearches()) {
    Log("spellarea: engine search: %s", engine::DescribeAreaSearch(s).c_str());
    if (g_searches.size() < 256) g_searches.push_back(std::move(s));
  }
}

// PSTF_AreaSearches() -> the engine's area searches since the last call, "circle x,y r N by RVA filter .. found ID ID;.."
// (env PSTF_AREA_LOG=1).
int __cdecl LuaAreaSearches(engine::LuaState* L) {
  std::string out;
  for (const auto& s : g_searches) out += engine::DescribeAreaSearch(s) + ";";
  g_searches.clear();
  engine::LuaPushString(L, out.c_str());
  return 1;
}

std::string AreaText(const Area& a) {
  std::string out;
  char b[64];
  for (const Circle& c : a.circles) std::snprintf(b, sizeof b, "circle %d,%d r %d;", c.at.x, c.at.y, c.r), out += b;
  if (!a.poly.empty()) {
    out += "poly";
    for (const Pos& p : a.poly) std::snprintf(b, sizeof b, " %d,%d", p.x, p.y), out += b;
    out += ";";
  }
  return out;
}

// PSTF_SpellArea() -> shown now, resref, "circle x,y r N;..", "ID ID+ .." it takes (+ = the caster's side), frames drawn, level.
int __cdecl LuaSpellArea(engine::LuaState* L) {
  engine::LuaPushNumber(L, g_now.on ? 1 : 0);
  engine::LuaPushString(L, g_now.res.c_str());
  engine::LuaPushString(L, AreaText(g_now.area).c_str());
  engine::LuaPushString(L, TakenText(g_now).c_str());
  engine::LuaPushNumber(L, double(g_frames));
  engine::LuaPushNumber(L, g_now.on ? engine::WizardCasterLevel(g_now.caster) : 0);
  return 6;
}

// PSTF_SpellAreaAim(caster, RES, x, y[, target]) shows RES aimed there (or at that creature) until PSTF_SpellAreaAim() ends it;
// -> has an area, the area, whom it takes (as PSTF_SpellArea).
int __cdecl LuaSpellAreaAim(engine::LuaState* L) {
  g_fake = Fake{};
  g_fake.caster = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  g_fake.res = engine::LuaStringArg(L, 2);
  g_fake.at = {static_cast<int>(engine::LuaNumberArg(L, 3, 0)), static_cast<int>(engine::LuaNumberArg(L, 4, 0))};
  g_fake.target = static_cast<int32_t>(engine::LuaNumberArg(L, 5, -1));
  g_fake.on = g_fake.caster != -1 && !g_fake.res.empty();
  const Shown s = g_fake.on && g_set.on ? Look() : Shown{};  // switched off: nothing, as for the mouse
  engine::LuaPushNumber(L, s.on ? 1 : 0);
  engine::LuaPushString(L, AreaText(s.area).c_str());
  engine::LuaPushString(L, TakenText(s).c_str());
  return 3;
}

}  // namespace

void RegisterSpellAreaProbes() {
  dev::AddLuaFunction("PSTF_AreaSearches", &LuaAreaSearches);
  dev::AddLuaFunction("PSTF_SpellArea", &LuaSpellArea);
  dev::AddLuaFunction("PSTF_SpellAreaAim", &LuaSpellAreaAim);
  if (!EnvOn("PSTF_AREA_LOG")) return;
  const bool ok = engine::InstallAreaSearchProbe() && AddTickHandler(&LogSearches, "area search log");
  Log("spellarea: engine area search log %s", ok ? "on" : "NOT installed (engine bytes differ)");
}

bool InstallSpellArea(const IniMap& ini) {
  Settings s;
  s.on = IniBool(ini, "spellarea.preview", false);
  s.dim = IniBool(ini, "spellarea.dim_outside", true);
  s.dark = std::clamp(IniInt(ini, "spellarea.dark", 45), 10, 80);
  s.marks = IniBool(ini, "spellarea.marks", true);
  if (!s.on) return false;  // nothing hooked: the options windows say it starts with the next launch
  if (!engine::HudAvailable() || !engine::ReachAvailable() || !engine::InstallWorldPreDraw(&PreDraw) ||
      !engine::InstallWorldFloor(&DrawFloor) || !engine::InstallWorldPostDraw(&DrawOver)) {
    Log("spellarea: off, the engine's bytes differ from the manifest");
    return false;
  }
  g_set = s;
  for (const char* id : {"spellarea.preview", "spellarea.dim_outside", "spellarea.dark", "spellarea.marks"}) RegisterLive(id, &Apply);
  Log("spellarea: preview on, dim_outside %d, dark %d %%, marks %d, %d areas known", s.dim, s.dark, s.marks, static_cast<int>(std::size(kAreas)));
  return true;
}

}  // namespace pstf::spellarea
