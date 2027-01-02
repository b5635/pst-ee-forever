// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/gore/gore_module.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "core/bleeding.h"
#include "core/hit_fx.h"
#include "core/config.h"
#include "core/live_options.h"
#include "core/log.h"
#include "engine/blood.h"
#include "engine/combat.h"
#include "engine/frame.h"
#include "engine/gl_world.h"
#include "engine/lua.h"
#include "engine/occlusion.h"
#include "engine/walls.h"
#include "engine/render.h"
#include "engine/sprites.h"
#include "modules/dev/lua_bridge.h"
#include "modules/net/net_bus.h"
#include "modules/gore/gore_logic.h"
#include "modules/gore/gore_shader.h"
#include "modules/lighting/lighting_logic.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::gore {
namespace {

constexpr unsigned kQuads = 0x0007, kBlend = 0x0BE2, kVertexShader = 0x8B31, kFragmentShader = 0x8B30,
                   kCompileStatus = 0x8B81, kLinkStatus = 0x8B82, kSrcAlpha = 0x0302, kOneMinusSrcAlpha = 0x0303,
                   kOne = 1, kFuncAdd = 0x8006, kScissor = 0x0C11, kDepth = 0x0B71, kCull = 0x0B44,
                   kStencil = 0x0B90, kAlphaTest = 0x0BC0, kTexture0 = 0x84C0, kTexture1 = 0x84C1,
                   kTex2D = 0x0DE1;

bool g_on = false;  // [gore] enabled

struct Settings {
  bool custom_blood = true, crits = true;
  float particle_scale = 1.5f;
  bool drips = true;
  bool spell_damage = true;  // a spell's "critical" bleeds by its damage (probe PSTF_GoreSpells)
  bool tint = true;  // blood, dust and chips as bright as the scene where they are (probe PSTF_GoreTint)
} g_set;

// Drips: bleeding creatures in view, their drop clocks and logged stages.
DripClock g_drips;
std::map<int32_t, int> g_drip_stage;  // logged whole drops/s of DripRate per creature
uint64_t g_drip_drops = 0;
int g_bleeding = 0;  // probe: bleeding creatures in view last frame

MaterialTable g_table;
Particles g_ps;
engine::Gl g_gl = {};
bool g_gl_loaded = false, g_gl_off = false;
unsigned g_prog = 0;
int g_u_target = -1, g_u_form = -1, g_u_owner = -1, g_u_occ = -1, g_u_occ_on = -1;
int g_u_walls = -1, g_u_wall_bits = -1;
engine::WallMask g_wall;
uint64_t g_area = 0;
uint64_t g_last_tick = 0;
// probes
uint64_t g_spell_crits = 0, g_drops = 0;
uint64_t g_events = 0, g_swallowed = 0, g_hits = 0, g_crits = 0, g_draws = 0;
std::string g_last_material = "-";
float g_last_tint[3] = {1, 1, 1};

unsigned Compile(unsigned type, const char* src) {
  const unsigned s = g_gl.CreateShader(type);
  g_gl.ShaderSource(s, 1, &src, nullptr);
  g_gl.CompileShader(s);
  int ok = 0;
  g_gl.GetShaderiv(s, kCompileStatus, &ok);
  if (!ok) {
    char buf[1024] = {};
    g_gl.GetShaderInfoLog(s, sizeof buf - 1, nullptr, buf);
    Log("gore: shader failed: %s", buf);
    return 0;
  }
  return s;
}

bool SetUpGl() {
  if (g_prog) return true;
  if (g_gl_off) return false;
  g_gl_off = true;
  if (!g_gl_loaded) {
    const std::string err = engine::LoadGl(&g_gl);
    if (!err.empty()) {
      Log("gore: drawing off, GL %s", err.c_str());
      return false;
    }
    g_gl_loaded = true;
  }
  if (!engine::EngineProgram(0)) {
    Log("gore: drawing off, the engine runs without shaders");
    return false;
  }
  const unsigned v = Compile(kVertexShader, kGoreVs), f = Compile(kFragmentShader, kGoreFs);
  if (!v || !f) return false;
  const unsigned p = g_gl.CreateProgram();
  g_gl.AttachShader(p, v);
  g_gl.AttachShader(p, f);
  g_gl.LinkProgram(p);
  g_gl.DeleteShader(v);
  g_gl.DeleteShader(f);
  int ok = 0;
  g_gl.GetProgramiv(p, kLinkStatus, &ok);
  if (!ok) {
    Log("gore: program link failed");
    return false;
  }
  g_prog = p;
  g_u_target = g_gl.GetUniformLocation(p, "u_target");
  g_u_form = g_gl.GetUniformLocation(p, "u_form");
  g_u_owner = g_gl.GetUniformLocation(p, "u_owner");
  g_u_occ = g_gl.GetUniformLocation(p, "u_occ");
  g_u_occ_on = g_gl.GetUniformLocation(p, "u_occ_on");
  g_u_walls = g_gl.GetUniformLocation(p, "u_walls");
  g_u_wall_bits = g_gl.GetUniformLocation(p, "u_wall_bits");
  g_gl_off = false;
  Log("gore: GL ready, program %u", p);
  return true;
}

// Once per drawn frame: the bleeding creatures in view drip onto the floor below them.
void UpdateDrips(uint64_t area, float dt) {
  g_bleeding = 0;
  if (!g_set.drips || !area || !engine::HudAvailable()) return;
  for (const engine::SpriteInfo& sp : engine::AllSprites()) {
    if (sp.area != area || sp.max_hp <= 0) continue;
    const float rate = WoundDripRate(sp.hp, sp.max_hp, HasOpenWound(sp.id));
    if (rate <= 0.0f) {
      g_drips.Forget(sp.id);
      g_drip_stage.erase(sp.id);
      continue;
    }
    const Material mat = g_table.Of(std::max(0, engine::SpriteAnimId(sp.id)));
    if (engine::HiddenSprite(sp, "blood drips")) continue;
    if (!Bleeds(mat)) continue;  // bone, stone, spirits, constructs, Vhailor: the same rule as the hit effects
    ++g_bleeding;
    int x = sp.x, y = sp.y;
    engine::InterpDrawPos(sp.id, &x, &y);
    const int stage = int(rate);
    auto it = g_drip_stage.find(sp.id);
    if (it == g_drip_stage.end() || it->second != stage) {
      Log("gore: %X (%s) bleeds at %d/%d hp%s, drips %.2f/s", static_cast<unsigned>(sp.id), MaterialName(mat), sp.hp,
          sp.max_hp, HasOpenWound(sp.id) ? " from an open wound" : "", rate);
      g_drip_stage[sp.id] = stage;
    }
    int th = engine::SpriteTextHeight(sp.id);
    if (th <= 0) th = 70;
    const int drops = g_drips.Step(sp.id, rate, dt);
    for (int i = 0; i < drops && i < 6; ++i) {
      g_ps.Drip(float(x), float(y), float(th) * g_ps.rng.Range(0.25f, 0.6f), sp.id);
      ++g_drip_drops;
    }
  }
}

bool ReadFile(const std::string& path, std::string* out) {
  std::ifstream f(plat::Local(path), std::ios::binary);
  if (!f) return false;
  out->assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  return true;
}

float Height(Material m) {  // where on the body the hit lands (px above the feet); Morte floats low
  return m == Material::Bone ? 38.0f : 45.0f;
}

void Spawn(int x, int y, int anim, int direction, int severity, bool crit, int32_t owner = -1) {
  HitEvent e;
  e.x = float(x);
  e.y = float(y);
  e.mat = g_table.Of(anim < 0 ? 0 : anim);
  e.height = Height(e.mat);
  e.severity = severity;
  e.crit = crit;
  e.dir = DirectionAngle(direction);
  e.owner = owner;
  g_ps.Hit(e);
  ++g_hits;
  if (crit) ++g_crits;
  if (Bleeds(e.mat)) g_drops += BloodDrops(severity, crit);
  g_last_material = MaterialName(e.mat);
}

// core/hit_fx.h: Lacerate and Rend tear a wound open. `strength` scales the spray when the save held.
bool SprayBlood(int32_t id, float angle, int cuts, float strength) {
  engine::SpriteInfo sp;
  if (!g_on || !g_set.custom_blood || !engine::GetSprite(id, &sp)) return false;
  HitEvent e;
  e.mat = g_table.Of(std::max(0, engine::SpriteAnimId(id)));
  if (!Bleeds(e.mat)) return false;
  e.x = float(sp.x), e.y = float(sp.y);
  e.height = Height(e.mat);
  e.severity = 3;
  e.dir = angle < 0 ? angle + 6.2831853f : angle;  // below 0 = any way
  e.owner = id;
  g_ps.Tear(e, cuts, strength);
  ++g_hits;
  return true;
}

// core/hit_fx.h: the pieces of a body torn apart (modules/deaths).
void PieceBlood(int32_t owner, float x, float y, float z, bool landed) {
  if (!g_on || !g_set.custom_blood) return;
  for (int i = 0; i < (landed ? 4 : 1); ++i) {
    const float r = landed ? 7.0f : 0.0f;
    g_ps.Drip(x + g_ps.rng.Range(-r, r), y + 0.7f * g_ps.rng.Range(-r, r), std::max(2.0f, z), owner);
  }
}

bool OnBlood(const engine::BloodEvent& e);
// Multiplayer: the engine asks for blood only on the PC that runs the creature. It tells the others.
bool OwnBlood(const engine::BloodEvent& asked) {
  engine::BloodEvent e = asked;
  engine::DamageNow d;
  if (IsCriticalAnim(e.type) && engine::CurrentDamage(e.sprite_id, &d) && g_set.spell_damage)
    e.type = BloodTypeFor(e.type, d.spell, d.amount);
  net::NetWriter w(net::NetMsg::Blood);
  w.Id(net::IdOf(e.sprite_id)), w.U8(static_cast<uint32_t>(e.type)), w.U8(static_cast<uint32_t>(e.direction));
  net::Send(w.Bytes());
  if (IsCriticalAnim(asked.type)) {
    static int logged = 0;
    if (g_on && logged++ < 40)
      Log("gore: %X: critical animation %d, %s, %d damage: blood of type %d", static_cast<unsigned>(e.sprite_id), asked.type,
          d.spell ? "a spell's" : "a weapon's", d.amount, e.type);
  }
  if (e.type == asked.type) return OnBlood(e);
  ++g_spell_crits;
  OnBlood(e);
  return false;  // the engine's own animation belongs to the spell's look: it stays
}
void FarBlood(int32_t, net::NetReader& r) {
  engine::BloodEvent e;
  e.sprite_id = net::Local(r.Id());
  e.type = static_cast<int>(r.U8()), e.direction = static_cast<int>(r.U8());
  engine::SpriteInfo sp;
  if (!r.Done() || !engine::GetSprite(e.sprite_id, &sp)) return;
  e.x = sp.x, e.y = sp.y, e.anim_id = engine::SpriteAnimId(e.sprite_id);
  OnBlood(e);
}

// engine/blood.h: every AddBlood. Gushes and the exploding death become our material effect (the engine's
// BLOOD* animation is swallowed); critical-hit animations stay and get an exaggerated spray on top.
bool OnBlood(const engine::BloodEvent& e) {
  if (!g_on) return false;  // switched off: the engine's own blood
  ++g_events;
  const int sev = GushSeverity(e.type);
  if (sev >= 0 && g_set.custom_blood) {
    if (g_bloodless_death && g_bloodless_death(e.sprite_id)) return true;
    Spawn(e.x, e.y, e.anim_id, e.direction, sev, false, e.sprite_id);
    ++g_swallowed;
    static int logged = 0;
    if (logged++ < 20)
      Log("gore: hit %X anim %d (%s) type %d dir %d at %d,%d", static_cast<unsigned>(e.sprite_id), e.anim_id,
          g_last_material.c_str(), e.type, e.direction, e.x, e.y);
    return true;
  }
  if (IsCriticalAnim(e.type) && g_set.crits) Spawn(e.x, e.y, e.anim_id, e.direction, 3, true, e.sprite_id);
  return false;
}

// --- drawing ------------------------------------------------------------------------------------------
enum class Pass { Floor, Air, Glow };

void Draw(Pass pass) {
  if (g_ps.p.empty() && (pass != Pass::Glow || g_ps.flashes.empty())) return;
  // particles in the air (stains on the floor are never gated): keep the creature occlusion map coming
  const bool in_air = !g_ps.flashes.empty() ||
                      std::any_of(g_ps.p.begin(), g_ps.p.end(), [](const Particle& q) { return !IsDecal(q.kind); });
  if (pass != Pass::Floor && in_air) engine::OcclusionWant();
  const uint64_t area = engine::WorldPassArea();
  if (!area || engine::SceneShown(area) < 0.04f) return;  // a spell has turned the world black
  engine::EngineFlushBatch();
  if (!SetUpGl()) return;
  auto& gl = g_gl;
  engine::GlState saved;
  engine::SaveGlState(gl, &saved);
  const int vw = saved.viewport[2], vh = saved.viewport[3];
  float st[4], ox, oy;
  engine::WorldMatrix(st);
  engine::WorldPassOffset(&ox, &oy);
  if (vw <= 0 || vh <= 0 || st[0] == 0 || st[1] == 0) {
    engine::RestoreGlState(gl, saved);
    return;
  }
  const lighting::ViewMap vm = lighting::MakeViewMap(vw, vh, st, ox, oy);
  const float px_per_area = 1.0f / std::fabs(vm.ax);
  const float k = g_set.particle_scale;
  // Walls: what is in the air hides behind the walls in front of the creature it came from (its feet decide, as for the
  // creature's own sprite); a stain, or a particle whose creature is gone, goes by its own spot on the floor.
  const bool glow = pass == Pass::Glow;
  std::vector<uint32_t> wall(g_ps.p.size(), 0), flash_wall(g_ps.flashes.size(), 0);
  if (g_wall.Begin(area, vm, vw, vh)) {
    std::map<int32_t, std::pair<float, float>> feet_of;
    auto feet = [&](int32_t id, float x, float y) {
      if (id < 0) return std::make_pair(x, y);
      auto it = feet_of.find(id);
      if (it == feet_of.end()) {
        engine::SpriteInfo sp;
        int fx = int(x), fy = int(y);
        if (engine::GetSprite(id, &sp) && sp.area == area) {
          fx = sp.x, fy = sp.y;
          engine::InterpDrawPos(id, &fx, &fy);
        }
        it = feet_of.emplace(id, std::make_pair(float(fx), float(fy))).first;
      }
      return it->second;
    };
    for (size_t i = 0; i < g_ps.p.size(); ++i) {
      const Particle& q = g_ps.p[i];
      const bool decal = IsDecal(q.kind);
      if ((pass == Pass::Floor) != decal || (!decal && IsAdditive(q.kind) != glow)) continue;
      const Shape s = ShapeOf(q);
      const auto f = feet(decal ? -1 : q.owner, q.x, q.y);
      wall[i] = g_wall.Bits(f.first, f.second, s.x - s.rx * k, s.y - s.ry * k, s.x + s.rx * k, s.y + s.ry * k);
    }
    for (size_t i = 0; glow && i < g_ps.flashes.size(); ++i) {
      const Flash& q = g_ps.flashes[i];
      const auto f = feet(q.owner, q.x, q.y);
      flash_wall[i] = g_wall.Bits(f.first, f.second, q.x - q.radius, q.y - q.z - q.radius, q.x + q.radius, q.y - q.z + q.radius);
    }
    g_wall.Render(saved, vm);
  }
  for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);
  gl.ColorMask(1, 1, 1, 0);
  gl.UseProgram(g_prog);
  gl.Uniform2f(g_u_target, float(vw), float(vh));
  gl.Uniform1i(g_u_walls, engine::kWallTexUnit);
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  if (glow) gl.BlendFuncSeparate(kSrcAlpha, kOne, kSrcAlpha, kOne);
  else gl.BlendFuncSeparate(kSrcAlpha, kOneMinusSrcAlpha, kSrcAlpha, kOneMinusSrcAlpha);
  // Occlusion (issue #2): the air and glow passes draw in the owner's draw-slot order and switch batch
  // whenever the slot changes, so the shader culls each pixel against the frontmost creature there
  // (engine/occlusion.h). The floor pass keeps drawing under everything: its stains are on the ground.
  std::map<int32_t, int> slot_of;
  auto slot_for = [&](int32_t id) {
    auto it = slot_of.find(id);
    if (it != slot_of.end()) return it->second;
    const int s = id >= 0 ? engine::CreatureDrawSlot(id) : -1;
    slot_of[id] = s;
    return s;
  };
  std::vector<int> order;
  order.reserve(g_ps.p.size());
  for (size_t i = 0; i < g_ps.p.size(); ++i) order.push_back(int(i));
  if (pass != Pass::Floor) {
    std::vector<int> keys(order.size());
    for (size_t i = 0; i < order.size(); ++i) keys[i] = slot_for(g_ps.p[order[i]].owner);
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return keys[a] != keys[b] ? keys[a] < keys[b] : wall[a] < wall[b]; });
  }
  const bool occ = pass != Pass::Floor && engine::OcclusionReady() && engine::OcclusionTex() != 0;
  if (occ) {
    gl.ActiveTexture(kTexture1);
    gl.BindTexture(kTex2D, engine::OcclusionTex());
    gl.ActiveTexture(kTexture0);
  }
  gl.Uniform1i(g_u_occ, 1);
  gl.Uniform1i(g_u_occ_on, occ ? 1 : 0);
  for (int form = 0; form <= int(Form::Shard); ++form) {  // a batch per form (gore_shader.h u_form)
    gl.Uniform1i(g_u_form, form);
    int cur = -2;  // the open batch's owner slot; -2 = no batch open
    uint32_t cur_wall = 0;
    auto batch = [&](int slot, uint32_t bits) {
      if (cur != -2) gl.End();
      gl.Uniform1f(g_u_owner, float(slot));
      float b[4];
      engine::WallBitsVec(bits, b);
      gl.Uniform4f(g_u_wall_bits, b[0], b[1], b[2], b[3]);
      gl.Begin(kQuads);
      cur = slot;
      cur_wall = bits;
    };
    for (int oi : order) {
      const Particle& q = g_ps.p[oi];
      const bool decal = IsDecal(q.kind);
      if ((pass == Pass::Floor) != decal) continue;
      const Shape s = ShapeOf(q);
      if (int(s.form) != form || s.additive != glow || s.a <= 0.003f) continue;
      float cx, cy;
      lighting::ToPhys(vm, s.x, s.y, &cx, &cy);
      const float rx = s.rx * k * px_per_area, ry = s.ry * k * px_per_area;
      if (cx + rx < 0 || cy + ry < 0 || cx - rx > float(vw) || cy - ry > float(vh)) continue;
      const int slot = pass == Pass::Floor ? -1 : slot_for(q.owner);
      if (slot != cur || wall[oi] != cur_wall) batch(slot, wall[oi]);
      float tint[3] = {1, 1, 1};
      if (!glow && g_set.tint) {  // sparks and embers shine, the rest is lit like the floor (engine::SceneTint)
        engine::SceneTint(area, int(q.x), int(q.y), tint);
        std::copy(tint, tint + 3, g_last_tint);
      }
      gl.Color4f(s.r * tint[0], s.g * tint[1], s.b * tint[2], std::min(1.0f, s.a));
      // the area runs y down, the viewport y up (uST y < 0 on this engine): the quad's v does too, so the turn flips
      const float turn = vm.ay < 0 ? -s.angle : s.angle, par = ShapeParam(s.stretch, s.seed);
      gl.TexCoord4f(-1, -1, turn, par);
      gl.Vertex2f(cx - rx, cy - ry);
      gl.TexCoord4f(1, -1, turn, par);
      gl.Vertex2f(cx + rx, cy - ry);
      gl.TexCoord4f(1, 1, turn, par);
      gl.Vertex2f(cx + rx, cy + ry);
      gl.TexCoord4f(-1, 1, turn, par);
      gl.Vertex2f(cx - rx, cy + ry);
      ++g_draws;
    }
    // spark impact flashes: a short additive glow at the point of impact, gated like the sparks
    if (glow && form == int(Form::Blob))
      for (size_t i = 0; i < g_ps.flashes.size(); ++i) {
        const Flash& f = g_ps.flashes[i];
        const int slot = slot_for(f.owner);
        if (slot != cur || flash_wall[i] != cur_wall) batch(slot, flash_wall[i]);
        const float t = f.age / f.life, a = (1.0f - t) * (1.0f - t) * 0.6f;
        float cx, cy;
        lighting::ToPhys(vm, f.x, f.y - f.z, &cx, &cy);
        const float r = f.radius * 0.45f * px_per_area;
        gl.Color4f(f.r, f.g, f.b, a);
        gl.TexCoord2f(-1, -1);
        gl.Vertex2f(cx - r, cy - r * 0.7f);
        gl.TexCoord2f(1, -1);
        gl.Vertex2f(cx + r, cy - r * 0.7f);
        gl.TexCoord2f(1, 1);
        gl.Vertex2f(cx + r, cy + r * 0.7f);
        gl.TexCoord2f(-1, 1);
        gl.Vertex2f(cx - r, cy + r * 0.7f);
      }
    if (cur != -2) gl.End();
  }
  gl.Color4f(1, 1, 1, 1);
  engine::RestoreGlState(gl, saved);
}

