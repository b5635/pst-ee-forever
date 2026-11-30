// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/gore/gore_module.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "core/log.h"
#include "engine/blood.h"
#include "engine/combat.h"
#include "engine/frame.h"
#include "engine/gl_world.h"
#include "engine/lua.h"
#include "engine/render.h"
#include "engine/sprites.h"
#include "modules/dev/lua_bridge.h"
#include "modules/gore/gore_logic.h"
#include "modules/lighting/lighting_logic.h"

namespace pstf::gore {
namespace {

constexpr unsigned kQuads = 0x0007, kBlend = 0x0BE2, kVertexShader = 0x8B31, kFragmentShader = 0x8B30,
                   kCompileStatus = 0x8B81, kLinkStatus = 0x8B82, kSrcAlpha = 0x0302, kOneMinusSrcAlpha = 0x0303,
                   kOne = 1, kFuncAdd = 0x8006, kScissor = 0x0C11, kDepth = 0x0B71, kCull = 0x0B44,
                   kStencil = 0x0B90, kAlphaTest = 0x0BC0;

struct Settings {
  bool custom_blood = true, crits = true;
  float particle_scale = 1.5f;
  bool wounds = true, drips = true;
  float wound_strength = 1.0f;
} g_set;

// Wounds: bleeding creatures in view this frame (shown feet, area px) and their state.
struct Wounded {
  int32_t id;
  float x, y, level, seed;
  float height;  // body height (px above the feet) the pattern's torso band is measured on: per creature,
                 // not per frame rect, so the blood does not jump when a frame comes without its header
};
std::map<int32_t, uint64_t> g_drawn_pass;  // probe: the frame (g_wound_pass) each creature last got the overlay
uint64_t g_wound_pass = 0;
// probe: per world pass, which wounded creature got the overlay, the nearest creature cell to each, and why
// cells were turned down; a wounded creature in view without the overlay in a pass is a miss (= a flicker)
std::vector<uint8_t> g_wdrawn;
std::vector<float> g_wbest;
int g_want_calls = 0, g_want_noheader = 0;
uint64_t g_wound_checked = 0, g_wound_missed = 0;
std::vector<Wounded> g_wounded;
DripClock g_drips;
std::map<int32_t, int> g_wound_stage;  // logged quarter steps of WoundLevel per creature
unsigned g_wound_prog = 0, g_mask_tex = 0, g_mask_fbo = 0;
int g_wu_target = -1, g_wu_mask = -1, g_wu_level = -1, g_wu_seed = -1, g_wu_strength = -1;
int g_mask_w = 0, g_mask_h = 0, g_mask_prev_fbo = 0, g_mask_cmask[4] = {1, 1, 1, 1};
bool g_wound_gl_off = false;
uint64_t g_wound_draws = 0, g_wound_frames = 0, g_drip_drops = 0;

MaterialTable g_table;
Particles g_ps;
engine::Gl g_gl = {};
bool g_gl_loaded = false, g_gl_off = false;
unsigned g_prog = 0;
int g_u_target = -1, g_u_disc = -1;
uint64_t g_area = 0;
ULONGLONG g_last_tick = 0;
// probes
uint64_t g_events = 0, g_swallowed = 0, g_hits = 0, g_crits = 0, g_draws = 0;
std::string g_last_material = "-";

const char* kVs = R"(#version 130
uniform vec2 u_target;
out vec2 v_uv;
out vec4 v_col;
void main() {
  gl_Position = vec4(gl_Vertex.xy / u_target * 2.0 - 1.0, 0.0, 1.0);
  v_uv = gl_MultiTexCoord0.xy;
  v_col = gl_Color;
}
)";
// Soft shapes (GemRB SoftShape): blob = (1 - d^2)^2, disc = hard edge with a 30 % soft rim.
const char* kFs = R"(#version 130
in vec2 v_uv;
in vec4 v_col;
uniform int u_disc;
void main() {
  float d2 = dot(v_uv, v_uv);
  if (d2 >= 1.0) discard;
  float a = u_disc == 1 ? 1.0 - smoothstep(0.7, 1.0, sqrt(d2)) : (1.0 - d2) * (1.0 - d2);
  gl_FragColor = vec4(v_col.rgb, v_col.a * a);
}
)";

