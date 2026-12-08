// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/hires/hires_sprites.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/unpack.h"
#include "core/log.h"
#include "engine/frame.h"
#include "engine/gl_world.h"
#include "engine/lua.h"
#include "engine/render.h"
#include "modules/dev/lua_bridge.h"
#include "modules/hires/effect_motion.h"
#include "modules/hires/frame_reader.h"
#include "modules/hires/sprite_file.h"
#include "modules/lighting/lighting_logic.h"

namespace pstf::hires {
namespace {

constexpr unsigned kTex2D = 0x0DE1, kTexture0 = 0x84C0, kRgba = 0x1908, kRgba8 = 0x8058, kRed = 0x1903, kR8 = 0x8229, kUByte = 0x1401,
                   kMinFilter = 0x2801, kMagFilter = 0x2800, kWrapS = 0x2802, kWrapT = 0x2803, kClampEdge = 0x812F,
                   kNearest = 0x2600, kLinear = 0x2601, kBc3 = 0x83F3, kFramebuffer = 0x8D40, kDrawFb = 0x8CA9,
                   kReadFb = 0x8CA8, kColor0 = 0x8CE0, kFbComplete = 0x8CD5, kViewport = 0x0BA2, kScissor = 0x0C11,
                   kBlend = 0x0BE2, kDepth = 0x0B71, kCull = 0x0B44, kStencil = 0x0B90, kAlphaTest = 0x0BC0,
                   kOne = 1, kOneMinusSrcA = 0x0303, kFuncAdd = 0x8006, kQuads = 7, kUnpackAlign = 0x0CF5,
                   kUnpackRow = 0x0CF2;
constexpr size_t kMaxTextureBytes = 512u << 20;  // frames on the GPU (a townie's 60 KB, a big spell's 1 MB)

const char* kVs = R"(#version 130
uniform vec2 u_target;
uniform int u_flat;
uniform sampler2D u_low, u_mask;
uniform vec4 u_px_of;  // uv -> pixel of u_mask: offset, scale
uniform vec2 u_mask_size;
out vec2 v_uv;
flat out vec4 v_gain, v_alpha;
void main() {
  gl_Position = vec4(gl_Vertex.xy / u_target * 2.0 - 1.0, 0.0, 1.0);
  v_uv = gl_MultiTexCoord0.xy;
  v_gain = vec4(1.0);
  v_alpha = vec4(1.0);
  if (u_flat == 0) return;
  // An area animation has one tint all over: the engine's light over the art's, summed over x1 pixels spread across the picture
  // (the ones it shows). Per pixel, the engine's staircase came through as stripes.
  vec4 e = vec4(0.0), l = vec4(0.0);
  vec2 n = vec2(textureSize(u_low, 0));
  for (int j = 0; j < 24; ++j)
    for (int i = 0; i < 24; ++i) {
      vec2 uv = (floor((vec2(i, j) + 0.5) / 24.0 * n) + 0.5) / n, at = u_px_of.xy + uv * u_px_of.zw;
      if (any(lessThan(at, vec2(0.0))) || any(greaterThanEqual(at, u_mask_size))) continue;
      vec4 a = texelFetch(u_mask, ivec2(at), 0), b = textureLod(u_low, uv, 0.0);
      if (b.a < 0.9 || a.r + a.g + a.b + a.a < 0.004) continue;
      e += a;
      l += b;
    }
  v_gain.rgb = clamp((e.rgb + 0.05) / (l.rgb + 0.05), 0.0, 2.5);
  v_alpha.x = (e.a + 0.05) / (l.a + 0.05);                                     // 1 = opaque
  v_alpha.y = clamp((e.a + 0.02) / (dot(l.rgb, vec3(1.0 / 3.0)) + 0.02), 0.0, 2.0);  // else the colour's mean
}
)";
// e = the engine's own sprite (premultiplied) low-passed over 5x5 of its pixels; low = the HD image low-passed
// the same way. Colour = e + the HD detail (HD - low), scaled to e's brightness; alpha = the HD outline times
// how much of the sprite the engine shows there (walls, fading creatures). What the engine drew away from the
// body (a contact shadow, an attached effect) is kept as it is.
const char* kFs = R"(#version 130
in vec2 v_uv;
flat in vec4 v_gain, v_alpha;
uniform sampler2D u_hd, u_low, u_mask;
uniform int u_fx;
uniform vec2 u_px;
uniform vec2 u_mask_size;
// Between two pictures of an effect (effect_motion.h): u_t 0 = u_from, 1 = u_hd, -1 = only u_hd. Rects: left, top, width,
// height in x1 px from the anchor, of the engine's picture (u_low, v_uv), u_hd, u_from and the motion map. The engine's picture
// can be a step past u_hd (u_ahead): then it only says how bright the effect is drawn round here.
uniform float u_t, u_flow_px, u_ahead;
uniform int u_flat;  // an area animation: one tint all over (v_gain)
uniform sampler2D u_from, u_flow;
uniform vec4 u_rect, u_to_rect, u_from_rect, u_flow_rect;
float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
bool inside(vec2 uv) { return all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))); }
vec4 hd(vec2 uv) {
  if (!inside(uv)) return vec4(0.0);
  vec4 c = texture(u_hd, uv);
  return vec4(c.rgb * c.a, c.a);
}
vec4 from(vec2 uv) {
  if (!inside(uv)) return vec4(0.0);
  vec4 c = texture(u_from, uv);
  return vec4(c.rgb * c.a, c.a);
}
void main() {
  vec2 dx = dFdx(v_uv) * 0.25, dy = dFdy(v_uv) * 0.25;
  vec2 at_uv = v_uv, at_px = gl_FragCoord.xy;  // where this pixel's light is in the engine's picture
  vec4 raw = texelFetch(u_mask, ivec2(gl_FragCoord.xy), 0), h;
  if (u_t < 0.0) {
    h = 0.25 * (hd(v_uv + dx + dy) + hd(v_uv + dx - dy) + hd(v_uv - dx + dy) + hd(v_uv - dx - dy));
  } else {
    vec2 p = u_rect.xy + v_uv * u_rect.zw;
    vec4 m = (texture(u_flow, (p - u_flow_rect.xy) / u_flow_rect.zw) * 255.0 - 128.0) / 127.0 * u_flow_px;
    vec2 a = (p + u_t * m.xy - u_from_rect.xy) / u_from_rect.zw, s = u_rect.zw / u_from_rect.zw;
    vec2 q = p + (1.0 - u_t) * m.zw, b = (q - u_to_rect.xy) / u_to_rect.zw, r = u_rect.zw / u_to_rect.zw;
    at_uv = (q - u_rect.xy) / u_rect.zw;
    at_px += (at_uv - v_uv) / (4.0 * vec2(dx.x, dy.y));
    vec2 ax = dx * s, ay = dy * s, bx = dx * r, by = dy * r;
    h = (1.0 - u_t) * 0.25 * (from(a + ax + ay) + from(a + ax - ay) + from(a - ax + ay) + from(a - ax - ay)) +
        u_t * 0.25 * (hd(b + bx + by) + hd(b + bx - by) + hd(b - bx + by) + hd(b - bx - by));
    raw = vec4(0.0);
  }
  vec4 low = inside(at_uv) ? texture(u_low, at_uv) : vec4(0.0);
  vec4 e = vec4(0.0);
  float w = 0.0, top = 0.0;
  for (int j = -2; j <= 2; ++j)
    for (int i = -2; i <= 2; ++i) {
      float k = exp(-float(i * i + j * j) / 2.88);
      vec4 t = texture(u_mask, (at_px + vec2(i, j) * u_px) / u_mask_size);
      e += k * t;
      top = max(top, t.a);
      w += k;
    }
  e /= w;
  // Effects (light on black): the HD light times how much brighter the engine's is than the x1 art, per channel, so a
  // tint, the gamma and a wall's edge carry over. The buffer holds the engine's colour and alpha unmultiplied; with the
  // normal blend (u_fx 1) the opacity goes into the colour, the light blends (2) do not look at it.
  if (u_fx != 0) {
    float away = 1.0 - smoothstep(0.0, 0.03, low.a);
    // The glow outside the old outline has no engine pixel of its own: it follows the ones near it (+-9 px).
    vec4 we = e, wl = low;
    float out_of = max(u_t < 0.0 ? 0.0 : u_ahead, 1.0 - smoothstep(0.1, 0.5, low.a));
    if (u_flat == 1) {
      const vec3 m = vec3(1.0 / 3.0);
      float shown = (luma(e.rgb) + 0.004) / (luma(low.rgb * v_gain.rgb) + 0.004);  // behind a wall the engine has nothing here
      h *= mix(1.0, smoothstep(0.1, 0.5, shown), smoothstep(0.2, 0.6, low.a));
      vec3 c = h.rgb * v_gain.rgb;
      float a = mix(clamp(dot(h.rgb, m) * v_alpha.y, 0.0, 1.0), h.a, smoothstep(0.85, 0.97, v_alpha.x));
      if (u_fx == 1) c *= a / max(h.a, 0.01);
      gl_FragColor = vec4(c, a);
      return;
    }
    if (out_of > 0.0) {
      for (int j = -3; j <= 3; ++j)
        for (int i = -3; i <= 3; ++i) {
          vec2 o = vec2(i, j) * 3.0 * u_px, q = at_uv + 4.0 * (dx * o.x + dy * o.y);
          we += texture(u_mask, (at_px + o) / u_mask_size);
          if (inside(q)) wl += texture(u_low, q);
        }
      e = mix(e, we, out_of);
      low = mix(low, wl, out_of);
    }
    vec3 c = h.rgb * clamp((e.rgb + 0.02) / (low.rgb + 0.02), 0.0, 2.5);
    // The engine's alpha is the mean of the palette colour's channels (measured: PSTF_HiresEffects(1, n)), 1 for the
    // cells it adds to the scene: the HD colour's own mean, or the outline.
    const vec3 third = vec3(1.0 / 3.0);
    float t = clamp(e.a / max(low.a, 0.05), 0.0, 1.0);
    float glow = clamp(dot(h.rgb, third) * clamp(e.a / max(dot(low.rgb, third), 0.02), 0.0, 2.0), 0.0, 1.0);
    float a = mix(glow, h.a * t, smoothstep(0.85, 0.97, t));
    if (u_fx == 1) c *= a / max(h.a, 0.01);
    gl_FragColor = vec4(c + raw.rgb * away * (u_fx == 1 ? raw.a : 1.0), a + raw.a * away);
    return;
  }
  vec3 ec = e.rgb / max(e.a, 0.02), lc = low.rgb / max(low.a, 0.02), hc = h.rgb / max(h.a, 0.004);
  float gain = clamp(luma(ec) / max(luma(lc), 0.03), 0.0, 2.0);
  // The engine's outline is a staircase and ours is not: near it the ratio wobbles, so anything that is mostly
  // there counts as fully there (top = the sprite's own opacity); only a wall's edge brings it down.
  float there = clamp(e.a / max(low.a, 0.05), 0.0, 1.0);
  float shown = mix(there, top, smoothstep(0.4, 0.65, there / max(top, 0.01)));
  float a = h.a * shown;
  vec3 c = clamp(ec + (hc - lc) * gain, 0.0, 1.0);
  float away = 1.0 - smoothstep(0.0, 0.03, low.a);
  gl_FragColor = vec4(c * a, a) + raw * away * (1.0 - a);
}
)";

