// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/spellarea/spell_area_module.h"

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
#include "modules/spellarea/foot_rings.h"
#include "modules/spellarea/spell_area.h"
#include "modules/tbc/tbc_module.h"
#include "platform/platform.h"

namespace pstf::spellarea {
namespace {

struct Settings {
  bool on = false;
  bool dim = true;  // the ground outside goes dark; else only the glow inside
  int dark = 45;  // %
  bool marks = true;
  bool single = true;  // a ring under the one creature a spell, an item or an attack is aimed at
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
// The one creature aimed at, when there is no area ([spellarea] single).
struct Single {
  int32_t id = -1;
  RingTone tone = RingTone::Foe;
  std::string what;  // the SPL or ITM, "" = an attack
};
Single g_single, g_single_last;
float g_single_alpha = 0;
uint64_t g_single_frames = 0;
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
  if (!g_res) g_res = std::make_unique<GameRes>(plat::GameDir().wstring());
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
  bool hostile = false;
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
    out.target = a.target, out.range = a.range, projectile = a.projectile, spell = a.casts, out.hostile = a.hostile;
    if (a.casts_level > 0) out.level = a.casts_level;
  }
  if (!spell.empty()) {
    const SpellFacts* f = Res().Spell(spell);
    if (!f) return out;
    projectile = f->ProjectileAt(out.level);
    out.hostile = (f->flags & kSpellHostile) != 0;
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
  if (const tbc::TurnAim t = tbc::TurnUndeadAim(); t.priest != -1) {
    engine::SpriteInfo me;
    if (!engine::GetSprite(t.priest, &me)) return s;
    s.on = true, s.caster = t.priest, s.res = "Turn Undead";
    s.area.circles.push_back({{me.x, me.y}, t.reach});
    for (int32_t id : t.takes) s.taken.push_back({id, false});
    return s;
  }
  const std::vector<int32_t> party = engine::PartyIds();
  if (engine::GameCursorState() != 0 && AimsASpell(engine::GameCursorMode()) && !engine::CursorOverUi()) {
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

// The one creature the spell, item or attack under the mouse is for.
Single LookSingle() {
  Single out;
  const auto aimed = [&out](int32_t caster, const engine::AimedUse& u, int32_t at) {
    engine::SpriteInfo me, t;
    const Use use = UseOf(caster, u);
    if (u.kind == engine::AimedUse::None || use.row || !AimsAtOne(use.target)) return false;
    if (at == -1 || !engine::GetSprite(at, &t) || !engine::GetSprite(caster, &me) || t.area != me.area) return false;
    out.id = at, out.what = u.res, out.tone = SingleTone((t.ea <= 30) == (me.ea <= 30), use.hostile);
    return true;
  };
  if (g_fake.on) {
    engine::AimedUse u;
    u.kind = Res().Spell(g_fake.res) ? engine::AimedUse::Spell : engine::AimedUse::Item, u.res = g_fake.res;
    aimed(g_fake.caster, u, g_fake.target);
    return out;
  }
  if (engine::GameCursorState() != 0 && AimsASpell(engine::GameCursorMode())) {
    if (engine::CursorOverUi()) return out;
    const int32_t picked = engine::PickedId();
    if (picked == -1) return out;
    for (int32_t id : engine::PartyIds())
      if (engine::IsSelected(id) && aimed(id, engine::AimedUseOf(id), picked)) return out;
    return out;
  }
  out.id = tbc::AttackAim();
  return out;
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
  const uint32_t now = plat::Ticks32();
  const float dt = g_ms ? std::min(0.1f, float(now - g_ms) / 1000.0f) : 0.016f;
  g_ms = now;
  g_now = Active() && !engine::CinematicCamera() ? Look() : Shown{};
  LogChange();
  if (g_now.on) g_last = g_now;
  g_alpha = std::clamp(g_alpha + (g_now.on ? dt / 0.12f : -dt / 0.16f), 0.0f, 1.0f);
  g_single = Active() && g_set.single && !g_now.on && !engine::CinematicCamera() ? LookSingle() : Single{};
  static int32_t told = -1;
  if (g_single.id != told) {
    told = g_single.id;
    if (told != -1) Log("spellarea: ring under %d: %s", told, g_single.what.empty() ? "attack" : g_single.what.c_str());
  }
  if (g_single.id != -1) g_single_last = g_single;
  g_single_alpha = std::clamp(g_single_alpha + (g_single.id != -1 ? dt / 0.12f : -dt / 0.16f), 0.0f, 1.0f);
  if (g_alpha > 0 || g_single_alpha > 0) engine::ArmWorldComposite();
  if (g_alpha <= 0) g_last = Shown{};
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

void DrawSingle() {
  if (!Active() || g_single_alpha <= 0 || g_single_last.id == -1) return;
  const float shown = engine::SceneShown(engine::WorldPassArea());
  if (shown < 0.04f) return;
  std::vector<engine::PathMarkDraw> marks;
  AddFootRing(&marks, g_single_last.id, g_single_last.tone, g_single_alpha * shown);
  if (!marks.empty()) ++g_single_frames;
  DrawFootRings(marks, float(plat::Ticks32() % 3600000u) / 1000.0f);
}

void DrawFloor() {
  DrawSingle();
  if (!Active() || g_alpha <= 0 || !g_last.on) return;
  const float shown = engine::SceneShown(engine::WorldPassArea());
  if (shown < 0.04f) return;
  ++g_frames;
  const Pos at = g_last.area.poly.empty() ? g_last.area.circles.front().at : g_last.area.poly.front();
  const float night = NightAt(at.x, at.y), a = g_alpha * shown, t = float(plat::Ticks32() % 3600000u) / 1000.0f;
  float rgb[3];
  ToneOf(g_last, night, rgb);
  if (!engine::DrawAreaGlow(Ground(g_last.area), rgb, g_set.dim ? 0.35f : 1.0f, a, t)) return Failed();
  if (!g_set.marks) return;
  std::vector<engine::PathMarkDraw> marks;
  for (const Taken& k : g_last.taken)
    AddFootRing(&marks, k.id, !k.friendly ? RingTone::Foe : Helps(g_last.area) ? RingTone::Helped : RingTone::Friend, a);
  DrawFootRings(marks, t);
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
  if (id == "spellarea.single") g_set.single = v != 0;
  Log("spellarea: %.*s = %d", static_cast<int>(id.size()), id.data(), v);
}

bool EnvOn(const char* name) {
  return plat::EnvVar(name).rfind("1", 0) == 0;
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

// PSTF_TargetRing() -> creature with the ring of a single target (-1 none), its colour 0 foe 1 friend 2 helped, SPL / ITM ("" = an
// attack), frames one was drawn.
int __cdecl LuaTargetRing(engine::LuaState* L) {
  engine::LuaPushNumber(L, g_single.id);
  engine::LuaPushNumber(L, static_cast<int>(g_single.tone));
  engine::LuaPushString(L, g_single.what.c_str());
  engine::LuaPushNumber(L, double(g_single_frames));
  return 4;
}

}  // namespace

void RegisterSpellAreaProbes() {
  dev::AddLuaFunction("PSTF_TargetRing", &LuaTargetRing);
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
  s.single = IniBool(ini, "spellarea.single", true);
  if (!s.on) return false;  // nothing hooked: the options windows say it starts with the next launch
  if (!engine::HudAvailable() || !engine::ReachAvailable() || !engine::InstallWorldPreDraw(&PreDraw) ||
      !engine::InstallWorldFloor(&DrawFloor) || !engine::InstallWorldPostDraw(&DrawOver)) {
    Log("spellarea: off, the engine's bytes differ from the manifest");
    return false;
  }
  g_set = s;
  for (const char* id : {"spellarea.preview", "spellarea.dim_outside", "spellarea.dark", "spellarea.marks", "spellarea.single"}) RegisterLive(id, &Apply);
  Log("spellarea: preview on, dim_outside %d, dark %d %%, marks %d, %d areas known", s.dim, s.dark, s.marks, static_cast<int>(std::size(kAreas)));
  return true;
}

}  // namespace pstf::spellarea