// Wound overlay: one quad per bleeding creature draw, multiplied over the engine's target where the
// creature's own re-drawn pixels (the mask) are opaque. v_rel = area px from the feet (x mirrored with the
// sprite, so the blood stays on the same side of the body), z = the frame's top above the feet.
const char* kWoundVs = R"(#version 130
uniform vec2 u_target;
out vec4 v_rel;
void main() {
  gl_Position = vec4(gl_Vertex.xy / u_target * 2.0 - 1.0, 0.0, 1.0);
  v_rel = gl_MultiTexCoord0;
}
)";
// gore_logic WoundLevel -> threshold: splotches (~9 px) and long vertical runs (blood running down), more
// on the torso band (15..85 % of the frame height, the head and feet mostly spared), deeper red where thickest. Opaque mask pixels only:
// the BAM's contact-shadow blob is part-transparent (palette alpha), so it never takes blood.
const char* kWoundFs = R"(#version 130
in vec4 v_rel;
uniform sampler2D u_mask;
uniform float u_level, u_seed, u_strength;
float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float noise(vec2 p) {
  vec2 i = floor(p), f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
float fbm(vec2 p) { return 0.55 * noise(p) + 0.3 * noise(p * 2.07 + 3.1) + 0.15 * noise(p * 4.13 + 7.7); }
void main() {
  vec4 m = texelFetch(u_mask, ivec2(gl_FragCoord.xy), 0);
  if (m.a < 0.9) discard;
  vec2 p = v_rel.xy + vec2(u_seed * 17.0, u_seed * 29.0);
  float t = -v_rel.y / max(v_rel.z, 1.0);
  float body = smoothstep(0.06, 0.22, t) * (1.0 - smoothstep(0.82, 1.0, t));
  float splotch = fbm(p * vec2(0.11, 0.09));
  float runs = fbm(vec2(p.x * 0.28, p.y * 0.03 + 11.0));
  // the noise sits in 0.45..0.8 (median 0.56, 90th percentile 0.70): thresholds from 0.72 (a few spots)
  // to 0.56 (about half the torso) cover ~6 % .. ~50 %; head and feet are 0.08 below the torso
  float v = max(splotch, runs * 0.97) - 0.08 * (1.0 - body);
  float thr = mix(0.72, 0.56, u_level);
  float a = smoothstep(thr, thr + 0.035, v) * u_strength;
  if (a <= 0.003) discard;
  float deep = smoothstep(thr + 0.05, thr + 0.12, v);
  vec3 tint = mix(vec3(0.72, 0.14, 0.11), vec3(0.45, 0.04, 0.04), deep);
  gl_FragColor = vec4(mix(vec3(1.0), tint, clamp(a, 0.0, 1.0)), 1.0);
}
)";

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
  const unsigned v = Compile(kVertexShader, kVs), f = Compile(kFragmentShader, kFs);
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
  g_u_disc = g_gl.GetUniformLocation(p, "u_disc");
  g_gl_off = false;
  Log("gore: GL ready, program %u", p);
  return true;
}

constexpr unsigned kFramebuffer = 0x8D40, kDrawFb = 0x8CA9, kTex2D = 0x0DE1, kTexture0 = 0x84C0,
                   kColorAttach0 = 0x8CE0, kFbComplete = 0x8CD5, kRgba8 = 0x8058, kRgba = 0x1908,
                   kUByte = 0x1401, kNearestF = 0x2600, kMinFilter = 0x2801, kMagFilter = 0x2800,
                   kWrapS = 0x2802, kWrapT = 0x2803, kClampEdge = 0x812F, kColorBit = 0x4000, kViewportQ = 0x0BA2,
                   kDstColor = 0x0306, kZero = 0;