// Version 2 files (creatures recoloured by palette block). Every colour comes from the engine's own x1 pixels of the
// same block, weighted by distance and by how close their shade is to the HD art's, so no skin leaks into the cloth;
// the HD art only adds its brightness detail. A screen pixel on a border between blocks is coloured once per block, with
// that block's own brightness, and mixed by how much of the pixel each covers: one block per texel gives dotted borders.
const char* kFsRegions = R"(#version 130
in vec2 v_uv;
uniform sampler2D u_hd, u_low, u_mask, u_reg;
float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
void main() {
  vec2 dx = dFdx(v_uv), dy = dFdy(v_uv);
  vec2 px = vec2(dx.x, dy.y);  // uv per screen pixel (signed: mirrored draws)
  ivec2 n1 = textureSize(u_low, 0), nr = textureSize(u_reg, 0);
  float cover[8], y[8], sw[8];
  vec3 se[8], sg[8];
  for (int b = 0; b < 8; ++b) {
    cover[b] = y[b] = sw[b] = 0.0;
    se[b] = sg[b] = vec3(0.0);
  }
  // The HD texels under this pixel: four bilinear taps, taken apart by block.
  float alpha = 0.0;
  for (int k = 0; k < 4; ++k) {
    vec2 t = (v_uv + 0.25 * ((k & 1) == 0 ? dx : -dx) + 0.25 * ((k & 2) == 0 ? dy : -dy)) * vec2(nr) - 0.5;
    ivec2 at = ivec2(floor(t));
    vec2 f = t - vec2(at);
    for (int c = 0; c < 4; ++c) {
      ivec2 q = at + ivec2(c & 1, c >> 1);
      if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, nr))) continue;
      vec4 h = texelFetch(u_hd, q, 0);
      float w = 0.25 * ((c & 1) == 1 ? f.x : 1.0 - f.x) * ((c >> 1) == 1 ? f.y : 1.0 - f.y) * h.a;
      int b = min(int(texelFetch(u_reg, q, 0).r * 255.0 + 0.5), 7);
      cover[b] += w;
      y[b] += w * luma(h.rgb);
      alpha += w;
    }
  }
  for (int b = 0; b < 8; ++b) y[b] /= max(cover[b], 1e-5);
  // The engine's x1 pixels around, each for its own block.
  vec4 raw = texelFetch(u_mask, ivec2(gl_FragCoord.xy), 0);
  ivec2 at = ivec2(floor(v_uv * vec2(n1)));
  float body = 0.0, shown = 0.0, all_w = 0.0, any_w = 0.0;
  vec3 any_e = vec3(0.0);
  for (int j = -2; j <= 2; ++j)
    for (int i = -2; i <= 2; ++i) {
      ivec2 q = at + ivec2(i, j);
      vec2 quv = (vec2(q) + 0.5) / vec2(n1);
      vec2 d = (quv - v_uv) * vec2(n1);
      float near = exp(-dot(d, d) * 0.5);
      all_w += near;
      if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, n1))) continue;
      vec4 g = texelFetch(u_low, q, 0);
      if (g.a > 0.99) continue;  // not the body
      vec4 e = texelFetch(u_mask, ivec2(gl_FragCoord.xy + (quv - v_uv) / px), 0);
      body += near;
      shown += near * e.a;
      if (e.a < 0.02) continue;  // behind a wall
      int b = min(int(g.a * 255.0 + 0.5), 7);
      float s = (luma(g.rgb) - y[b]) / 0.1;
      float w = near * (exp(-s * s * 0.5) + 0.001);
      se[b] += w * e.rgb / e.a;
      sg[b] += w * g.rgb;
      sw[b] += w;
      any_e += near * e.rgb / e.a;
      any_w += near;
    }
  vec3 sum = vec3(0.0);
  float got = 0.0;
  for (int b = 0; b < 8; ++b) {
    if (cover[b] <= 0.0 || sw[b] <= 0.0) continue;
    vec3 c = se[b] / sw[b] * clamp((y[b] + 0.02) / (luma(sg[b] / sw[b]) + 0.02), 0.5, 1.8);
    sum += cover[b] * clamp(c, 0.0, 1.0);
    got += cover[b];
  }
  vec3 col = got > 0.0 ? sum / got : any_e / max(any_w, 1e-4);
  float a = alpha * shown / max(body, 1e-4);
  float away = 1.0 - smoothstep(0.0, 0.03, body / all_w);
  gl_FragColor = vec4(col * a, a) + raw * away * (1.0 - a);
}
)";