void DrawFloor() { Draw(Pass::Floor); }
void DrawAir() { Draw(Pass::Air); }
void DrawGlow() { Draw(Pass::Glow); }

// Once per drawn frame, before the world pass: the presentation clock (capped at 100 ms per frame).
void PreDraw() {
  if (!g_on) return;
  engine::ArmWorldComposite();
  const uint64_t area = engine::WorldPassArea();
  const uint64_t now = plat::TickMs();
  float dt = g_last_tick ? float(std::min<uint64_t>(now - g_last_tick, 100)) / 1000.0f : 0.0f;
  g_last_tick = now;
  if (area != g_area) {  // another area: nothing carries over
    g_ps.Clear();
    g_area = area;
    dt = 0;
    g_drips.acc.clear();
    g_drip_stage.clear();
  }
  g_ps.Simulate(dt);
  UpdateDrips(area, dt);
}

// --- Lua probes --------------------------------------------------------------------------------------
// PSTF_GoreState() -> particles, decals, airborne, engine blood events, swallowed, hits drawn, crits,
// last material name.
int __cdecl LuaState(engine::LuaState* L) {
  int decals = 0, air = 0;
  for (const Particle& q : g_ps.p) (IsDecal(q.kind) ? decals : air)++;
  static uint64_t last_events = ~0ull, last_hits = ~0ull, calls = 0;
  if (g_events != last_events || g_hits != last_hits || ++calls % 200 == 1)
  Log("lua: PSTF_GoreState -> particles %zu decals %d air %d events %llu swallowed %llu hits %llu crits %llu "
      "draws %llu last %s",
      g_ps.p.size(), decals, air, static_cast<unsigned long long>(g_events),
      static_cast<unsigned long long>(g_swallowed), static_cast<unsigned long long>(g_hits),
      static_cast<unsigned long long>(g_crits), static_cast<unsigned long long>(g_draws), g_last_material.c_str());
  last_events = g_events;
  last_hits = g_hits;
  engine::LuaPushNumber(L, double(g_ps.p.size()));
  engine::LuaPushNumber(L, decals);
  engine::LuaPushNumber(L, air);
  engine::LuaPushNumber(L, double(g_events));
  engine::LuaPushNumber(L, double(g_swallowed));
  engine::LuaPushNumber(L, double(g_hits));
  engine::LuaPushNumber(L, double(g_crits));
  engine::LuaPushString(L, g_last_material.c_str());
  return 8;
}