bool SetUpWoundGl() {
  if (g_wound_prog) return true;
  if (g_wound_gl_off || !SetUpGl()) return false;
  g_wound_gl_off = true;
  auto& gl = g_gl;
  if (!gl.GenFramebuffers || !gl.FramebufferTexture2D || !gl.TexCoord4f) {
    Log("gore: wounds off, no framebuffer objects");
    return false;
  }
  const unsigned v = Compile(kVertexShader, kWoundVs), f = Compile(kFragmentShader, kWoundFs);
  if (!v || !f) return false;
  const unsigned p = gl.CreateProgram();
  gl.AttachShader(p, v);
  gl.AttachShader(p, f);
  gl.LinkProgram(p);
  gl.DeleteShader(v);
  gl.DeleteShader(f);
  int ok = 0;
  gl.GetProgramiv(p, kLinkStatus, &ok);
  if (!ok) {
    Log("gore: wound program link failed");
    return false;
  }
  g_wu_target = gl.GetUniformLocation(p, "u_target");
  g_wu_mask = gl.GetUniformLocation(p, "u_mask");
  g_wu_level = gl.GetUniformLocation(p, "u_level");
  g_wu_seed = gl.GetUniformLocation(p, "u_seed");
  g_wu_strength = gl.GetUniformLocation(p, "u_strength");
  int active = 0, bound = 0;
  gl.GetIntegerv(0x84E0, &active);
  gl.ActiveTexture(kTexture0);
  gl.GetIntegerv(0x8069, &bound);
  gl.GenTextures(1, &g_mask_tex);
  gl.BindTexture(kTex2D, g_mask_tex);
  gl.TexParameteri(kTex2D, kMinFilter, int(kNearestF));
  gl.TexParameteri(kTex2D, kMagFilter, int(kNearestF));
  gl.TexParameteri(kTex2D, kWrapS, int(kClampEdge));
  gl.TexParameteri(kTex2D, kWrapT, int(kClampEdge));
  gl.BindTexture(kTex2D, unsigned(bound));
  gl.ActiveTexture(unsigned(active));
  gl.GenFramebuffers(1, &g_mask_fbo);
  g_wound_prog = p;
  g_wound_gl_off = false;
  Log("gore: wound overlay ready, program %u", p);
  return true;
}

// gl_world overlay callbacks. Want: the cell's feet (area px) on a bleeding creature in view.
int WoundWant(const engine::EngineSpriteDraw& c) {
  if (g_wounded.empty()) return 0;
  ++g_want_calls;
  if (c.w <= 0 || c.h <= 0) ++g_want_noheader;
  float ox, oy;
  engine::WorldPassOffset(&ox, &oy);
  const float fx = float(c.anchor_x) + ox, fy = float(c.anchor_y) + oy;
  int best = 0;
  float bd = 7.0f * 7.0f;
  for (size_t i = 0; i < g_wounded.size(); ++i) {
    const float dx = g_wounded[i].x - fx, dy = g_wounded[i].y - fy, d = dx * dx + dy * dy;
    if (i < g_wbest.size()) g_wbest[i] = std::min(g_wbest[i], d);
    if (d <= bd) {
      bd = d;
      best = int(i) + 1;
    }
  }
  if (c.w <= 0 || c.h <= 0) return 0;  // gl_world fills the blit rect in: never 0 in practice
  return best;
}

// Begin: the mask buffer (window sized like the engine's viewport), cleared, alpha writes on.
bool WoundBegin() {
  if (!SetUpWoundGl()) return false;
  auto& gl = g_gl;
  int vp[4];
  gl.GetIntegerv(kViewportQ, vp);
  const int w = vp[0] + vp[2], h = vp[1] + vp[3];
  if (w <= 0 || h <= 0 || w > 16384 || h > 16384) return false;
  gl.GetIntegerv(0x8CA6 /*draw fbo*/, &g_mask_prev_fbo);
  if (w != g_mask_w || h != g_mask_h) {
    int prev_read = 0, active = 0, bound = 0;
    gl.GetIntegerv(0x8CAA /*read fbo*/, &prev_read);
    gl.GetIntegerv(0x84E0, &active);
    gl.ActiveTexture(kTexture0);
    gl.GetIntegerv(0x8069, &bound);
    gl.BindTexture(kTex2D, g_mask_tex);
    gl.TexImage2D(kTex2D, 0, int(kRgba8), w, h, 0, kRgba, kUByte, nullptr);
    gl.BindTexture(kTex2D, unsigned(bound));
    gl.ActiveTexture(unsigned(active));
    gl.BindFramebuffer(kFramebuffer, g_mask_fbo);
    gl.FramebufferTexture2D(kFramebuffer, kColorAttach0, kTex2D, g_mask_tex, 0);
    const bool complete = gl.CheckFramebufferStatus(kFramebuffer) == kFbComplete;
    gl.BindFramebuffer(0x8CA8 /*read*/, unsigned(prev_read));
    if (!complete) {
      Log("gore: wound mask %dx%d incomplete: wounds off", w, h);
      gl.BindFramebuffer(kDrawFb, unsigned(g_mask_prev_fbo));
      g_set.wounds = false;
      return false;
    }
    g_mask_w = w;
    g_mask_h = h;
  }
  gl.BindFramebuffer(kDrawFb, g_mask_fbo);
  gl.GetIntegerv(0x0C23 /*colour writemask*/, g_mask_cmask);
  gl.ColorMask(1, 1, 1, 1);  // the engine draws with alpha writes off: the mask lives in alpha
  float cc[4];
  gl.GetFloatv(0x0C22, cc);
  const bool sc = gl.IsEnabled(kScissor) != 0;
  if (sc) gl.Disable(kScissor);
  gl.ClearColor(0, 0, 0, 0);
  gl.Clear(kColorBit);
  gl.ClearColor(cc[0], cc[1], cc[2], cc[3]);
  if (sc) gl.Enable(kScissor);
  return true;
}