struct Sprite {
  bool ok = false, anim = false;  // anim: an area animation
  std::wstring path;
  HdsFile file;
};
struct Frame {
  unsigned hd = 0, low = 0, reg = 0;  // reg: version 2 files only
  uint64_t used = 0;
  size_t bytes = 0;
};

bool g_on = true, g_gl_tried = false, g_gl_ok = false;
engine::Gl g_gl;
unsigned g_mask_tex = 0, g_mask_fbo = 0;
int g_mask_w = 0, g_mask_h = 0, g_prev_fbo = 0, g_cmask[4] = {1, 1, 1, 1};
struct Program {
  unsigned id = 0;
  int target = -1, hd = -1, low = -1, mask = -1, px = -1, size = -1, reg = -1, fx = -1;
  int flat = -1, px_of = -1, t = -1, from = -1, flow = -1, flow_px = -1, rect = -1, to_rect = -1, ahead = -1, from_rect = -1, flow_rect = -1;
};
Program g_prog, g_prog_reg;  // version 1 / 2 files
using SpriteMap = std::map<std::string, Sprite>;
SpriteMap g_sprites, g_effects;  // every .HDS found at install (hires\\sprites, hires\\effects), tables read on first use
bool g_fx_on = false;
uint64_t g_fx_draws = 0, g_fx_again = 0;
int g_fx_dump = 0;  // probe: effect draws left to log
std::string g_fx_last;
std::unordered_map<std::string, Frame> g_frames;
size_t g_frame_bytes = 0;
FrameReader g_reader;  // reads the rest of an animation ahead, off the game thread
uint64_t g_ahead = 0;  // frames that were ready when they were needed
uint64_t g_frame_no = 0, g_draws = 0, g_recolored = 0, g_loads = 0, g_failed = 0, g_mismatch = 0, g_evicted = 0;
double g_load_ms_max = 0;
std::string g_last;
// The draw being taken over (Want -> End).
const Sprite* g_cur = nullptr;
const Frame* g_cur_frame = nullptr;
int g_cur_index = -1;

// In-between pictures of effects ([smooth] effects, effect_motion.h).
struct Motion {
  std::wstring path;
  bool read = false;
  std::vector<MotionPair> pairs;
};
std::map<std::string, Motion> g_motion;  // every effects\\*.HDM found at install
struct Clock {
  std::string key;  // BAM and cycle: the engine reuses a cell's memory
  EffectClock clock;
};
std::unordered_map<uint64_t, Clock> g_clocks;  // by the engine's cell
bool g_motion_on = false;
uint64_t g_between = 0;  // in-between pictures drawn
double g_delay = 0;
int g_steps_logged = 0;
float g_hold_t = -1;  // probe: every step stands here (look at an in-between picture)
struct Between {  // of the draw being taken over
  const Frame *from = nullptr, *to = nullptr, *flow = nullptr;
  const HdsFrame *from_frame = nullptr, *to_frame = nullptr;
  bool ahead = false;  // the engine is past `to`
  MotionPair pair;
  float t = -1;
} g_tw;

unsigned Compile(unsigned type, const char* src) {
  const unsigned s = g_gl.CreateShader(type);
  g_gl.ShaderSource(s, 1, &src, nullptr);
  g_gl.CompileShader(s);
  int ok = 0;
  g_gl.GetShaderiv(s, 0x8B81, &ok);
  if (ok) return s;
  char log[1024] = {};
  int n = 0;
  g_gl.GetShaderInfoLog(s, sizeof log, &n, log);
  Log("hires: sprite shader failed: %s", log);
  g_gl.DeleteShader(s);
  return 0;
}

unsigned NewTexture(unsigned filter) {
  unsigned t = 0;
  g_gl.GenTextures(1, &t);
  g_gl.BindTexture(kTex2D, t);
  g_gl.TexParameteri(kTex2D, kMinFilter, int(filter));
  g_gl.TexParameteri(kTex2D, kMagFilter, int(filter));
  g_gl.TexParameteri(kTex2D, kWrapS, int(kClampEdge));
  g_gl.TexParameteri(kTex2D, kWrapT, int(kClampEdge));
  return t;
}