// PSTF_GoreHit(id, severity[, crit[, anim]]) -> material name: a hit on a creature as AddBlood would make it
// (for tests and screenshots; anim overrides the creature's animation id).
int __cdecl LuaHit(engine::LuaState* L) {
  const int32_t id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const int sev = static_cast<int>(engine::LuaNumberArg(L, 2, 2));
  const bool crit = engine::LuaNumberArg(L, 3, 0) != 0;
  int anim = static_cast<int>(engine::LuaNumberArg(L, 4, -1));
  engine::SpriteInfo sp;
  if (!engine::GetSprite(id, &sp)) {
    engine::LuaPushString(L, "");
    return 1;
  }
  if (anim < 0) anim = engine::SpriteAnimId(id);
  Spawn(sp.x, sp.y, anim, int(g_hits * 5) & 15, sev, crit, id);
  Log("lua: PSTF_GoreHit(%X, %d, %d) anim %d -> %s", static_cast<unsigned>(id), sev, crit ? 1 : 0, anim,
      g_last_material.c_str());
  engine::LuaPushString(L, g_last_material.c_str());
  return 1;
}

// PSTF_GoreDrips([on]) -> bleeding creatures in view, drops dripped, drips on. on: 0/1 turns the drips
// off/on (A/B in tests).
int __cdecl LuaDrips(engine::LuaState* L) {
  const double on = engine::LuaNumberArg(L, 1, -1);
  if (on >= 0) g_set.drips = on != 0;
  Log("lua: PSTF_GoreDrips -> bleeding %d drips %llu on %d", g_bleeding, static_cast<unsigned long long>(g_drip_drops),
      g_set.drips ? 1 : 0);
  engine::LuaPushNumber(L, g_bleeding);
  engine::LuaPushNumber(L, double(g_drip_drops));
  engine::LuaPushNumber(L, g_set.drips ? 1 : 0);
  return 3;
}