// End: back to the engine's target, then the wound quad over the frame rect, multiplied in.
void WoundEnd(int token, const engine::EngineSpriteDraw& c) {
  auto& gl = g_gl;
  gl.ColorMask(g_mask_cmask[0] != 0, g_mask_cmask[1] != 0, g_mask_cmask[2] != 0, g_mask_cmask[3] != 0);
  gl.BindFramebuffer(kDrawFb, unsigned(g_mask_prev_fbo));
  if (token < 1 || size_t(token) > g_wounded.size()) return;
  const Wounded& wd = g_wounded[size_t(token) - 1];
  g_drawn_pass[wd.id] = g_wound_pass;
  if (size_t(token) <= g_wdrawn.size()) g_wdrawn[size_t(token) - 1] = 1;
  engine::GlState saved;
  engine::SaveGlState(gl, &saved);
  const int vw = saved.viewport[2], vh = saved.viewport[3];
  float st[4], ox, oy;
  engine::WorldMatrix(st);
  engine::WorldPassOffset(&ox, &oy);
  if (vw > 0 && vh > 0 && st[0] != 0 && st[1] != 0) {
    const lighting::ViewMap vm = lighting::MakeViewMap(vw, vh, st, ox, oy);
    for (unsigned cap : {kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);  // scissor kept: the engine's clip
    gl.ColorMask(1, 1, 1, 0);
    gl.UseProgram(g_wound_prog);
    gl.Uniform2f(g_wu_target, float(vw), float(vh));
    gl.Uniform1i(g_wu_mask, 0);
    gl.Uniform1f(g_wu_level, wd.level);
    gl.Uniform1f(g_wu_seed, wd.seed);
    gl.Uniform1f(g_wu_strength, g_set.wound_strength);
    gl.ActiveTexture(kTexture0);
    gl.BindTexture(kTex2D, g_mask_tex);
    gl.Enable(kBlend);
    gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
    gl.BlendFuncSeparate(kDstColor, kZero, kZero, kOne);
    const float left = float(c.x) + ox, top = float(c.y) + oy, right = left + float(c.w), bottom = top + float(c.h);
    const float feet_x = float(c.anchor_x) + ox, feet_y = float(c.anchor_y) + oy, height = wd.height;
    const float sx = c.mirror ? -1.0f : 1.0f;
    const float xs[4] = {left, right, right, left}, ys[4] = {top, top, bottom, bottom};
    gl.Begin(kQuads);
    for (int i = 0; i < 4; ++i) {
      float px, py;
      lighting::ToPhys(vm, xs[i], ys[i], &px, &py);
      gl.TexCoord4f((xs[i] - feet_x) * sx, ys[i] - feet_y, height, 0);
      gl.Vertex2f(px, py);
    }
    gl.End();
    ++g_wound_draws;
  }
  engine::RestoreGlState(gl, saved);
}

// Once per drawn frame: the bleeding creatures in view, their wound level, and their drips.
void UpdateWounds(uint64_t area, float dt) {
  if (g_want_calls > 0)  // the last world pass drew creatures: audit it
    for (size_t i = 0; i < g_wounded.size() && i < g_wdrawn.size(); ++i) {
      ++g_wound_checked;
      if (g_wdrawn[i]) continue;
      if (g_wound_missed++ < 30)
        Log("gore: wound overlay missed %X at %.0f,%.0f (nearest cell %.1f px, %d cells, %d without frame header)",
            static_cast<unsigned>(g_wounded[i].id), g_wounded[i].x, g_wounded[i].y, std::sqrt(g_wbest[i]),
            g_want_calls, g_want_noheader);
    }
  g_want_calls = g_want_noheader = 0;
  g_wounded.clear();
  ++g_wound_pass;
  if ((!g_set.wounds && !g_set.drips) || !area || !engine::HudAvailable()) return;
  for (const engine::SpriteInfo& sp : engine::AllSprites()) {
    if (sp.area != area || sp.max_hp <= 0) continue;
    const float level = WoundLevel(sp.hp, sp.max_hp);
    const float rate = g_set.drips ? DripRate(sp.hp, sp.max_hp) : 0.0f;
    if (level <= 0.0f && rate <= 0.0f) {
      g_drips.Forget(sp.id);
      g_wound_stage.erase(sp.id);
      continue;
    }
    const Material mat = g_table.Of(std::max(0, engine::SpriteAnimId(sp.id)));
    if (!Bleeds(mat)) continue;  // bone, stone, spirits, constructs, Vhailor: the same rule as the hit effects
    int x = sp.x, y = sp.y;
    engine::InterpDrawPos(sp.id, &x, &y);
    const int stage = int(level * 4.0f);
    auto it = g_wound_stage.find(sp.id);
    if (it == g_wound_stage.end() || it->second != stage) {
      Log("gore: %X (%s) wounds %.2f at %d/%d hp, drips %.2f/s", static_cast<unsigned>(sp.id), MaterialName(mat),
          level, sp.hp, sp.max_hp, rate);
      g_wound_stage[sp.id] = stage;
    }
    int th = engine::SpriteTextHeight(sp.id);
    if (th <= 0) th = 70;
    if (g_set.wounds && level > 0.0f) {
      const uint32_t h = uint32_t(sp.id) * 2654435761u;
      g_wounded.push_back({sp.id, float(x), float(y), level, float(h >> 20) / 4096.0f, float(th)});
    }
    const int drops = g_drips.Step(sp.id, rate, dt);
    if (drops > 0) {
      for (int i = 0; i < drops && i < 4; ++i) {
        g_ps.Drip(float(x), float(y), float(th) * g_ps.rng.Range(0.25f, 0.6f));
        ++g_drip_drops;
      }
    }
  }
  if (!g_wounded.empty()) ++g_wound_frames;
  g_wdrawn.assign(g_wounded.size(), 0);
  g_wbest.assign(g_wounded.size(), 1e9f);
}

bool ReadFile(const std::string& path, std::string* out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  out->assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  return true;
}

float Height(Material m) {  // where on the body the hit lands (px above the feet); Morte floats low
  return m == Material::Bone ? 38.0f : 45.0f;
}

void Spawn(int x, int y, int anim, int direction, int severity, bool crit) {
  HitEvent e;
  e.x = float(x);
  e.y = float(y);
  e.mat = g_table.Of(anim < 0 ? 0 : anim);
  e.height = Height(e.mat);
  e.severity = severity;
  e.crit = crit;
  e.dir = DirectionAngle(direction);
  g_ps.Hit(e);
  ++g_hits;
  if (crit) ++g_crits;
  g_last_material = MaterialName(e.mat);
}

// engine/blood.h: every AddBlood. Gushes and the exploding death become our material effect (the engine's
// BLOOD* animation is swallowed); critical-hit animations stay and get an exaggerated spray on top.
bool OnBlood(const engine::BloodEvent& e) {
  ++g_events;
  const int sev = GushSeverity(e.type);
  if (sev >= 0 && g_set.custom_blood) {
    Spawn(e.x, e.y, e.anim_id, e.direction, sev, false);
    ++g_swallowed;
    static int logged = 0;
    if (logged++ < 20)
      Log("gore: hit %X anim %d (%s) type %d dir %d at %d,%d", static_cast<unsigned>(e.sprite_id), e.anim_id,
          g_last_material.c_str(), e.type, e.direction, e.x, e.y);
    return true;
  }
  if (IsCriticalAnim(e.type) && g_set.crits) Spawn(e.x, e.y, e.anim_id, e.direction, 3, true);
  return false;
}

// --- drawing ------------------------------------------------------------------------------------------
enum class Pass { Floor, Air, Glow };

void Draw(Pass pass) {
  if (g_ps.p.empty() && (pass != Pass::Glow || g_ps.flashes.empty())) return;
  const uint64_t area = engine::WorldPassArea();
  if (!area) return;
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
  for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);
  gl.ColorMask(1, 1, 1, 0);
  gl.UseProgram(g_prog);
  gl.Uniform2f(g_u_target, float(vw), float(vh));
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  const bool glow = pass == Pass::Glow;
  if (glow) gl.BlendFuncSeparate(kSrcAlpha, kOne, kSrcAlpha, kOne);
  else gl.BlendFuncSeparate(kSrcAlpha, kOneMinusSrcAlpha, kSrcAlpha, kOneMinusSrcAlpha);
  const float k = g_set.particle_scale;
  for (int disc = 0; disc <= 1; ++disc) {
    gl.Uniform1i(g_u_disc, disc);
    gl.Begin(kQuads);
    for (const Particle& q : g_ps.p) {
      const bool decal = IsDecal(q.kind);
      if ((pass == Pass::Floor) != decal) continue;
      const Shape s = ShapeOf(q);
      if (s.disc != (disc == 1) || s.additive != glow || s.a <= 0.003f) continue;
      float cx, cy;
      lighting::ToPhys(vm, s.x, s.y, &cx, &cy);
      const float rx = s.rx * k * px_per_area, ry = s.ry * k * px_per_area;
      if (cx + rx < 0 || cy + ry < 0 || cx - rx > float(vw) || cy - ry > float(vh)) continue;
      gl.Color4f(s.r, s.g, s.b, std::min(1.0f, s.a));
      gl.TexCoord2f(-1, -1);
      gl.Vertex2f(cx - rx, cy - ry);
      gl.TexCoord2f(1, -1);
      gl.Vertex2f(cx + rx, cy - ry);
      gl.TexCoord2f(1, 1);
      gl.Vertex2f(cx + rx, cy + ry);
      gl.TexCoord2f(-1, 1);
      gl.Vertex2f(cx - rx, cy + ry);
      ++g_draws;
    }
    // spark impact flashes: a short additive glow at the point of impact
    if (glow && disc == 0)
      for (const Flash& f : g_ps.flashes) {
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
    gl.End();
  }
  gl.Color4f(1, 1, 1, 1);
  engine::RestoreGlState(gl, saved);
}

void DrawFloor() { Draw(Pass::Floor); }
void DrawAir() { Draw(Pass::Air); }
void DrawGlow() { Draw(Pass::Glow); }

// Once per drawn frame, before the world pass: the presentation clock (capped at 100 ms per frame).
void PreDraw() {
  engine::ArmWorldComposite();
  const uint64_t area = engine::WorldPassArea();
  const ULONGLONG now = GetTickCount64();
  float dt = g_last_tick ? float(std::min<ULONGLONG>(now - g_last_tick, 100)) / 1000.0f : 0.0f;
  g_last_tick = now;
  if (area != g_area) {  // another area: nothing carries over
    g_ps.Clear();
    g_area = area;
    dt = 0;
    g_drips.acc.clear();
    g_wound_stage.clear();
    g_drawn_pass.clear();
  }
  g_ps.Simulate(dt);
  UpdateWounds(area, dt);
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
  Spawn(sp.x, sp.y, anim, int(g_hits * 5) & 15, sev, crit);
  Log("lua: PSTF_GoreHit(%X, %d, %d) anim %d -> %s", static_cast<unsigned>(id), sev, crit ? 1 : 0, anim,
      g_last_material.c_str());
  engine::LuaPushString(L, g_last_material.c_str());
  return 1;
}

// PSTF_GoreWounds([on]) -> wounded in view, overlay draws, frames with one, drops dripped, wounds on, drips
// on, wounded whose draw got the overlay in the last world pass. on: 0/1 turns the overlay and the drips
// off/on (A/B in tests).
int __cdecl LuaWounds(engine::LuaState* L) {
  const double on = engine::LuaNumberArg(L, 1, -1);
  if (on >= 0) g_set.wounds = g_set.drips = on != 0;
  int drawn = 0;
  std::string who;
  for (const Wounded& w : g_wounded) {
    auto it = g_drawn_pass.find(w.id);
    const bool d = it != g_drawn_pass.end() && it->second + 2 >= g_wound_pass;  // this frame or the last
    drawn += d ? 1 : 0;
    char b[48];
    snprintf(b, sizeof b, " %X:%.2f%s", static_cast<unsigned>(w.id), w.level, d ? "" : "(not drawn)");
    who += b;
  }
  Log("lua: PSTF_GoreWounds -> wounded %zu draws %llu frames %llu drips %llu wounds %d drips %d drawn %d checked %llu "
      "missed %llu [%s ]",
      g_wounded.size(), static_cast<unsigned long long>(g_wound_draws),
      static_cast<unsigned long long>(g_wound_frames), static_cast<unsigned long long>(g_drip_drops),
      g_set.wounds ? 1 : 0, g_set.drips ? 1 : 0, drawn, static_cast<unsigned long long>(g_wound_checked),
      static_cast<unsigned long long>(g_wound_missed), who.c_str());
  engine::LuaPushNumber(L, double(g_wounded.size()));
  engine::LuaPushNumber(L, double(g_wound_draws));
  engine::LuaPushNumber(L, double(g_wound_frames));
  engine::LuaPushNumber(L, double(g_drip_drops));
  engine::LuaPushNumber(L, g_set.wounds ? 1 : 0);
  engine::LuaPushNumber(L, g_set.drips ? 1 : 0);
  engine::LuaPushNumber(L, drawn);
  engine::LuaPushNumber(L, double(g_wound_checked));
  engine::LuaPushNumber(L, double(g_wound_missed));
  return 9;
}

}  // namespace