bool MakeProgram(const char* fs, Program* p) {
  const unsigned v = Compile(0x8B31, kVs), f = Compile(0x8B30, fs);
  if (!v || !f) return false;
  p->id = g_gl.CreateProgram();
  g_gl.AttachShader(p->id, v);
  g_gl.AttachShader(p->id, f);
  g_gl.LinkProgram(p->id);
  g_gl.DeleteShader(v);
  g_gl.DeleteShader(f);
  int ok = 0;
  g_gl.GetProgramiv(p->id, 0x8B82, &ok);
  if (!ok) {
    Log("hires: sprite program link failed; sprites off");
    return false;
  }
  p->target = g_gl.GetUniformLocation(p->id, "u_target");
  p->hd = g_gl.GetUniformLocation(p->id, "u_hd");
  p->low = g_gl.GetUniformLocation(p->id, "u_low");
  p->mask = g_gl.GetUniformLocation(p->id, "u_mask");
  p->px = g_gl.GetUniformLocation(p->id, "u_px");
  p->size = g_gl.GetUniformLocation(p->id, "u_mask_size");
  p->reg = g_gl.GetUniformLocation(p->id, "u_reg");
  p->fx = g_gl.GetUniformLocation(p->id, "u_fx");
  p->t = g_gl.GetUniformLocation(p->id, "u_t");
  p->flat = g_gl.GetUniformLocation(p->id, "u_flat");
  p->px_of = g_gl.GetUniformLocation(p->id, "u_px_of");
  p->from = g_gl.GetUniformLocation(p->id, "u_from");
  p->flow = g_gl.GetUniformLocation(p->id, "u_flow");
  p->flow_px = g_gl.GetUniformLocation(p->id, "u_flow_px");
  p->rect = g_gl.GetUniformLocation(p->id, "u_rect");
  p->to_rect = g_gl.GetUniformLocation(p->id, "u_to_rect");
  p->ahead = g_gl.GetUniformLocation(p->id, "u_ahead");
  p->from_rect = g_gl.GetUniformLocation(p->id, "u_from_rect");
  p->flow_rect = g_gl.GetUniformLocation(p->id, "u_flow_rect");
  return true;
}

bool SetUpGl() {
  if (g_gl_tried) return g_gl_ok;
  g_gl_tried = true;
  const std::string miss = engine::LoadGl(&g_gl);
  if (!miss.empty() || !g_gl.CompressedTexImage2D) {
    Log("hires: sprites off, OpenGL: %s", miss.empty() ? "no compressed textures" : miss.c_str());
    return false;
  }
  if (!MakeProgram(kFs, &g_prog) || !MakeProgram(kFsRegions, &g_prog_reg)) return false;
  g_gl.GenFramebuffers(1, &g_mask_fbo);
  g_gl_ok = true;
  return true;
}

Sprite* GetSprite(SpriteMap& files, const char* res) {
  const auto it = files.find(res);
  if (it == files.end()) return nullptr;
  Sprite& s = it->second;
  if (!s.ok && !s.path.empty()) {
    const std::wstring path = std::move(s.path);
    s.path.clear();  // a bad file is tried once
    std::vector<uint8_t> b;
    uint64_t size = 0;
    const size_t need = ReadAt(path, 0, kHdsHeader, &b) ? HdsTablesSize(b.data(), b.size()) : 0;
    s.ok = need && ReadAt(path, 0, need, &b, &size) && ParseHds(b, size, &s.file);
    if (s.ok) s.path = path;
    Log(s.ok ? "hires: sprite %s: %zu frames, x%d" : "hires: sprite %s: bad .HDS file (engine sprite stays)", res,
        s.file.frames.size(), s.file.scale);
  }
  return s.ok ? &s : nullptr;
}

void Evict() {
  while (g_frame_bytes > kMaxTextureBytes) {
    auto old = g_frames.end();
    for (auto it = g_frames.begin(); it != g_frames.end(); ++it)
      if (it->second.used + 2 < g_frame_no && (old == g_frames.end() || it->second.used < old->second.used)) old = it;
    if (old == g_frames.end()) return;
    g_gl.DeleteTextures(1, &old->second.hd);
    g_gl.DeleteTextures(1, &old->second.low);
    if (old->second.reg) g_gl.DeleteTextures(1, &old->second.reg);
    g_frame_bytes -= old->second.bytes;
    g_frames.erase(old);
    ++g_evicted;
  }
}

// The frames the engine shows after this one (the rest of its cycle), read ahead.
void ReadAhead(const char* res, const Sprite& s, int cycle, int frame) {
  if (cycle < 0 || size_t(cycle) >= s.file.cycle_count.size()) return;
  const int n = s.file.cycle_count[size_t(cycle)];
  for (int k = 1; k < n && k <= 24; ++k) {
    const int i = s.file.FrameIndex(cycle, (frame + k) % n);
    if (i < 0) continue;
    const HdsFrame& f = s.file.frames[size_t(i)];
    char key[24];
    snprintf(key, sizeof key, "%s/%d", res, i);
    if (f.size && !g_frames.count(key)) g_reader.Ask(key, s.path, f.offset, f.size, s.file.Bc3Bytes(f) + s.file.LowBytes(f) + s.file.RegionBytes(f));
  }
}