// PSTF_GoreTint([on]) -> on, the tint r, g, b of the last solid particle drawn. on: 0/1 = blood drawn at full
// brightness / as bright as the scene (A/B in tests).
int __cdecl LuaTint(engine::LuaState* L) {
  const double on = engine::LuaNumberArg(L, 1, -1);
  if (on >= 0) g_set.tint = on != 0;
  Log("lua: PSTF_GoreTint -> on %d tint %.3f %.3f %.3f", g_set.tint ? 1 : 0, g_last_tint[0], g_last_tint[1], g_last_tint[2]);
  engine::LuaPushNumber(L, g_set.tint ? 1 : 0);
  for (float v : g_last_tint) engine::LuaPushNumber(L, v);
  return 4;
}

// PSTF_GoreSpells([on]) -> on, spell hits taken out of the criticals, criticals drawn, drops of blood thrown so far.
// on: 0 = the old way, a spell's critical animation bleeds as a critical (A/B in tests).
int __cdecl LuaSpells(engine::LuaState* L) {
  const double on = engine::LuaNumberArg(L, 1, -1);
  if (on >= 0) g_set.spell_damage = on != 0;
  Log("lua: PSTF_GoreSpells -> on %d spell hits %llu criticals %llu drops %llu", g_set.spell_damage ? 1 : 0,
      static_cast<unsigned long long>(g_spell_crits), static_cast<unsigned long long>(g_crits),
      static_cast<unsigned long long>(g_drops));
  engine::LuaPushNumber(L, g_set.spell_damage ? 1 : 0);
  engine::LuaPushNumber(L, double(g_spell_crits));
  engine::LuaPushNumber(L, double(g_crits));
  engine::LuaPushNumber(L, double(g_drops));
  return 4;
}