void InstallGore(const IniMap& ini) {
  if (!IniBool(ini, "gore.enabled", false)) {
    Log("gore: disabled in ini");
    return;
  }
  g_set.custom_blood = IniBool(ini, "gore.custom_blood", true);
  g_set.crits = IniBool(ini, "gore.crits", true);
  g_set.particle_scale = float(std::max(50, std::min(400, IniInt(ini, "gore.particle_scale", 150)))) / 100.0f;
  g_ps.linger = float(std::max(2, std::min(600, IniInt(ini, "gore.linger", 30))));
  g_ps.max_particles = size_t(std::max(100, std::min(5000, IniInt(ini, "gore.max_particles", 1500))));
  g_ps.max_decals = g_ps.max_particles * 2 / 5;
  g_ps.rng.s = uint32_t(GetTickCount64()) | 1u;
  g_set.wounds = IniBool(ini, "gore.wounds", true);
  g_set.drips = IniBool(ini, "gore.drips", true);
  g_set.wound_strength = float(std::max(0, std::min(150, IniInt(ini, "gore.wound_strength", 100)))) / 100.0f;
  const std::string dir = std::string(DataDir()) + "\\assets\\gore\\";
  std::string text;
  if (!ReadFile(dir + "hitmat.2da", &text) || !ParseHitmat(text, &g_table)) Log("gore: hitmat.2da missing");
  if (ReadFile(dir + "hitarmor.tsv", &text)) ParseArmorList(text, &g_table);
  Log("gore: %zu animation armor values, %zu ANIM rows, %zu ARMOR rows", g_table.armor_of_anim.size(),
      g_table.anim_rows.size(), g_table.armor_rows.size());
  if (!engine::InstallBloodHook(&OnBlood)) {
    Log("gore: off, CGameSprite::AddBlood does not match");
    return;
  }
  const bool draw = engine::InstallWorldPreDraw(&PreDraw) && engine::InstallWorldFloor(&DrawFloor) &&
                    engine::InstallWorldComposite(&DrawAir, 40) && engine::InstallWorldComposite(&DrawGlow, 60);
  if (!draw) Log("gore: draw hooks failed (effects are computed but not drawn)");
  if (g_set.wounds) {
    if (draw && engine::InstallGlowGather()) engine::SetOverlayCallbacks(&WoundWant, &WoundBegin, &WoundEnd);
    else Log("gore: wound overlay off, the creature draw hooks do not match");
  }
  dev::AddLuaFunction("PSTF_GoreState", &LuaState);
  dev::AddLuaFunction("PSTF_GoreHit", &LuaHit);
  dev::AddLuaFunction("PSTF_GoreWounds", &LuaWounds);
  Log("gore: installed (custom blood %d, crits %d, linger %.0f s, max %zu particles, scale %.2f, wounds %d at "
      "%.0f %%, drips %d)",
      g_set.custom_blood ? 1 : 0, g_set.crits ? 1 : 0, g_ps.linger, g_ps.max_particles, g_set.particle_scale,
      g_set.wounds ? 1 : 0, g_set.wound_strength * 100.0f, g_set.drips ? 1 : 0);
}

}  // namespace pstf::gore