const Frame* GetFrame(const char* res, const Sprite& s, int index) {
  char key[24];
  snprintf(key, sizeof key, "%s/%d", res, index);
  const auto it = g_frames.find(key);
  if (it != g_frames.end()) {
    it->second.used = g_frame_no;
    return it->second.hd ? &it->second : nullptr;
  }
  Evict();
  Frame& fr = g_frames[key];  // a frame that cannot be read stays here with no texture: not tried every draw
  fr.used = g_frame_no;
  const HdsFrame& f = s.file.frames[size_t(index)];
  if (!f.size) return nullptr;
  LARGE_INTEGER hz, t0, t1;
  QueryPerformanceFrequency(&hz);
  QueryPerformanceCounter(&t0);
  std::vector<uint8_t> z, raw;
  const size_t bc = s.file.Bc3Bytes(f), low = s.file.LowBytes(f), reg = s.file.RegionBytes(f);
  if (g_reader.Take(key, &raw)) {
    ++g_ahead;
  } else if (!ReadAt(s.path, f.offset, f.size, &z) || !Unpack(z.data(), z.size(), &raw, bc + low + reg)) {
    ++g_failed;
    Log("hires: sprite %s frame %d cannot be read", res, index);
    return nullptr;
  }
  engine::GlState saved;
  engine::SaveGlState(g_gl, &saved);
  g_gl.ActiveTexture(kTexture0);
  g_gl.PixelStorei(kUnpackAlign, 1);
  g_gl.PixelStorei(kUnpackRow, 0);
  fr.hd = NewTexture(kLinear);
  g_gl.CompressedTexImage2D(kTex2D, 0, kBc3, s.file.TexW(f), s.file.TexH(f), 0, int(bc), raw.data());
  fr.low = NewTexture(kLinear);
  g_gl.TexImage2D(kTex2D, 0, int(kRgba8), f.w + 2 * s.file.margin, f.h + 2 * s.file.margin, 0, kRgba, kUByte, raw.data() + bc);
  if (reg) {
    fr.reg = NewTexture(kNearest);
    g_gl.TexImage2D(kTex2D, 0, int(kR8), s.file.TexW(f), s.file.TexH(f), 0, kRed, kUByte, raw.data() + bc + low);
  }
  fr.bytes = bc + low + reg;
  g_frame_bytes += fr.bytes;
  engine::RestoreGlState(g_gl, saved);
  QueryPerformanceCounter(&t1);
  const double ms = double(t1.QuadPart - t0.QuadPart) * 1000.0 / double(hz.QuadPart);
  if (ms > g_load_ms_max) g_load_ms_max = ms;
  ++g_loads;
  return &fr;
}

// The motion map of pair i, in the frames' texture cache.
const Frame* GetFlow(const char* res, const Motion& m, int i) {
  char key[24];
  snprintf(key, sizeof key, "%s/m%d", res, i);
  const auto it = g_frames.find(key);
  if (it != g_frames.end()) {
    it->second.used = g_frame_no;
    return it->second.hd ? &it->second : nullptr;
  }
  Evict();
  Frame& fr = g_frames[key];
  fr.used = g_frame_no;
  const MotionPair& p = m.pairs[size_t(i)];
  std::vector<uint8_t> z, raw;
  if (!ReadAt(m.path, p.offset, p.size, &z) || !Unpack(z.data(), z.size(), &raw, size_t(p.w) * p.h * 4)) {
    ++g_failed;
    Log("hires: motion %s %d cannot be read", res, i);
    return nullptr;
  }
  engine::GlState saved;
  engine::SaveGlState(g_gl, &saved);
  g_gl.ActiveTexture(kTexture0);
  g_gl.PixelStorei(kUnpackAlign, 1);
  g_gl.PixelStorei(kUnpackRow, 0);
  fr.hd = NewTexture(kLinear);
  g_gl.TexImage2D(kTex2D, 0, int(kRgba8), p.w, p.h, 0, kRgba, kUByte, raw.data());
  fr.bytes = size_t(p.w) * p.h * 4;
  g_frame_bytes += fr.bytes;
  engine::RestoreGlState(g_gl, saved);
  ++g_loads;
  return &fr;
}

// Where between its last picture and this one the effect about to be drawn is.
void FindBetween(const engine::EngineSpriteDraw& c) {
  g_tw = {};
  if (!g_motion_on || !engine::InterpActive()) return;
  const auto mi = g_motion.find(c.resref);
  if (mi == g_motion.end()) return;
  Motion& m = mi->second;
  if (!m.read) {
    m.read = true;
    std::vector<uint8_t> b;
    uint64_t size = 0;
    const size_t need = ReadAt(m.path, 0, kHdmHeader, &b) ? HdmTableSize(b.data(), b.size()) : 0;
    const bool ok = need && ReadAt(m.path, 0, need, &b, &size) && ParseHdm(b, size, &m.pairs);
    Log(ok ? "hires: motion %s: %zu steps" : "hires: motion %s: bad .HDM file (no in-between pictures)", c.resref, m.pairs.size());
  }
  if (m.pairs.empty()) return;
  if (g_clocks.size() > 512)
    for (auto it = g_clocks.begin(); it != g_clocks.end();) it = it->second.clock.last_draw() + 600 < g_frame_no ? g_clocks.erase(it) : ++it;
  char key[16];
  snprintf(key, sizeof key, "%s/%d", c.resref, c.cycle);
  Clock& k = g_clocks[c.cell];
  if (k.key != key || k.clock.last_draw() + 60 < g_frame_no) k = {key, {}};
  const int was = k.clock.frame();
  const EffectClock::Pos at = k.clock.Step(g_cur_index, engine::InterpTicks(), engine::InterpAlpha(), g_frame_no);
  const int i = at.from < 0 ? -1 : FindPair(m.pairs, at.from, at.to);
  if (was != g_cur_index && g_steps_logged < 200) {  // how the engine steps the effects: ticks a picture, pictures skipped
    ++g_steps_logged;
    Log("hires: step %s cycle %d frame %d (entry %d to %d), %s, shown %.1f ticks late", c.resref, c.cycle, c.frame, was, g_cur_index,
        i >= 0 ? "in-between pictures" : at.from < 0 ? "none (first, paused or shared)" : "none (no such step in the file)", k.clock.delay());
  }
  if (i < 0) return;
  g_tw.from = GetFrame(c.resref, *g_cur, at.from);
  g_tw.to = GetFrame(c.resref, *g_cur, at.to);
  g_tw.flow = GetFlow(c.resref, m, i);
  if (!g_tw.from || !g_tw.to || !g_tw.flow) return;
  g_tw.to_frame = &g_cur->file.frames[size_t(at.to)];
  g_tw.ahead = at.to != g_cur_index;
  g_tw.from_frame = &g_cur->file.frames[size_t(at.from)];
  g_tw.pair = m.pairs[size_t(i)];
  g_tw.t = g_hold_t >= 0 ? g_hold_t : at.t;
  g_delay = k.clock.delay();
}

bool WantFrom(SpriteMap& files, const engine::EngineSpriteDraw& c) {
  Sprite* s = GetSprite(files, c.resref);
  if (!s || !SetUpGl()) return false;
  const int i = s->file.FrameIndex(c.cycle, c.frame);
  if (i < 0) return false;
  const HdsFrame& f = s->file.frames[size_t(i)];
  if (c.header && (c.w != f.w || c.h != f.h)) {  // another BAM of the same name (a mod): the engine's stays
    if (g_mismatch++ < 5)
      Log("hires: %s cycle %d frame %d is %dx%d in the game, %dx%d in the .HDS", c.resref, c.cycle, c.frame, c.w, c.h, f.w, f.h);
    return false;
  }
  char key[24];
  snprintf(key, sizeof key, "%s/%d", c.resref, i);
  if (!g_frames.count(key)) ReadAhead(c.resref, *s, c.cycle, c.frame);
  g_cur_frame = GetFrame(c.resref, *s, i);
  g_cur = s;
  g_cur_index = i;
  return g_cur_frame != nullptr;
}