// The in-game options panel ([gore] keys read at each hit).
void LiveGore(std::string_view id, int v) {
  if (id == "gore.crits") g_set.crits = v != 0;
  else if (id == "gore.drips") g_set.drips = v != 0;
  else if (id == "gore.custom_blood") g_set.custom_blood = v != 0;
  else if (id == "gore.particle_scale") g_set.particle_scale = float(std::max(50, std::min(400, v))) / 100.0f;
  else if (id == "gore.linger") g_ps.linger = float(std::max(2, std::min(600, v)));
  Log("gore: %.*s = %d from the options panel", static_cast<int>(id.size()), id.data(), v);
}

// Reads the settings and puts the hooks in (once): at the start, or when the options panel switches it on.
bool Install(const IniMap& ini) {
  static bool in = false;
  if (in) return true;
  g_set.custom_blood = IniBool(ini, "gore.custom_blood", true);
  g_set.crits = IniBool(ini, "gore.crits", true);
  g_set.particle_scale = float(std::max(50, std::min(400, IniInt(ini, "gore.particle_scale", 150)))) / 100.0f;
  g_ps.linger = float(std::max(2, std::min(600, IniInt(ini, "gore.linger", 30))));
  g_ps.max_particles = size_t(std::max(100, std::min(5000, IniInt(ini, "gore.max_particles", 1500))));
  g_ps.max_decals = g_ps.max_particles * 2 / 5;
  g_ps.rng.s = uint32_t(plat::TickMs()) | 1u;
  g_set.drips = IniBool(ini, "gore.drips", true);
  const std::string dir = std::string(DataDir()) + "\\assets\\gore\\";
  std::string text;
  if (!ReadFile(dir + "hitmat.2da", &text) || !ParseHitmat(text, &g_table)) Log("gore: hitmat.2da missing");
  if (ReadFile(dir + "hitarmor.tsv", &text)) ParseArmorList(text, &g_table);
  Log("gore: %zu animation armor values, %zu ANIM rows, %zu ARMOR rows", g_table.armor_of_anim.size(),
      g_table.anim_rows.size(), g_table.armor_rows.size());
  net::On(net::NetMsg::Blood, &FarBlood);
  g_spray_blood = &SprayBlood;
  g_piece_blood = &PieceBlood;
  if (!engine::InstallBloodHook(&OwnBlood)) {
    Log("gore: off, CGameSprite::AddBlood does not match");
    return false;
  }
  if (!engine::WatchDamage()) Log("gore: CGameEffectDamage::ApplyEffect differs: Spiritual Hammer bleeds as a critical");
  in = true;
  const bool draw = engine::InstallWorldPreDraw(&PreDraw) && engine::InstallWorldFloor(&DrawFloor) &&
                    engine::InstallWorldComposite(&DrawAir, 40) && engine::InstallWorldComposite(&DrawGlow, 60);
  if (!engine::InstallSpriteDrawHook()) Log("gore: CGameSprite::Render differs: who stands in front goes by the feet");
  if (!draw) Log("gore: draw hooks failed (effects are computed but not drawn)");
  dev::AddLuaFunction("PSTF_GoreState", &LuaState);
  dev::AddLuaFunction("PSTF_GoreHit", &LuaHit);
  dev::AddLuaFunction("PSTF_GoreDrips", &LuaDrips);
  dev::AddLuaFunction("PSTF_GoreTint", &LuaTint);
  dev::AddLuaFunction("PSTF_GoreSpells", &LuaSpells);
  Log("gore: installed (custom blood %d, crits %d, linger %.0f s, max %zu particles, scale %.2f, drips %d)",
      g_set.custom_blood ? 1 : 0, g_set.crits ? 1 : 0, g_ps.linger, g_ps.max_particles, g_set.particle_scale,
      g_set.drips ? 1 : 0);
  return true;
}

void LiveEnabled(std::string_view, int v) {
  if (v && !Install(ConfigOnDisk())) return LiveFailed();
  g_on = v != 0;
  g_ps.Clear();  // off: nothing stays on the floor; on: a clean start
  g_drips.acc.clear();
  g_drip_stage.clear();
  g_last_tick = 0;
  Log("gore: %s from the options panel", g_on ? "on" : "off");
}

}  // namespace

void InstallGore(const IniMap& ini) {
  if (!IniBool(ini, "gore.enabled", false)) Log("gore: disabled in ini");
  else g_on = Install(ini);
  RegisterLive("gore.enabled", &LiveEnabled);
  for (const char* id : {"gore.crits", "gore.drips", "gore.custom_blood", "gore.particle_scale", "gore.linger"})
    RegisterLive(id, &LiveGore);
}

}  // namespace pstf::gore