// gl_world sprite replacement: is this cell ours?
bool Want(const engine::EngineSpriteDraw& c) { return g_on && WantFrom(g_sprites, c); }
bool WantFx(const engine::EngineSpriteDraw& c) {
  if (!g_fx_on || !WantFrom(g_effects, c)) return false;
  FindBetween(c);
  return true;
}

// The engine's quad goes into this buffer (as large as its viewport), cleared per creature.
bool Begin() {
  auto& gl = g_gl;
  int vp[4];
  gl.GetIntegerv(kViewport, vp);
  const int w = vp[0] + vp[2], h = vp[1] + vp[3];
  if (w <= 0 || h <= 0 || w > 16384 || h > 16384) return false;
  gl.GetIntegerv(0x8CA6 /*draw fbo*/, &g_prev_fbo);
  if (w != g_mask_w || h != g_mask_h) {
    engine::GlState saved;
    engine::SaveGlState(gl, &saved);
    gl.ActiveTexture(kTexture0);
    if (!g_mask_tex) g_mask_tex = NewTexture(kNearest);
    gl.BindTexture(kTex2D, g_mask_tex);
    gl.TexImage2D(kTex2D, 0, int(kRgba8), w, h, 0, kRgba, kUByte, nullptr);
    gl.BindFramebuffer(kFramebuffer, g_mask_fbo);
    gl.FramebufferTexture2D(kFramebuffer, kColor0, kTex2D, g_mask_tex, 0);
    const bool complete = gl.CheckFramebufferStatus(kFramebuffer) == kFbComplete;
    engine::RestoreGlState(gl, saved);
    if (!complete) {
      Log("hires: sprite buffer %dx%d incomplete; sprites off", w, h);
      g_on = false;
      return false;
    }
    g_mask_w = w;
    g_mask_h = h;
  }
  gl.BindFramebuffer(kDrawFb, g_mask_fbo);
  gl.GetIntegerv(0x0C23 /*colour writemask*/, g_cmask);
  gl.ColorMask(1, 1, 1, 1);  // the engine draws with alpha writes off
  float cc[4];
  gl.GetFloatv(0x0C22, cc);
  const bool sc = gl.IsEnabled(kScissor) != 0;
  if (sc) gl.Disable(kScissor);
  gl.ClearColor(0, 0, 0, 0);
  gl.Clear(0x4000);
  gl.ClearColor(cc[0], cc[1], cc[2], cc[3]);
  if (sc) gl.Enable(kScissor);
  return true;
}

// Probe: what the engine's own draw put into the buffer (colour and alpha as its shader gave them).
void LogBuffer(const engine::EngineSpriteDraw& c, const lighting::ViewMap& vm, const int blit[4], uint32_t flags) {
  float x0, y0, x1, y1;
  lighting::ToPhys(vm, float(blit[0]), float(blit[1]), &x0, &y0);
  lighting::ToPhys(vm, float(blit[2]), float(blit[3]), &x1, &y1);
  int l = int(std::min(x0, x1)), b = int(std::min(y0, y1)), r = int(std::max(x0, x1)), t = int(std::max(y0, y1));
  l = std::max(l, 0), b = std::max(b, 0), r = std::min(r, g_mask_w), t = std::min(t, g_mask_h);
  if (r <= l || t <= b) return;
  std::vector<uint8_t> px(size_t(r - l) * size_t(t - b) * 4);
  g_gl.BindFramebuffer(kReadFb, g_mask_fbo);
  g_gl.ReadPixels(l, b, r - l, t - b, kRgba, kUByte, px.data());
  uint64_t n = 0, s[4] = {}, hist[4] = {};
  for (size_t i = 0; i < px.size(); i += 4) {
    if (!px[i] && !px[i + 1] && !px[i + 2] && !px[i + 3]) continue;
    ++n;
    for (int k = 0; k < 4; ++k) s[k] += px[i + k];
    ++hist[px[i + 3] == 0 ? 0 : px[i + 3] < 128 ? 1 : px[i + 3] < 255 ? 2 : 3];
  }
  const double d = n ? double(n) : 1.0;
  Log("hires: effect %s %d/%d flags %08X: %llu px, mean %.0f %.0f %.0f, alpha %.0f (0: %llu, low: %llu, high: %llu, 255: %llu)", c.resref,
      c.cycle, c.frame, flags, static_cast<unsigned long long>(n), double(s[0]) / d, double(s[1]) / d, double(s[2]) / d, double(s[3]) / d,
      static_cast<unsigned long long>(hist[0]), static_cast<unsigned long long>(hist[1]), static_cast<unsigned long long>(hist[2]),
      static_cast<unsigned long long>(hist[3]));
}

void End(const engine::EngineSpriteDraw& c, const int blit[4], bool again, uint32_t flags) {
  auto& gl = g_gl;
  if (!again) {
    gl.ColorMask(g_cmask[0] != 0, g_cmask[1] != 0, g_cmask[2] != 0, g_cmask[3] != 0);
    gl.BindFramebuffer(kDrawFb, unsigned(g_prev_fbo));
  }
  engine::GlState saved;
  engine::SaveGlState(gl, &saved);
  const int vw = saved.viewport[2], vh = saved.viewport[3];
  float st[4];
  engine::WorldMatrix(st);
  if (vw > 0 && vh > 0 && st[0] != 0 && st[1] != 0) {
    const lighting::ViewMap vm = lighting::MakeViewMap(vw, vh, st, 0, 0);  // draw space
    for (unsigned cap : {kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);  // scissor stays the engine's
    const Program& p = g_cur_frame->reg ? g_prog_reg : g_prog;
    gl.UseProgram(p.id);
    gl.Uniform2f(p.target, float(vw), float(vh));
    gl.Uniform1i(p.hd, 0);
    gl.Uniform1i(p.low, 1);
    gl.Uniform1i(p.mask, 2);
    if (g_cur_frame->reg) {
      gl.Uniform1i(p.reg, 3);
      gl.ActiveTexture(kTexture0 + 3);
      gl.BindTexture(kTex2D, g_cur_frame->reg);
    } else {
      gl.Uniform1i(p.fx, !c.fx ? 0 : (flags & 0x208u) ? 2 : 1);
      gl.Uniform2f(p.px, 1.0f / vm.ax, 1.0f / vm.ay);
      gl.Uniform2f(p.size, float(g_mask_w), float(g_mask_h));
      gl.Uniform1i(p.flat, g_cur->anim ? 1 : 0);
      if (g_cur->anim) {
        const HdRect at = PlaceHd(g_cur->file.frames[size_t(g_cur_index)], g_cur->file.margin, c.anchor_x, c.anchor_y, c.mirror != 0);
        float ax, ay, bx, by;
        lighting::ToPhys(vm, c.mirror ? at.x1 : at.x0, at.y0, &ax, &ay);
        lighting::ToPhys(vm, c.mirror ? at.x0 : at.x1, at.y1, &bx, &by);
        gl.Uniform4f(p.px_of, ax, ay, bx - ax, by - ay);
      }
      const bool between = c.fx && g_tw.t >= 0;
      gl.Uniform1f(p.t, between ? g_tw.t : -1.0f);
      gl.Uniform1i(p.from, 3);
      gl.Uniform1i(p.flow, 4);
      if (between) {
        const int m = g_cur->file.margin;
        const auto rect = [&](int at, const HdsFrame& f) { gl.Uniform4f(at, float(-f.cx - m), float(-f.cy - m), float(f.w + 2 * m), float(f.h + 2 * m)); };
        rect(p.rect, g_cur->file.frames[size_t(g_cur_index)]);
        rect(p.to_rect, *g_tw.to_frame);
        rect(p.from_rect, *g_tw.from_frame);
        gl.Uniform1f(p.ahead, g_tw.ahead ? 1.0f : 0.0f);
        gl.Uniform4f(p.flow_rect, g_tw.pair.x, g_tw.pair.y, g_tw.pair.w, g_tw.pair.h);
        gl.Uniform1f(p.flow_px, float(g_tw.pair.scale) / 16.0f);
        gl.ActiveTexture(kTexture0 + 3);
        gl.BindTexture(kTex2D, g_tw.from->hd);
        gl.ActiveTexture(kTexture0 + 4);
        gl.BindTexture(kTex2D, g_tw.flow->hd);
        if (!again) ++g_between;
      }
    }
    gl.ActiveTexture(kTexture0 + 2);
    gl.BindTexture(kTex2D, g_mask_tex);
    gl.ActiveTexture(kTexture0 + 1);
    gl.BindTexture(kTex2D, g_cur_frame->low);
    gl.ActiveTexture(kTexture0);
    gl.BindTexture(kTex2D, c.fx && g_tw.t >= 0 ? g_tw.to->hd : g_cur_frame->hd);
    gl.Enable(kBlend);
    gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
    // The engine's blend of this blit; our colours are premultiplied (its 0x208: light on light, squared).
    switch (c.fx ? flags & 0x208u : 0u) {
      case 0x8: gl.BlendFuncSeparate(0x0307 /*1-DST_COLOR*/, kOne, 0x0307, kOne); break;
      case 0x200: gl.BlendFuncSeparate(0x0306 /*DST_COLOR*/, kOne, 0x0306, kOne); break;
      case 0x208: gl.BlendFuncSeparate(0x0300 /*SRC_COLOR*/, kOne, 0x0300, kOne); break;
      default: gl.BlendFuncSeparate(kOne, kOneMinusSrcA, kOne, kOneMinusSrcA);
    }
    const HdRect r = PlaceHd(g_cur->file.frames[size_t(g_cur_index)], g_cur->file.margin, c.anchor_x, c.anchor_y, c.mirror != 0);
    // Cover the engine's whole blit too: effects attached to the creature can reach past its frame.
    float x0 = r.x0 < blit[0] ? r.x0 : float(blit[0]), y0 = r.y0 < blit[1] ? r.y0 : float(blit[1]),
          x1 = r.x1 > blit[2] ? r.x1 : float(blit[2]), y1 = r.y1 > blit[3] ? r.y1 : float(blit[3]);
    if (c.fx && g_tw.t >= 0)  // and the two pictures it is between
      for (const HdsFrame* f : {g_tw.from_frame, g_tw.to_frame}) {
        const HdRect a = PlaceHd(*f, g_cur->file.margin, c.anchor_x, c.anchor_y, c.mirror != 0);
        x0 = std::min(x0, a.x0), y0 = std::min(y0, a.y0), x1 = std::max(x1, a.x1), y1 = std::max(y1, a.y1);
      }
    const float xs[4] = {x0, x1, x1, x0}, ys[4] = {y0, y0, y1, y1};
    gl.Begin(kQuads);
    for (int i = 0; i < 4; ++i) {
      float px, py, u = (xs[i] - r.x0) / (r.x1 - r.x0);
      if (c.mirror) u = 1.0f - u;
      lighting::ToPhys(vm, xs[i], ys[i], &px, &py);
      gl.TexCoord2f(u, (ys[i] - r.y0) / (r.y1 - r.y0));
      gl.Vertex2f(px, py);
    }
    gl.End();
    if (c.fx) {
      if (!again && g_fx_dump > 0) {
        --g_fx_dump;
        LogBuffer(c, vm, blit, flags);
      }
      ++(again ? g_fx_again : g_fx_draws);
      g_fx_last = c.resref;
    } else {
      if (!again) ++g_draws, g_recolored += g_cur_frame->reg != 0;
      g_last = c.resref;
    }
  }
  engine::RestoreGlState(gl, saved);
}

void PreDraw() {
  ++g_frame_no;
  engine::ArmWorldComposite();
}

// PSTF_HiresSprites([on]) -> "on=1 files=.. draws=.. recolored=.. loads=.. failed=.. mismatch=.. textures=.. load_ms_max=.. last=RES".
// on: 0/1 draws the engine's own sprites / ours (A/B shots).
int __cdecl LuaSprites(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on >= 0) g_on = on != 0;
  char b[400];
  snprintf(b, sizeof b, "on=%d files=%zu draws=%llu recolored=%llu loads=%llu ahead=%llu failed=%llu mismatch=%llu textures=%zu mb=%zu evicted=%llu load_ms_max=%.1f last=%s",
           g_on ? 1 : 0, g_sprites.size(), static_cast<unsigned long long>(g_draws), static_cast<unsigned long long>(g_recolored), static_cast<unsigned long long>(g_loads),
           static_cast<unsigned long long>(g_ahead),
           static_cast<unsigned long long>(g_failed), static_cast<unsigned long long>(g_mismatch), g_frames.size(), g_frame_bytes >> 20,
           static_cast<unsigned long long>(g_evicted), g_load_ms_max, g_last.c_str());
  Log("lua: PSTF_HiresSprites -> %s", b);
  engine::LuaPushString(L, b);
  return 1;
}

// PSTF_ScratchQuad() -> "base=14601AEC0 s0=x,y s1=x,y". The scratch-surface region our HD sprite
// replacement re-draws after a batch flush; base 0 = the engine's scratch reference did not match, so
// no re-draw is made (the sprites would then sample the first object of the batch).
int __cdecl LuaScratchQuad(engine::LuaState* L) {
  uint64_t base = 0;
  int xy[4] = {0, 0, 0, 0};
  engine::ScratchQuad(&base, xy);
  char b[160];
  snprintf(b, sizeof b, "base=%llX s0=%d,%d s1=%d,%d", static_cast<unsigned long long>(base),
           xy[0], xy[1], xy[2], xy[3]);
  Log("lua: PSTF_ScratchQuad -> %s", b);
  engine::LuaPushString(L, b);
  return 1;
}

// PSTF_HiresEffects([on[, n]]) (n = log what the engine drew for the next n effect draws) -> "on=1 files=.. draws=.. again=.. loads=.. failed=.. mismatch=.. textures=.. load_ms_max=.. last=RES"
// (again = effect mask and emissive copies; loads and later are shared with the sprites).
int __cdecl LuaEffects(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on >= 0) g_fx_on = on != 0 && !g_effects.empty();
  g_fx_dump = static_cast<int>(engine::LuaNumberArg(L, 2, g_fx_dump));
  char b[320];
  snprintf(b, sizeof b, "on=%d files=%zu draws=%llu again=%llu loads=%llu failed=%llu mismatch=%llu textures=%zu load_ms_max=%.1f last=%s",
           g_fx_on ? 1 : 0, g_effects.size(), static_cast<unsigned long long>(g_fx_draws), static_cast<unsigned long long>(g_fx_again),
           static_cast<unsigned long long>(g_loads), static_cast<unsigned long long>(g_failed), static_cast<unsigned long long>(g_mismatch),
           g_frames.size(), g_load_ms_max, g_fx_last.c_str());
  Log("lua: PSTF_HiresEffects -> %s", b);
  engine::LuaPushString(L, b);
  return 1;
}

// PSTF_EffectMotion([on[, t]]) (t 0..1 = every step stands there, -1 = runs) -> "on=1 files=.. between=.. cells=.. late=.. interp=.." (between = in-between pictures drawn,
// late = world ticks the last one was shown behind the engine).
int __cdecl LuaMotion(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on >= 0) g_motion_on = on != 0 && !g_motion.empty();
  g_hold_t = static_cast<float>(engine::LuaNumberArg(L, 2, -1));
  char b[200];
  snprintf(b, sizeof b, "on=%d files=%zu between=%llu cells=%zu late=%.1f interp=%d", g_motion_on ? 1 : 0, g_motion.size(),
           static_cast<unsigned long long>(g_between), g_clocks.size(), g_delay, engine::InterpActive() ? 1 : 0);
  Log("lua: PSTF_EffectMotion -> %s", b);
  engine::LuaPushString(L, b);
  return 1;
}

template <class Map>
void FindFiles(const std::wstring& dir, const wchar_t* pattern, Map* out) {
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((dir + pattern).c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    const std::wstring n(fd.cFileName);
    const size_t dot = n.find(L'.');
    if (dot == std::wstring::npos || dot == 0 || dot > 8) continue;
    std::string res;
    for (size_t i = 0; i < dot; ++i) res += char(towupper(n[i]));
    (*out)[res].path = dir + n;
  } while (FindNextFileW(h, &fd));
  FindClose(h);
}

}  // namespace

void InstallHiresSprites(const IniMap& ini) {
  dev::AddLuaFunction("PSTF_HiresSprites", &LuaSprites);
  dev::AddLuaFunction("PSTF_HiresEffects", &LuaEffects);
  dev::AddLuaFunction("PSTF_EffectMotion", &LuaMotion);
  dev::AddLuaFunction("PSTF_ScratchQuad", &LuaScratchQuad);  // works with HD off: base tells whether re-draws are possible
  g_on = IniBool(ini, "hires.sprites", false);
  const bool fx = IniBool(ini, "hires.effects", false), anims = IniBool(ini, "hires.animations", false);
  g_fx_on = fx || anims;  // one set of files: the engine draws an area animation as it draws an effect
  if (!g_on) Log("hires: HD sprites disabled in ini");
  if (!fx) Log("hires: HD effects disabled in ini");
  if (!anims) Log("hires: HD area animations disabled in ini");
  if (!g_on && !g_fx_on) return;
  wchar_t exe[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  const std::wstring game(exe);
  const std::wstring dir = game.substr(0, game.find_last_of(L"\\/") + 1) + L"pst_forever\\assets\\hires\\";
  if (g_on) FindFiles(dir + L"sprites\\", L"*.HDS", &g_sprites);
  for (const auto& [on, sub] : {std::pair(fx, L"effects\\"), std::pair(anims, L"anims\\")}) {
    if (!on) continue;
    const size_t had = g_effects.size();
    if (sub[0] == L'a') {
      SpriteMap found;
      FindFiles(dir + sub, L"*.HDS", &found);
      for (auto& [res, s] : found) s.anim = true;
      g_effects.merge(found);
    } else {
      FindFiles(dir + sub, L"*.HDS", &g_effects);
    }
    FindFiles(dir + sub, L"*.HDM", &g_motion);
    Log("hires: HD %s: %zu files", sub[0] == L'a' ? "area animations" : "effects", g_effects.size() - had);
  }
  g_motion_on = IniBool(ini, "smooth.effects", false) && !g_motion.empty();
  if (g_on && g_sprites.empty()) Log("hires: no HD sprites in pst_forever\\assets\\hires\\sprites (no .HDS)");
  g_on = g_on && !g_sprites.empty();
  g_fx_on = g_fx_on && !g_effects.empty();
  if (!g_on && !g_fx_on) return;
  if (!engine::GlWorldAvailable() || !engine::InstallGlowGather() || !engine::InstallWorldPreDraw(&PreDraw)) {
    g_on = g_fx_on = false;
    Log("hires: the creature draw hooks do not match; HD sprites and effects off");
    return;
  }
  engine::SetSpriteReplace(g_on ? &Want : nullptr, &Begin, &End);
  if (g_fx_on) engine::SetEffectReplace(&WantFx);
  if (g_fx_on) Log("hires: in-between pictures of effects %s: %zu motion files", g_motion_on ? "on" : "off", g_motion.size());
  Log("hires: HD sprites %s: %zu files, HD effects and area animations %s: %zu files", g_on ? "on" : "off", g_sprites.size(),
      g_fx_on ? "on" : "off", g_effects.size());
}

}  // namespace pstf::hires
