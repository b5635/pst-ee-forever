// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/hires/hires_sprites.h"

#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <list>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/config.h"
#include "core/engine_names.h"
#include "core/hit_fx.h"
#include "core/live_options.h"
#include "core/bg_loads.h"
#include "core/gameres.h"
#include "core/perf.h"
#include "core/sysmem.h"
#include "core/unpack.h"
#include "core/log.h"
#include "engine/combat.h"
#include "engine/frame.h"
#include "engine/sprites.h"
#include "engine/gl_world.h"
#include "engine/lua.h"
#include "engine/render.h"
#include "modules/dev/lua_bridge.h"
#include "modules/hires/effect_motion.h"
#include "modules/hires/frame_reader.h"
#include "modules/hires/preload_logic.h"
#include "modules/hires/preloader.h"
#include "modules/hires/sprite_file.h"
#include "modules/lighting/lighting_logic.h"
#include "modules/lighting/lighting_module.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::hires {
namespace {

constexpr unsigned kTex2D = 0x0DE1, kTexture0 = 0x84C0, kRgba = 0x1908, kRgba8 = 0x8058, kRed = 0x1903, kR8 = 0x8229, kUByte = 0x1401,
                   kMinFilter = 0x2801, kMagFilter = 0x2800, kWrapS = 0x2802, kWrapT = 0x2803, kClampEdge = 0x812F,
                   kNearest = 0x2600, kLinear = 0x2601, kBc3 = 0x83F3, kFramebuffer = 0x8D40, kDrawFb = 0x8CA9,
                   kReadFb = 0x8CA8, kColor0 = 0x8CE0, kFbComplete = 0x8CD5, kViewport = 0x0BA2, kScissor = 0x0C11,
                   kBlend = 0x0BE2, kDepth = 0x0B71, kCull = 0x0B44, kStencil = 0x0B90, kAlphaTest = 0x0BC0,
                   kOne = 1, kOneMinusSrcA = 0x0303, kFuncAdd = 0x8006, kQuads = 7, kUnpackAlign = 0x0CF5,
                   kUnpackRow = 0x0CF2;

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
  float w = 0.0, top = 0.0, drawn = 0.0;  // drawn: the share of the pixels round here the engine drew on
  for (int j = -2; j <= 2; ++j)
    for (int i = -2; i <= 2; ++i) {
      float k = exp(-float(i * i + j * j) / 2.88);
      vec4 t = texture(u_mask, (at_px + vec2(i, j) * u_px) / u_mask_size);
      e += k * t;
      top = max(top, t.a);
      drawn += k * step(0.004, t.a);
      w += k;
    }
  e /= w;
  drawn /= w;
  // Effects (light on black): the HD light times how much brighter the engine's is than the x1 art, per channel, so a
  // tint, the gamma and a wall's edge carry over. The buffer holds the engine's colour and alpha unmultiplied; with the
  // normal blend (u_fx 1) the opacity goes into the colour, the light blends (2) do not look at it.
  if (u_fx != 0) {
    float away = 1.0 - smoothstep(0.0, 0.03, low.a);
    // The glow outside the old outline has no engine pixel of its own: it follows the ones near it (+-9 px).
    vec4 we = e, wl = low;
    float wd = drawn;
    float out_of = max(u_t < 0.0 ? 0.0 : u_ahead, 1.0 - smoothstep(0.1, 0.5, low.a));
    if (u_flat >= 1) {
      const vec3 m = vec3(1.0 / 3.0);
      if (u_flat == 4) {  // probe: the engine's own picture
        gl_FragColor = e;
        return;
      }
      vec3 gain = u_flat == 3 ? vec3(1.0) : v_gain.rgb;
      float shown = (luma(e.rgb) + 0.004) / (luma(low.rgb * gain) + 0.004);  // behind a wall the engine has nothing here
      if (u_flat != 2) h *= mix(1.0, smoothstep(0.1, 0.5, shown), smoothstep(0.2, 0.6, low.a));
      vec3 c = h.rgb * gain;
      float a = mix(clamp(dot(h.rgb, m) * v_alpha.y, 0.0, 1.0), h.a, smoothstep(0.85, 0.97, v_alpha.x));
      if (u_fx == 1) c *= a / max(h.a, 0.01);
      gl_FragColor = vec4(c, a);
      return;
    }
    if (out_of > 0.0) {
      for (int j = -3; j <= 3; ++j)
        for (int i = -3; i <= 3; ++i) {
          vec2 o = vec2(i, j) * 3.0 * u_px, q = at_uv + 4.0 * (dx * o.x + dy * o.y);
          vec4 t = texture(u_mask, (at_px + o) / u_mask_size);
          we += t;
          wd += step(0.004, t.a);
          if (inside(q)) wl += texture(u_low, q);
        }
      e = mix(e, we, out_of);
      low = mix(low, wl, out_of);
      drawn = mix(drawn, wd, out_of);
    }
    // A step behind the engine, e and low are different pictures: at the rim of a halo that grows e is far brighter, and the
    // soft end of the light came out as a hard edge. Tints and fades only take light away, so then the gain stops at 1.
    float lag = u_t < 0.0 ? 0.0 : u_ahead;
    vec3 c = h.rgb * clamp((e.rgb + 0.02) / (low.rgb + 0.02), 0.0, mix(2.5, 1.0, lag));
    // The engine's alpha is the mean of the palette colour's channels (measured: PSTF_HiresEffects(1, n)), 1 for the
    // cells it adds to the scene: the HD colour's own mean, or the outline.
    const vec3 third = vec3(1.0 / 3.0);
    float t = clamp(e.a / max(low.a, 0.05), 0.0, 1.0);
    float glow = clamp(dot(h.rgb, third) * clamp(e.a / max(dot(low.rgb, third), 0.02), 0.0, mix(2.0, 1.0, lag)), 0.0, 1.0);
    // Whole: the engine draws the cell solid (alpha 1 all over it), no light. A step behind, that is asked of its own picture
    // alone: against the smaller halo shown, its bigger one passed for solid, and the rim was drawn at full strength.
    float whole = smoothstep(0.85, 0.97, mix(t, e.a / max(drawn, 0.02), lag)), a = mix(glow, h.a * t, whole);
    // The opacity is that of the light that is there (colour * outline): over the outline alone the soft edge, a bright
    // colour at a low alpha, came out stronger than the art it fades from: a pale line round every halo.
    if (u_fx == 1) c *= mix(glow, t, whole);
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

// The outline of a creature (Baldur.lua "Use Sprite Outlines", "Use Character Highlights"), the engine's FPSPRITE.GLSL and
// FPSELECT.GLSL done on the finished HD creature (u_body, premultiplied, window px) so it follows the smooth edge.
// u_px = window px per x1 pixel: the engine's widths are in those.
const char* kFsOutline = R"(#version 130
uniform sampler2D u_hd;
uniform vec2 u_px, u_mask_size;
uniform int u_fx;      // 1 rim, 2 highlight
uniform vec4 u_rect;   // highlight: colour; rim: x = uSpriteBlurAmount, yz = x1 px between samples
void main() {
  vec4 body = texelFetch(u_hd, ivec2(gl_FragCoord.xy), 0), line;
  if (body.a > 0.996) {
    gl_FragColor = body;
    return;
  }
  if (u_fx == 1) {  // the sprite's mean over 5x5 samples, made solid by the blur amount
    vec4 sum = vec4(0.0);
    for (int j = -2; j <= 2; ++j)
      for (int i = -2; i <= 2; ++i) sum += texture(u_hd, (gl_FragCoord.xy + vec2(i, j) * u_rect.yz * u_px) / u_mask_size);
    sum /= 25.0;
    float a = clamp(sum.a * u_rect.x, 0.0, 1.0);
    line = vec4(sum.rgb * a, a);
  } else {  // full on the body's edge, gone 3 x1 pixels further out
    float near = 100.0;
    for (int j = -8; j <= 8; ++j)
      for (int i = -8; i <= 8; ++i) {
        vec2 o = vec2(i, j) * 0.5;
        float d = length(o);
        if (d >= near || d > 4.0) continue;
        if (texture(u_hd, (gl_FragCoord.xy + o * u_px) / u_mask_size).a > 0.4) near = d;
      }
    float k = 1.0 - clamp((near - 0.5) / 3.0, 0.0, 1.0);
    line = vec4(u_rect.rgb * k * k, k) * u_rect.a;
  }
  gl_FragColor = body + line * (1.0 - body.a);
}
)";

// Two pictures of one creature made into one (JoinFrames), back and front, in texels of the joined picture. Pass 0 = the HD
// picture (straight alpha, as the files), pass 1 = its low-pass (sprites.py low_pass), from pass 0's result in u_hd.
const char* kFsJoin = R"(#version 130
uniform sampler2D u_hd, u_low;  // pass 0: back, front
uniform int u_fx;               // the pass
uniform vec4 u_rect;            // pass 0: texel offset of the back picture, of the front one
vec4 texel(sampler2D s, ivec2 p) {
  if (any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, textureSize(s, 0)))) return vec4(0.0);
  return texelFetch(s, p, 0);
}
void main() {
  ivec2 p = ivec2(gl_FragCoord.xy);
  if (u_fx == 0) {
    vec4 b = texel(u_hd, p - ivec2(u_rect.xy)), f = texel(u_low, p - ivec2(u_rect.zw));
    float a = f.a + b.a * (1.0 - f.a);
    vec3 c = a > 0.0 ? (f.rgb * f.a + b.rgb * b.a * (1.0 - f.a)) / a : b.rgb;
    if (a == 0.0) {  // see-through: the colour of the edge next to it, or filtering darkens that edge
      vec4 near = vec4(0.0);
      for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i) {
          vec4 t = texel(u_low, p + ivec2(i, j) - ivec2(u_rect.zw));
          near += vec4(t.rgb * t.a, t.a);
        }
      if (near.a > 0.0) c = near.rgb / near.a;
    }
    gl_FragColor = vec4(c, a);
    return;
  }
  vec4 sum = vec4(0.0);
  float w = 0.0;
  for (int j = -2; j <= 2; ++j)
    for (int i = -2; i <= 2; ++i) {
      float k = exp(-float(i * i + j * j) / 2.88);
      w += k;
      for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) {
          vec4 t = texel(u_hd, (p + ivec2(i, j)) * 4 + ivec2(x, y));
          sum += k * vec4(t.rgb * t.a, t.a);
        }
    }
  gl_FragColor = sum / (16.0 * w);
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
  std::list<std::string>::iterator lru;
  bool preloaded = false;  // uploaded by a preload and not drawn yet
};

bool g_on = false, g_gl_tried = false, g_gl_ok = false;
engine::Gl g_gl;
unsigned g_mask_tex = 0, g_mask_fbo = 0;
int g_mask_w = 0, g_mask_h = 0, g_prev_fbo = 0, g_cmask[4] = {1, 1, 1, 1};
struct Program {
  unsigned id = 0;
  int target = -1, hd = -1, low = -1, mask = -1, px = -1, size = -1, reg = -1, fx = -1;
  int flat = -1, px_of = -1, t = -1, from = -1, flow = -1, flow_px = -1, rect = -1, to_rect = -1, ahead = -1, from_rect = -1, flow_rect = -1;
};
Program g_prog, g_prog_reg;  // version 1 / 2 files
Program g_prog_outline, g_prog_join;
unsigned g_join_fbo = 0;
Sprite g_joined;                 // the creature of two pictures being drawn: its joined frame is entry 0
bool g_join_on = true;           // probe PSTF_HiresLayers(0): the old way, only the first picture in HD
uint64_t g_joins = 0, g_join_draws = 0, g_join_engine = 0;
unsigned g_body_tex = 0, g_body_fbo = 0;  // a creature with an outline: its finished picture, as large as the mask
uint64_t g_rims = 0, g_highlights = 0;    // outlines drawn
int g_outline_px = -1;                    // probe: pixels of the highlight's colour round the last highlighted creature
bool g_outline_measure = false;           // probe: count them at the next one
using SpriteMap = std::map<std::string, Sprite>;
SpriteMap g_sprites, g_effects;  // every .HDS found at install (hires\\sprites, hires\\effects), tables read on first use
bool g_fx_on = false;                       // effects or area animations: one set of files, drawn the same way
bool g_spells_on = false, g_anims_on = false;  // [hires] effects, animations
uint64_t g_fx_draws = 0, g_fx_again = 0;
int g_fx_dump = 0;  // probe: effect draws left to log
int g_flat_mode = 1;  // probe (PSTF_HiresEffects 3rd argument): area animation shader mode, u_flat
uint64_t g_fx_logged = 0, g_fx_logged_empty = 0;  // probe: logged effect draws, those whose engine picture was empty
std::string g_fx_last;
std::unordered_map<std::string, Frame> g_frames;
std::list<std::string> g_lru;  // keys of g_frames, most recently drawn first
size_t g_frame_bytes = 0;
// Frames on the GPU (a townie's 60 KB, a big spell's 1 MB): [hires] cache_mb, 0 = sized to this PC's free RAM and
// graphics memory (preload_logic.h ChooseCacheMb). Set when GL is first up.
size_t g_cache_bytes = size_t(512) << 20;
int g_cache_ini_mb = 0, g_vram_mb = 0;
bool g_cache_auto = false, g_gpu_shared = false;
std::string g_cache_why, g_gpu_name;
bool g_preload_ask = true;  // effect files the preload has not been told of (a file is read once)
bool g_preload_area = false, g_preload_fx = false, g_preloading = false, g_preload_full = false;
uint64_t g_preload_hits = 0, g_preload_wasted = 0, g_preload_bytes = 0, g_preload_frames = 0;
double g_preload_t0 = 0, g_fx_preload_done_ms = 0;
std::map<int, std::vector<std::string>> g_anim_codes;  // RESDATA.INI: animation id -> creature codes
std::set<std::string> g_area_codes;                    // creature codes asked for so far
Preloader& Pre() {
  static Preloader* p = new Preloader();  // never destroyed: its threads live as long as the game
  return *p;
}
void PreloadFull() {
  if (g_preload_full) return;
  g_preload_full = true;
  Pre().DropLowPriority();
  Log("hires: preload: the cache is %zu of %zu MB full (%d %% for preloads), the rest of the effects load when they are drawn",
      g_frame_bytes >> 20, g_cache_bytes >> 20, kPreloadSharePct);
}
// Reads the rest of an animation ahead, off the game thread. Never destroyed: its thread lives as long as the game, and
// glibc waits for ever at exit to destroy a condition variable a thread still waits on (the Linux game never closed).
FrameReader& g_reader = *new FrameReader();
uint64_t g_ahead = 0;  // frames that were ready when they were needed
uint64_t g_frame_no = 0, g_draws = 0, g_recolored = 0, g_loads = 0, g_failed = 0, g_mismatch = 0, g_evicted = 0;
double g_load_ms_max = 0;
std::string g_last;
std::map<std::string, uint64_t> g_res_draws;  // replacement draws per resref (probe PSTF_HiresDrawn)
// The draw being taken over (Want -> End).
const Sprite* g_cur = nullptr;
const Frame* g_cur_frame = nullptr;
int g_cur_index = -1;

// In-between pictures of effects ([smooth] effects, effect_motion.h).
struct Motion {
  std::wstring path;
  bool read = false;
  std::vector<MotionPair> pairs;
  uint64_t asked = 0;  // the drawn frame its missing maps were first asked for (GetFlow); 0 = none missing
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

// The cache's size, once GL is up (the renderer string names the adapter). Logs what it saw and why.
void SizeCache() {
  const unsigned char* gl_name = g_gl.GetString ? g_gl.GetString(0x1F01 /*GL_RENDERER*/) : nullptr;
  const std::string renderer = gl_name ? reinterpret_cast<const char*>(gl_name) : "";
  const sysmem::Ram ram = sysmem::ReadRam();
  const sysmem::Gpu gpu = sysmem::ReadGpu(renderer);
  // The card's own memory: the OS budget (DXGI), else what NVIDIA's driver says (GL_NVX_gpu_memory_info, dedicated KB).
  int gpu_mb = gpu.budget_mb > 0 ? gpu.budget_mb : gpu.dedicated_mb;
  const char* how = gpu.budget_mb > 0 ? "DXGI budget" : gpu.found ? "DXGI dedicated" : "unknown";
  if (!gpu.found) {
    while (g_gl.GetError && g_gl.GetError()) {
    }
    int kb[4] = {-1, -1, -1, -1};
    g_gl.GetIntegerv(0x9047 /*GPU_MEMORY_INFO_DEDICATED_VIDMEM_NVX*/, kb);
    if (kb[0] > 0 && !(g_gl.GetError && g_gl.GetError())) gpu_mb = kb[0] / 1024, how = "NVIDIA driver";
  }
  MemFacts m;
  m.ram_free_mb = ram.free_mb;
  m.ram_total_mb = ram.total_mb;
  m.gpu_mb = gpu_mb;
  m.shared = gpu.found && gpu.integrated;
  // Test probe: env PSTF_MEM_FAKE="free=9500,total=16000,gpu=0,shared=1" makes this PC look like another one (a 16 GB
  // laptop with integrated graphics); tools\memcap.ps1 then gives the game that PC's limit.
  if (const std::string env = plat::EnvVar("PSTF_MEM_FAKE"); !env.empty()) {
    const char* const fake = env.c_str();
    int v = 0;
    for (const char* p = fake; p && *p; p = strchr(p, ',') ? strchr(p, ',') + 1 : nullptr) {
      if (std::sscanf(p, "free=%d", &v) == 1) m.ram_free_mb = v;
      else if (std::sscanf(p, "total=%d", &v) == 1) m.ram_total_mb = v;
      else if (std::sscanf(p, "gpu=%d", &v) == 1) m.gpu_mb = v;
      else if (std::sscanf(p, "shared=%d", &v) == 1) m.shared = v != 0;
    }
    Log("hires: frame cache: PSTF_MEM_FAKE=%s: free %d MB, total %d MB, gpu %d MB, %s", fake, m.ram_free_mb, m.ram_total_mb, m.gpu_mb,
        m.shared ? "integrated" : "card");
  }
  const CacheChoice c = ChooseCacheMb(g_cache_ini_mb, m);
  g_cache_bytes = size_t(c.mb) << 20;
  g_cache_auto = c.automatic;
  g_cache_why = c.why;
  g_vram_mb = gpu_mb;
  g_gpu_shared = m.shared;
  g_gpu_name = gpu.found ? gpu.name : renderer;
  Log("hires: frame cache %d MB (%s, set by %s): %s; graphics '%s'%s, own memory %d MB (%s), %s; GL '%s'", c.mb,
      c.automatic ? "auto" : "ini cache_mb", c.why, sysmem::RamText(ram).c_str(), g_gpu_name.c_str(),
      gpu.found && !gpu.matched ? " (first adapter, no name match)" : "", gpu_mb, how,
      m.shared ? "integrated: shares the RAM" : "a card of its own", renderer.c_str());
  if (!c.automatic) {
    const CacheChoice a = ChooseCacheMb(0, m);
    if (c.mb > a.mb)
      Log("hires: frame cache: the ini's %d MB is more than auto would pick here (%d MB, %s): set cache_mb=0 if the game "
          "closes by itself", c.mb, a.mb, a.why);
  }
}

bool SetUpGl() {
  if (g_gl_tried) return g_gl_ok;
  g_gl_tried = true;
  const std::string miss = engine::LoadGl(&g_gl);
  if (!miss.empty() || !g_gl.CompressedTexImage2D) {
    Log("hires: sprites off, OpenGL: %s", miss.empty() ? "no compressed textures" : miss.c_str());
    return false;
  }
  if (!MakeProgram(kFs, &g_prog) || !MakeProgram(kFsRegions, &g_prog_reg) ||
      !MakeProgram(kFsOutline, &g_prog_outline) || !MakeProgram(kFsJoin, &g_prog_join))
    return false;
  g_gl.GenFramebuffers(1, &g_mask_fbo);
  g_gl.GenFramebuffers(1, &g_body_fbo);
  g_gl.GenFramebuffers(1, &g_join_fbo);
  g_gl_ok = true;
  SizeCache();
  return true;
}

// Tables of a creature's other animations, read on a thread when its first one is drawn: a fight's end (or start)
// turns the whole party to a new animation in the same frame, and these reads on the game thread were that stutter.
BackgroundLoads& Tables() {
  static BackgroundLoads* b = new BackgroundLoads(16u << 20);  // never destroyed: its thread lives as long as the game
  return *b;
}
std::set<std::string> g_families;  // creature codes whose tables were asked for
uint64_t g_tables_ahead = 0, g_tables_sync = 0;

void AskFamily(const std::string& res) {
  const std::string code = CreatureCode(res);
  if (code.empty() || !g_families.insert(code).second) return;
  for (const auto& [name, s] : g_sprites)
    if (!s.ok && !s.path.empty() && name != res && CreatureCode(name) == code) {
      const std::wstring path = s.path;
      Tables().Ask(name, [path](std::vector<uint8_t>* b, uint64_t* size) { return ReadHdsTables(path, b, size); });
    }
}

Sprite* GetSprite(SpriteMap& files, const char* res) {
  const auto it = files.find(res);
  if (it == files.end()) return nullptr;
  Sprite& s = it->second;
  if (!s.ok && !s.path.empty()) {
    const bool creature = &files == &g_sprites;
    const std::wstring path = std::move(s.path);
    s.path.clear();  // a bad file is tried once
    std::vector<uint8_t> b;
    uint64_t size = 0;
    const bool ahead = creature && Tables().Take(it->first, &b, &size);
    bool got = ahead;
    if (ahead) {
      ++g_tables_ahead;
    } else {
      perf::Scope timed("hires .HDS tables read");
      ++g_tables_sync;
      got = ReadHdsTables(path, &b, &size);
    }
    s.ok = got && ParseHds(b, size, &s.file);
    if (s.ok) s.path = path;
    if (s.ok)
      Log("hires: sprite %s: %zu frames, x%d%s", res, s.file.frames.size(), s.file.scale, ahead ? " (read ahead)" : "");
    else
      Log("hires: sprite %s: bad .HDS file (engine sprite stays)", res);
    if (creature) AskFamily(it->first);
  }
  return s.ok ? &s : nullptr;
}

// The cache, least recently drawn at the back. Frames drawn in the last two frames are never taken out.
void Touch(Frame& fr) {
  fr.used = g_frame_no;
  if (fr.lru != g_lru.begin()) g_lru.splice(g_lru.begin(), g_lru, fr.lru);
  if (fr.preloaded) {
    fr.preloaded = false;
    ++g_preload_hits;
  }
}
Frame& NewFrame(const std::string& key) {
  Frame& fr = g_frames[key];
  g_lru.push_front(key);
  fr.lru = g_lru.begin();
  return fr;
}
void DropFrame(std::unordered_map<std::string, Frame>::iterator it) {
  Frame& fr = it->second;
  if (fr.hd) g_gl.DeleteTextures(1, &fr.hd);
  if (fr.low) g_gl.DeleteTextures(1, &fr.low);
  if (fr.reg) g_gl.DeleteTextures(1, &fr.reg);
  g_frame_bytes -= fr.bytes;
  if (fr.preloaded) ++g_preload_wasted;
  g_lru.erase(fr.lru);
  g_frames.erase(it);
}
// Makes room for `more` bytes. False: everything in the cache was drawn just now.
bool Evict(size_t more = 0) {
  if (g_frame_bytes + more <= g_cache_bytes) return true;
  perf::Scope timed("hires evict");
  while (g_frame_bytes + more > g_cache_bytes && !g_lru.empty()) {
    const auto it = g_frames.find(g_lru.back());
    if (it->second.used + 2 >= g_frame_no && it->second.used) return false;
    DropFrame(it);
    ++g_evicted;
  }
  return g_frame_bytes + more <= g_cache_bytes;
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

void UploadFrame(Frame& fr, const HdsFile& file, const HdsFrame& f, const std::vector<uint8_t>& raw) {
  const size_t bc = file.Bc3Bytes(f), low = file.LowBytes(f), reg = file.RegionBytes(f);
  engine::GlState saved;
  engine::SaveGlState(g_gl, &saved);
  g_gl.ActiveTexture(kTexture0);
  g_gl.PixelStorei(kUnpackAlign, 1);
  g_gl.PixelStorei(kUnpackRow, 0);
  fr.hd = NewTexture(kLinear);
  g_gl.CompressedTexImage2D(kTex2D, 0, kBc3, file.TexW(f), file.TexH(f), 0, int(bc), raw.data());
  fr.low = NewTexture(kLinear);
  g_gl.TexImage2D(kTex2D, 0, int(kRgba8), f.w + 2 * file.margin, f.h + 2 * file.margin, 0, kRgba, kUByte, raw.data() + bc);
  if (reg) {
    fr.reg = NewTexture(kNearest);
    g_gl.TexImage2D(kTex2D, 0, int(kR8), file.TexW(f), file.TexH(f), 0, kRed, kUByte, raw.data() + bc + low);
  }
  fr.bytes = bc + low + reg;
  g_frame_bytes += fr.bytes;
  engine::RestoreGlState(g_gl, saved);
}

void UploadFlow(Frame& fr, const MotionPair& p, const std::vector<uint8_t>& raw) {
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
}

const Frame* GetFrame(const char* res, const Sprite& s, int index) {
  char key[24];
  snprintf(key, sizeof key, "%s/%d", res, index);
  const auto it = g_frames.find(key);
  if (it != g_frames.end()) {
    Touch(it->second);
    return it->second.hd ? &it->second : nullptr;
  }
  Evict();
  Frame& fr = NewFrame(key);  // a frame that cannot be read stays here with no texture: not tried every draw
  fr.used = g_frame_no;
  const HdsFrame& f = s.file.frames[size_t(index)];
  if (!f.size) return nullptr;
  const double t0 = perf::NowMs();
  std::vector<uint8_t> z, raw;
  if (g_reader.Take(key, &raw)) {
    ++g_ahead;
  } else {
    perf::Scope timed("hires frame read on the game thread");
    if (!ReadAt(s.path, f.offset, f.size, &z) ||
        !Unpack(z.data(), z.size(), &raw, s.file.Bc3Bytes(f) + s.file.LowBytes(f) + s.file.RegionBytes(f))) {
      ++g_failed;
      Log("hires: sprite %s frame %d cannot be read", res, index);
      return nullptr;
    }
  }
  {
    perf::Scope upload("hires frame upload");
    UploadFrame(fr, s.file, f, raw);
  }
  const double ms = perf::NowMs() - t0;
  if (ms > g_load_ms_max) g_load_ms_max = ms;
  ++g_loads;
  static int sync_logged = 0;
  // a slow read the engine waited for, or any read once the preload has all it was asked for: why was it not ready?
  if ((ms >= 4.0 || (g_preloading && Pre().stats().files_asked && !Pre().stats().queued)) && sync_logged < 300) {
    ++sync_logged;
    const auto st = Pre().stats();
    const auto ci = g_sprites.find(res);
    const bool creature = ci != g_sprites.end() && &ci->second == &s;
    Log("hires: %s frame %d read on the game thread (%.1f ms): %s, preload %s (queued %zu files, reading %d, %zu MB "
        "unpacked waiting), cache %zu of %zu MB", res, index, ms, creature ? "creature" : "effect",
        !g_preloading ? "off" : Pre().Asked(res, creature ? PreloadSet::kCreature : PreloadSet::kEffect) ? "asked for it"
                                                                                                        : "never asked for it",
        st.queued, st.busy, st.ready_bytes >> 20, g_frame_bytes >> 20, g_cache_bytes >> 20);
  }
  return &fr;
}

// The motion map of pair i, in the frames' texture cache. One that is not there yet is read on the thread with the rest of
// its effect, and until then the effect steps as the engine draws it: read here, they held a fight's frame for 13 ms.
constexpr uint64_t kFlowPatience = 240;  // drawn frames; then it is read here, which also says what is wrong with it
const Frame* GetFlow(const char* res, Motion& m, int i) {
  char key[24];
  snprintf(key, sizeof key, "%s/m%d", res, i);
  const auto it = g_frames.find(key);
  if (it != g_frames.end()) {
    Touch(it->second);
    return it->second.hd ? &it->second : nullptr;
  }
  std::vector<uint8_t> z, raw;
  const bool ahead = g_reader.Take(key, &raw, true);
  if (!ahead && (!m.asked || g_frame_no < m.asked + kFlowPatience)) {
    if (!m.asked) m.asked = g_frame_no;
    for (size_t k = 0; k < m.pairs.size(); ++k) {
      char other[24];
      snprintf(other, sizeof other, "%s/m%zu", res, k);
      const MotionPair& q = m.pairs[k];
      if (!g_frames.count(other)) g_reader.Ask(other, m.path, q.offset, q.size, size_t(q.w) * q.h * 4);
    }
    return nullptr;
  }
  m.asked = 0;
  Evict();
  Frame& fr = NewFrame(key);
  fr.used = g_frame_no;
  const MotionPair& p = m.pairs[size_t(i)];
  perf::Scope timed(ahead ? "hires motion map upload" : "hires motion map read+upload");
  if (!ahead && (!ReadAt(m.path, p.offset, p.size, &z) || !Unpack(z.data(), z.size(), &raw, size_t(p.w) * p.h * 4))) {
    ++g_failed;
    Log("hires: motion %s %d cannot be read", res, i);
    return nullptr;
  }
  UploadFlow(fr, p, raw);
  ++g_loads;
  return &fr;
}

// --- preloading ([hires] preload_area, preload_effects) -------------------------------------------------------------
// Pieces the preload threads unpacked go into the cache here, at most PumpBudgetMs per drawn frame. Creatures on the map
// (urgent) may push older frames out; effects stop at kPreloadSharePct of the cache.
UploadPace g_pace;

void PumpPreload() {
  if (!g_preloading || !SetUpGl()) return;
  perf::Scope timed("hires preload upload");
  const double t0 = perf::NowMs();
  const size_t share = g_cache_bytes / 100 * kPreloadSharePct;
  PreloadItem it;
  int n = 0;
  // A piece far over the budget names itself. Engine fact: right after an area's first frame (~400 ms) the next GL call
  // waits for the GPU (a 191 KB upload took 90 ms; skipped, the area render took the wait instead).
  static int slow_logged = 0;
  double ti = perf::NowMs();
  auto slow = [&](const PreloadItem& item, const char* what) {  // one piece far over the frame's budget: which and why
    const double now = perf::NowMs();
    if (now - ti > 10.0 && slow_logged < 40) {
      ++slow_logged;
      Log("hires: preload upload of %s piece %d (%zu KB) took %.1f ms: %s", item.res.c_str(), item.index, item.raw.size() >> 10,
          now - ti, what);
    }
    ti = now;
  };
  const bool tick = engine::InterpTickFrame();
  const double budget = PumpBudgetMs(engine::InterpSpareMs(), tick && engine::InterpActive(), Pre().stats().urgent_ready > 0);
  auto left = [&] { return budget - (perf::NowMs() - t0); };
  while (++n <= 256 && left() > 0 && Pre().Pop(&it, g_pace.MaxBytes(left(), n == 1 && (!tick || !engine::InterpActive())))) {
    ti = perf::NowMs();
    if (it.set == PreloadSet::kMotion) {
      const auto mi = g_motion.find(it.res);
      if (mi == g_motion.end()) continue;
      Motion& m = mi->second;
      if (it.index < 0) {
        if (!m.read) {
          m.pairs = std::move(it.pairs);
          m.read = true;
        }
        continue;
      }
      if (size_t(it.index) >= m.pairs.size()) continue;
      char key[24];
      snprintf(key, sizeof key, "%s/m%d", it.res.c_str(), it.index);
      if (g_frames.count(key)) continue;
      if (!it.urgent && g_frame_bytes + it.raw.size() > share) {
        PreloadFull();
        continue;
      }
      if (!Evict(it.raw.size())) continue;
      Frame& fr = NewFrame(key);
      UploadFlow(fr, m.pairs[size_t(it.index)], it.raw);
      g_pace.Took(it.raw.size(), perf::NowMs() - ti);
      fr.preloaded = true;
      g_preload_bytes += fr.bytes;
      ++g_preload_frames;
      slow(it, "motion map upload");
      continue;
    }
    SpriteMap& files = it.set == PreloadSet::kCreature ? g_sprites : g_effects;
    const auto si = files.find(it.res);
    if (si == files.end()) continue;
    Sprite& s = si->second;
    if (it.index < 0) {
      if (!s.ok && !s.path.empty()) {
        s.file = std::move(it.file);
        s.ok = true;
      }
      slow(it, "file tables");
      continue;
    }
    if (!s.ok || size_t(it.index) >= s.file.frames.size()) continue;
    char key[24];
    snprintf(key, sizeof key, "%s/%d", it.res.c_str(), it.index);
    if (g_frames.count(key)) continue;
    const HdsFrame& f = s.file.frames[size_t(it.index)];
    if (it.raw.size() != s.file.Bc3Bytes(f) + s.file.LowBytes(f) + s.file.RegionBytes(f)) continue;
    if (!it.urgent && g_frame_bytes + it.raw.size() > share) {
      PreloadFull();
      continue;
    }
    if (!Evict(it.raw.size())) continue;
    slow(it, "making room in the cache");
    Frame& fr = NewFrame(key);
    UploadFrame(fr, s.file, f, it.raw);
    g_pace.Took(it.raw.size(), perf::NowMs() - ti);
    fr.preloaded = true;
    g_preload_bytes += fr.bytes;
    ++g_preload_frames;
    slow(it, "frame upload");
  }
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

// One picture of two, in the frames' cache under both their keys. Null = no room or an incomplete buffer.
const Frame* JoinedFrame(const std::string& key, const HdsFrame& j, const HdsFile& file, const Frame& back, const HdsFrame& bf,
                         const Frame& front, const HdsFrame& ff) {
  const auto it = g_frames.find(key);
  if (it != g_frames.end()) {
    Touch(it->second);
    return it->second.hd ? &it->second : nullptr;
  }
  perf::Scope timed("hires creature and weapon joined");
  Evict();
  Frame& fr = NewFrame(key);
  fr.used = g_frame_no;
  auto& gl = g_gl;
  const int w = file.TexW(j), h = file.TexH(j), lw = j.w + 2 * file.margin, lh = j.h + 2 * file.margin;
  engine::GlState saved;
  engine::SaveGlState(gl, &saved);
  gl.ActiveTexture(kTexture0);
  fr.hd = NewTexture(kLinear);
  gl.TexImage2D(kTex2D, 0, int(kRgba8), w, h, 0, kRgba, kUByte, nullptr);
  fr.low = NewTexture(kLinear);
  gl.TexImage2D(kTex2D, 0, int(kRgba8), lw, lh, 0, kRgba, kUByte, nullptr);
  for (unsigned cap : {kDepth, kCull, kStencil, kAlphaTest, kScissor, kBlend}) gl.Disable(cap);
  gl.ColorMask(1, 1, 1, 1);
  gl.BindFramebuffer(kFramebuffer, g_join_fbo);
  const Program& p = g_prog_join;
  gl.UseProgram(p.id);
  gl.Uniform1i(p.hd, 0);
  gl.Uniform1i(p.low, 1);
  gl.Uniform4f(p.rect, float((j.cx - bf.cx) * file.scale), float((j.cy - bf.cy) * file.scale), float((j.cx - ff.cx) * file.scale),
               float((j.cy - ff.cy) * file.scale));
  bool ok = true;
  for (int pass = 0; pass < 2 && ok; ++pass) {
    const int tw = pass ? lw : w, th = pass ? lh : h;
    gl.ActiveTexture(kTexture0 + 1);
    gl.BindTexture(kTex2D, pass ? 0 : front.hd);
    gl.ActiveTexture(kTexture0);
    gl.BindTexture(kTex2D, pass ? fr.hd : back.hd);
    gl.FramebufferTexture2D(kFramebuffer, kColor0, kTex2D, pass ? fr.low : fr.hd, 0);
    ok = gl.CheckFramebufferStatus(kFramebuffer) == kFbComplete;
    if (!ok) break;
    gl.Viewport(0, 0, tw, th);
    gl.Uniform2f(p.target, float(tw), float(th));
    gl.Uniform1i(p.fx, pass);
    gl.Begin(kQuads);
    gl.Vertex2f(0, 0);
    gl.Vertex2f(float(tw), 0);
    gl.Vertex2f(float(tw), float(th));
    gl.Vertex2f(0, float(th));
    gl.End();
  }
  gl.FramebufferTexture2D(kFramebuffer, kColor0, kTex2D, 0, 0);
  engine::RestoreGlState(gl, saved);
  if (!ok) {
    Log("hires: %s: join buffer %dx%d incomplete (engine sprite stays)", key.c_str(), w, h);
    gl.DeleteTextures(1, &fr.hd);
    gl.DeleteTextures(1, &fr.low);
    fr.hd = fr.low = 0;
    return nullptr;
  }
  fr.bytes = size_t(w) * h * 4 + size_t(lw) * lh * 4;
  g_frame_bytes += fr.bytes;
  ++g_joins;
  return &fr;
}

// gl_world: a creature of several pictures, back to front. Two with HD art become one picture, so the colours, the walls,
// the outline and the lighting's copies all work as for a creature painted with its weapon.
engine::Layers WantLayers(const engine::EngineSpriteDraw* c, int n) {
  using engine::Layers;
  if (!g_on || !g_join_on) return Layers::kNotMine;
  const engine::EngineSpriteDraw* piece[2] = {};
  int pieces = 0;
  for (int i = 0; i < n; ++i) {
    if (c[i].header && PlaceholderFrame(c[i].w, c[i].h)) continue;
    if (strncmp(c[i].resref, c[0].resref, 4)) return Layers::kNotMine;  // something else in the surface (an effect)
    if (pieces == 2) return Layers::kEngine;
    piece[pieces++] = &c[i];
  }
  if (pieces < 2) return Layers::kNotMine;
  if (!g_sprites.count(piece[0]->resref) && !g_sprites.count(piece[1]->resref)) return Layers::kNotMine;
  const Sprite* s[2] = {};
  const Frame* f[2] = {};
  int at[2] = {};
  for (int i = 0; i < 2; ++i) {
    f[i] = WantFrom(g_sprites, *piece[i]) ? g_cur_frame : nullptr;
    s[i] = f[i] ? g_cur : GetSprite(g_sprites, piece[i]->resref);
    at[i] = f[i] ? g_cur_index : s[i] ? s[i]->file.FrameIndex(piece[i]->cycle, piece[i]->frame) : -1;
    if (at[i] >= 0 && !s[i]->file.frames[size_t(at[i])].size) return Layers::kNotMine;  // an empty frame: the other is all there is
    // one picture sharp and the other not looks worse than both as the game has them; recoloured ones do not join
    if (!f[i] || f[i]->reg || (i && (s[0]->file.scale != s[1]->file.scale || s[0]->file.margin != s[1]->file.margin)) || s[i]->file.scale != 4) {
      static std::set<std::string> told;
      if (told.insert(piece[i]->resref).second)
        Log("hires: %s with %s: no HD picture of both, the engine's stay", piece[i]->resref, piece[1 - i]->resref);
      ++g_join_engine;
      return Layers::kEngine;
    }
  }
  const HdsFrame &a = s[0]->file.frames[size_t(at[0])], &b = s[1]->file.frames[size_t(at[1])];
  const HdsFrame j = JoinFrames(a, b);
  g_joined.ok = true;
  g_joined.file.scale = s[0]->file.scale;
  g_joined.file.margin = s[0]->file.margin;
  g_joined.file.frames.assign(1, j);
  char key[48];
  snprintf(key, sizeof key, "%s/%d+%s/%d", piece[0]->resref, at[0], piece[1]->resref, at[1]);
  g_cur_frame = JoinedFrame(key, j, g_joined.file, *f[0], a, *f[1], b);
  g_cur = &g_joined;
  g_cur_index = 0;
  if (!g_cur_frame) return Layers::kEngine;
  ++g_join_draws;
  for (int i = 0; i < 2; ++i) ++g_res_draws[piece[i]->resref];
  return Layers::kReplace;
}

// gl_world sprite replacement: is this cell ours?
bool Want(const engine::EngineSpriteDraw& c) { return g_on && WantFrom(g_sprites, c); }
bool WantFx(const engine::EngineSpriteDraw& c) {
  if (!g_fx_on) return false;
  if (!g_spells_on || !g_anims_on) {
    const auto it = g_effects.find(c.resref);
    if (it == g_effects.end() || !(it->second.anim ? g_anims_on : g_spells_on)) return false;
  }
  if (!WantFrom(g_effects, c)) return false;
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
    bool complete = gl.CheckFramebufferStatus(kFramebuffer) == kFbComplete;
    if (!g_body_tex) g_body_tex = NewTexture(kLinear);
    gl.BindTexture(kTex2D, g_body_tex);
    gl.TexImage2D(kTex2D, 0, int(kRgba8), w, h, 0, kRgba, kUByte, nullptr);
    gl.BindFramebuffer(kFramebuffer, g_body_fbo);
    gl.FramebufferTexture2D(kFramebuffer, kColor0, kTex2D, g_body_tex, 0);
    complete = complete && gl.CheckFramebufferStatus(kFramebuffer) == kFbComplete;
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
  ++g_fx_logged;
  if (n == 0) ++g_fx_logged_empty;  // the engine's quad left nothing in our buffer: the HD image would be erased as "behind a wall"
  const double d = n ? double(n) : 1.0;
  Log("hires: effect %s %d/%d (HD entry %d) at %d,%d blit %d,%d..%d,%d flags %08X: %llu px, mean %.0f %.0f %.0f, alpha %.0f (0: %llu, "
      "low: %llu, high: %llu, 255: %llu)", c.resref, c.cycle, c.frame, g_cur_index, c.anchor_x, c.anchor_y, blit[0], blit[1], blit[2],
      blit[3], flags, static_cast<unsigned long long>(n), double(s[0]) / d, double(s[1]) / d, double(s[2]) / d, double(s[3]) / d,
      static_cast<unsigned long long>(hist[0]), static_cast<unsigned long long>(hist[1]), static_cast<unsigned long long>(hist[2]),
      static_cast<unsigned long long>(hist[3]));
}

// Probe: pixels near the highlight's colour in the window rect round the creature, as the world shows them now.
int CountColour(int l, int b, int r, int t, const float rgba[4]) {
  l = std::max(l, 0), b = std::max(b, 0), r = std::min(r, g_mask_w), t = std::min(t, g_mask_h);
  if (r <= l || t <= b) return 0;
  std::vector<uint8_t> px(size_t(r - l) * size_t(t - b) * 4);
  g_gl.BindFramebuffer(kReadFb, unsigned(g_prev_fbo));
  g_gl.ReadPixels(l, b, r - l, t - b, kRgba, kUByte, px.data());
  int n = 0;
  for (size_t i = 0; i < px.size(); i += 4) {
    bool is = true;
    for (int k = 0; k < 3; ++k) is = is && std::abs(int(px[i + size_t(k)]) - int(rgba[k] * 255.0f)) < 60;
    n += is;
  }
  return n;
}

// The creature in g_body_tex with its outline, over the engine's target. x0..y1: the creature's quad, draw space.
void DrawOutline(const engine::EngineSpriteDraw& c, const lighting::ViewMap& vm, const engine::GlState& saved, float x0, float y0,
                 float x1, float y1) {
  auto& gl = g_gl;
  gl.BindFramebuffer(kDrawFb, unsigned(g_prev_fbo));
  gl.ColorMask(saved.color_mask[0] != 0, saved.color_mask[1] != 0, saved.color_mask[2] != 0, saved.color_mask[3] != 0);
  if (saved.scissor) gl.Enable(kScissor);
  const Program& p = g_prog_outline;
  gl.UseProgram(p.id);
  gl.Uniform2f(p.target, float(saved.viewport[2]), float(saved.viewport[3]));
  gl.Uniform1i(p.hd, 0);
  gl.Uniform1i(p.fx, c.outline);
  gl.Uniform2f(p.px, 1.0f / vm.ax, 1.0f / vm.ay);
  gl.Uniform2f(p.size, float(g_mask_w), float(g_mask_h));
  if (c.outline == engine::kOutlineHighlight)
    gl.Uniform4f(p.rect, c.outline_rgba[0], c.outline_rgba[1], c.outline_rgba[2], c.outline_rgba[3]);
  else
    gl.Uniform4f(p.rect, c.outline_blur, c.outline_step[0], c.outline_step[1], 0);
  gl.ActiveTexture(kTexture0);
  gl.BindTexture(kTex2D, g_body_tex);
  constexpr float kReach = 4.0f;  // x1 px the outline goes past the body
  const float xs[4] = {x0 - kReach, x1 + kReach, x1 + kReach, x0 - kReach}, ys[4] = {y0 - kReach, y0 - kReach, y1 + kReach, y1 + kReach};
  gl.Begin(kQuads);
  for (int i = 0; i < 4; ++i) {
    float px, py;
    lighting::ToPhys(vm, xs[i], ys[i], &px, &py);
    gl.Vertex2f(px, py);
  }
  gl.End();
  if (c.outline == engine::kOutlineRim && g_rims == 0)
    Log("hires: sprite outlines on: blur %.1f, samples %.2f x %.2f px apart", c.outline_blur, c.outline_step[0], c.outline_step[1]);
  ++(c.outline == engine::kOutlineHighlight ? g_highlights : g_rims);
}

void End(const engine::EngineSpriteDraw& c, const int blit[4], bool again, uint32_t flags) {
  auto& gl = g_gl;
  if (!again && g_fx_dump > 0 && c.fx) {
    int fb = -1, st = -1, sc = -1;
    gl.GetIntegerv(0x8CA6 /*draw fbo*/, &fb);
    st = gl.IsEnabled(kStencil) ? 1 : 0;
    sc = gl.IsEnabled(kScissor) ? 1 : 0;
    int box[4] = {};
    gl.GetIntegerv(0x0C10 /*scissor box*/, box);
    Log("hires: effect %s end: draw fbo %d (ours %u, before %d), stencil %d, scissor %d %d,%d %dx%d", c.resref, fb, g_mask_fbo, g_prev_fbo, st, sc,
        box[0], box[1], box[2], box[3]);
  }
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
      gl.Uniform1i(p.fx, !c.fx ? 0 : (flags & 0x208u) && !c.soft ? 2 : 1);  // soft: colour * opacity, as in the normal blend
      gl.Uniform2f(p.px, 1.0f / vm.ax, 1.0f / vm.ay);
      gl.Uniform2f(p.size, float(g_mask_w), float(g_mask_h));
      gl.Uniform1i(p.flat, g_cur->anim ? g_flat_mode : 0);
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
    const bool outline = c.outline && !again;  // the copies are the body alone
    if (outline) {
      gl.BindFramebuffer(kDrawFb, g_body_fbo);
      gl.ColorMask(1, 1, 1, 1);
      gl.Disable(kScissor);
      gl.ClearColor(0, 0, 0, 0);
      gl.Clear(0x4000);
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
    if (outline) DrawOutline(c, vm, saved, x0, y0, x1, y1);
    if (!again && g_outline_measure && (flags & 0x10000000u)) {  // the creature under the cursor
      g_outline_measure = false;
      float l, t, rt, b;
      lighting::ToPhys(vm, x0 - 4, y0 - 4, &l, &t);
      lighting::ToPhys(vm, x1 + 4, y1 + 4, &rt, &b);
      const float green[4] = {0, 1, 0, 1};
      g_outline_px = CountColour(int(std::min(l, rt)), int(std::min(t, b)), int(std::max(l, rt)), int(std::max(t, b)),
                                 c.outline == engine::kOutlineHighlight ? c.outline_rgba : green);
    }
    if (!again && g_cur != &g_joined) ++g_res_draws[c.resref];  // probe PSTF_HiresDrawn: which .HDS files are really drawn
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

// Creatures on the map: every animation of each kind (RESDATA.INI codes), checked once a second; a new area starts over.
void ScanArea() {
  static double next = 0;
  static uint64_t last_area = 0;
  const double now = perf::NowMs();
  if (now < next) return;
  next = now + 1000.0;
  const uint64_t area = engine::VisibleAreaKey();
  if (!area) return;
  if (area != last_area) {
    last_area = area;
    g_area_codes.clear();
    Pre().ForgetSet(PreloadSet::kCreature);
  }
  // The party first: the player moves them at once (a walk started a few seconds after a load read its frames on the
  // game thread, 119 ms, 2026-12-10: the party's kinds came last of 255 files). Then the rest, as the engine lists them.
  std::vector<engine::SpriteInfo> order;
  const std::vector<int32_t> party = engine::PartyIds();
  std::vector<engine::SpriteInfo> all = engine::AllSprites();
  for (int32_t pid : party)
    for (const auto& o : all)
      if (o.id == pid) order.push_back(o);
  for (const auto& o : all)
    if (std::find(party.begin(), party.end(), o.id) == party.end()) order.push_back(o);
  std::vector<std::string> fresh;
  int sprites = 0, unknown = 0;
  for (const auto& o : order) {
    if (o.area != area) continue;
    ++sprites;
    const int id = engine::SpriteAnimId(o.id);
    auto it = g_anim_codes.find(id);
    if (it == g_anim_codes.end()) it = g_anim_codes.find(AnimSection(id));  // as gore's armour table
    if (it == g_anim_codes.end()) {
      ++unknown;
      continue;
    }
    for (const std::string& c : it->second)
      if (g_area_codes.insert(c).second) fresh.push_back(c);
  }
  if (fresh.empty()) return;
  size_t files = 0;
  std::string list;
  for (const std::string& code : fresh)  // in that order: the threads read the urgent queue first in, first out
    for (const auto& [name, s] : g_sprites) {
      if (s.path.empty() || AnimCode(name) != code) continue;
      if (s.ok && !s.file.frames.empty()) {  // all of it still in the cache: nothing to read
        char key[24];
        snprintf(key, sizeof key, "%s/%zu", name.c_str(), s.file.frames.size() - 1);
        if (g_frames.count(key)) continue;
      }
      files += Pre().Ask({name, s.path, PreloadSet::kCreature, true}) ? 1 : 0;
      // Its tables at once, on the small-loads thread: the preload hands them over only at upload speed, behind the
      // frames before them, and a creature drawn first reads them on the game thread (a fight 1.5 s after a load).
      if (!s.ok) {
        const std::wstring path = s.path;
        Tables().Ask(name, [path](std::vector<uint8_t>* b, uint64_t* size) { return ReadHdsTables(path, b, size); });
      }
    }
  // the ground icons of what a creature drops (tools/hires/ground_bams.txt), once per area: a pile can show up at any time
  for (auto it = g_sprites.lower_bound("WMT"); it != g_sprites.end() && it->first.rfind("WMT", 0) == 0; ++it)
    if (!it->second.path.empty()) files += Pre().Ask({it->first, it->second.path, PreloadSet::kCreature, true}) ? 1 : 0;
  for (const std::string& c : fresh) list += (list.empty() ? "" : ",") + c;
  Log("hires: preload: %d creatures on the map, new kinds %s (the party's first): %zu HD files%s", sprites, list.c_str(), files,
      unknown ? " (some animation ids are not in RESDATA.INI)" : "");
  lighting::PreloadDepth(fresh);
}

// Every effect and area animation (and their in-between maps), once, from the first world frame on.
void StartEffectPreload() {
  if (!g_preload_ask || !g_preload_fx) return;
  g_preload_ask = false;
  size_t n = 0, m = 0;
  for (const auto& [name, s] : g_effects)
    if (!s.path.empty() && (s.anim ? g_anims_on : g_spells_on)) n += Pre().Ask({name, s.path, PreloadSet::kEffect, false}) ? 1 : 0;
  if (g_motion_on)
    for (const auto& [name, mo] : g_motion) m += Pre().Ask({name, mo.path, PreloadSet::kMotion, false}) ? 1 : 0;
  g_preload_t0 = perf::NowMs();
  Log("hires: preload: %zu effect and area animation files, %zu in-between files", n, m);
}

void PreloadReport() {
  static bool done = false;
  if (done || !g_preload_fx || g_preload_t0 <= 0) return;
  const auto st = Pre().stats();
  if (st.queued || st.ready_bytes || st.busy) return;
  done = true;
  g_fx_preload_done_ms = perf::NowMs() - g_preload_t0;
  // "preloaded" counts every frame put in, also those the creatures on the map pushed out again (so it can pass the cache).
  Log("hires: preload: done after %.1f s: %llu files (%llu left for later, %llu unreadable), %llu MB preloaded (%llu frames, "
      "some pushed out again), cache %zu of %zu MB%s; %s",
      g_fx_preload_done_ms / 1000.0, static_cast<unsigned long long>(st.files_done), static_cast<unsigned long long>(st.dropped),
      static_cast<unsigned long long>(st.failed), static_cast<unsigned long long>(g_preload_bytes >> 20),
      static_cast<unsigned long long>(g_preload_frames), g_frame_bytes >> 20, g_cache_bytes >> 20, g_preload_full ? ", stopped when full" : "",
      sysmem::RamText(sysmem::ReadRam()).c_str());
}

void PreDraw() {
  ++g_frame_no;
  engine::ArmWorldComposite();
  if (!g_preloading) return;
  if (g_preload_area && g_on) ScanArea();
  StartEffectPreload();
  PumpPreload();
  PreloadReport();
}

// PSTF_HiresPreload() -> "cache=MB vram=MB used=MB frames=N preloaded=MB/N hits=N wasted=N asked=N done=N failed=N
// dropped=N (effects left for later: the cache filled) queued=N ready=MB full=0|1 fx_s=seconds (0 = not done) area=0|1 fx=0|1 (the two preloads on) kinds=HLM,ANN,..
// auto=0|1 (cache sized by ChooseCacheMb) shared=0|1 (integrated graphics) ram_free=MB private=MB peak=MB (this process) why=what set the size".
int __cdecl LuaPreload(engine::LuaState* L) {
  const auto st = Pre().stats();
  const sysmem::Ram ram = sysmem::ReadRam();
  std::string kinds;
  for (const auto& k : g_area_codes) kinds += (kinds.empty() ? "" : ",") + k;
  char b[1024];
  snprintf(b, sizeof b,
           "cache=%zu vram=%d used=%zu frames=%zu preloaded=%llu/%llu hits=%llu wasted=%llu asked=%llu done=%llu failed=%llu dropped=%llu "
           "queued=%zu ready=%zu full=%d fx_s=%.1f area=%d fx=%d kinds=%s auto=%d shared=%d ram_free=%d private=%d peak=%d why=%s",
           g_cache_bytes >> 20, g_vram_mb, g_frame_bytes >> 20, g_frames.size(), static_cast<unsigned long long>(g_preload_bytes >> 20),
           static_cast<unsigned long long>(g_preload_frames), static_cast<unsigned long long>(g_preload_hits),
           static_cast<unsigned long long>(g_preload_wasted), static_cast<unsigned long long>(st.files_asked),
           static_cast<unsigned long long>(st.files_done), static_cast<unsigned long long>(st.failed),
           static_cast<unsigned long long>(st.dropped), st.queued, st.ready_bytes >> 20,
           g_preload_full ? 1 : 0, g_fx_preload_done_ms / 1000.0, g_preload_area ? 1 : 0, g_preload_fx ? 1 : 0, kinds.c_str(),
           g_cache_auto ? 1 : 0, g_gpu_shared ? 1 : 0, ram.free_mb, ram.private_mb, ram.peak_mb, g_cache_why.c_str());
  Log("lua: PSTF_HiresPreload -> %s", b);
  engine::LuaPushString(L, b);
  return 1;
}

// PSTF_HiresSprites([on]) -> "on=1 files=.. draws=.. recolored=.. loads=.. failed=.. mismatch=.. textures=.. load_ms_max=.. tables_ahead=.. tables_sync=.. last=RES"
// (tables_ahead: animations whose tables a thread had read when first drawn; tables_sync: read on the game thread).
// on: 0/1 draws the engine's own sprites / ours (A/B shots).
int __cdecl LuaSprites(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on >= 0) g_on = on != 0;
  char b[400];
  snprintf(b, sizeof b, "on=%d files=%zu draws=%llu recolored=%llu loads=%llu ahead=%llu failed=%llu mismatch=%llu textures=%zu mb=%zu evicted=%llu load_ms_max=%.1f tables_ahead=%llu tables_sync=%llu last=%s",
           g_on ? 1 : 0, g_sprites.size(), static_cast<unsigned long long>(g_draws), static_cast<unsigned long long>(g_recolored), static_cast<unsigned long long>(g_loads),
           static_cast<unsigned long long>(g_ahead),
           static_cast<unsigned long long>(g_failed), static_cast<unsigned long long>(g_mismatch), g_frames.size(), g_frame_bytes >> 20,
           static_cast<unsigned long long>(g_evicted), g_load_ms_max, static_cast<unsigned long long>(g_tables_ahead),
           static_cast<unsigned long long>(g_tables_sync), g_last.c_str());
  Log("lua: PSTF_HiresSprites -> %s", b);
  engine::LuaPushString(L, b);
  return 1;
}

// PSTF_HiresOutline([fix[, measure]]) (fix 0 = the old way, the engine's outline shader into our buffer: the toggle check;
// measure 1 = count at the next highlighted HD creature) -> "rims=.. highlights=.. px=.." (draws since the start; px =
// pixels of the highlight's colour round that creature, -1 = none measured yet).
int __cdecl LuaOutline(engine::LuaState* L) {
  const int fix = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (fix >= 0) engine::SetOutlineFix(fix != 0);
  if (engine::LuaNumberArg(L, 2, 0) != 0) g_outline_measure = true, g_outline_px = -1;
  char b[120];
  snprintf(b, sizeof b, "rims=%llu highlights=%llu px=%d", static_cast<unsigned long long>(g_rims),
           static_cast<unsigned long long>(g_highlights), g_outline_px);
  Log("lua: PSTF_HiresOutline -> %s", b);
  engine::LuaPushString(L, b);
  return 1;
}

// PSTF_HiresLayers([on]) -> on, joined pictures made, draws of them, draws left to the engine (no HD picture of both).
int __cdecl LuaLayers(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on >= 0) g_join_on = on != 0;
  Log("lua: PSTF_HiresLayers -> on=%d joined=%llu draws=%llu engine=%llu", g_join_on ? 1 : 0, (unsigned long long)g_joins,
      (unsigned long long)g_join_draws, (unsigned long long)g_join_engine);
  engine::LuaPushNumber(L, g_join_on ? 1 : 0);
  engine::LuaPushNumber(L, double(g_joins));
  engine::LuaPushNumber(L, double(g_join_draws));
  engine::LuaPushNumber(L, double(g_join_engine));
  return 4;
}

// PSTF_HiresDrawn([PREFIX]) -> "WMTREZR=12,WMTSCRL=3": replacement draws per .HDS resref since the start (the
// re-draws that put an HD picture over the engine's), PREFIX filters by resref prefix, case-insensitive.
// Test probe: which sprites the module really draws — the loot piles' ground icons (WMT*, ground_bams.txt) too.
int __cdecl LuaDrawn(engine::LuaState* L) {
  const std::string pref = engine::LuaStringArg(L, 1);
  std::string b;
  size_t n = 0;
  for (const auto& [res, count] : g_res_draws) {
    if (!pref.empty() && plat::CompareNoCase(res.c_str(), pref.c_str(), pref.size()) != 0) continue;
    if (n) b += ",";
    b += res;
    b += "=";
    b += std::to_string(count);
    if (++n >= 64) break;
  }
  if (b.empty()) b = "none";
  Log("lua: PSTF_HiresDrawn(%s) -> %s", pref.c_str(), b.c_str());
  engine::LuaPushString(L, b.c_str());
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

// PSTF_FlushGuard([on]) -> flushes of ours with nothing queued, those that spoiled the engine's draw state (0 = off, the white
// squares of the Linux game come back: the toggle check). Both stay 0 on Windows, whose flush looks for itself.
int __cdecl LuaFlushGuard(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on >= 0) engine::SetFlushGuard(on != 0);
  uint64_t empty = 0, spoiled = 0;
  engine::FlushStats(&empty, &spoiled);
  engine::LuaPushNumber(L, double(empty));
  engine::LuaPushNumber(L, double(spoiled));
  return 2;
}

// PSTF_HiresEffects([on[, n[, flat[, texfix]]]]) (n = log what the engine drew for the next n effect draws, with the scratch
// surfaces round them; flat = area animation shader debug: 1 normal, 2 without the per-pixel wall test, 3 without the one tint
// (v_gain 1), 4 the engine's own picture; texfix 0 = the old re-draw that left the other scratch surface's texture current, the
// toggle check of hires_hover.lua) -> "on=1 files=.. draws=.. again=.. loads=.. failed=.. mismatch=.. textures=.. load_ms_max=..
// last=RES texfix=.. logged=.. empty=.." (texfix = re-draws put right; logged/empty = logged draws, those whose engine picture was empty)
// (again = effect mask and emissive copies; loads and later are shared with the sprites).
int __cdecl LuaEffects(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on >= 0) g_fx_on = on != 0 && !g_effects.empty();
  g_fx_dump = static_cast<int>(engine::LuaNumberArg(L, 2, g_fx_dump));
  g_flat_mode = static_cast<int>(engine::LuaNumberArg(L, 3, g_flat_mode));
  if (g_fx_dump > 0) engine::SetReplaceTrace(g_fx_dump);  // the scratch surface round the same draws
  const int texfix = static_cast<int>(engine::LuaNumberArg(L, 4, -1));
  if (texfix >= 0) engine::SetTexFieldFix(texfix != 0);
  char b[400];
  snprintf(b, sizeof b, "on=%d files=%zu draws=%llu again=%llu loads=%llu failed=%llu mismatch=%llu textures=%zu load_ms_max=%.1f last=%s texfix=%llu logged=%llu empty=%llu",
           g_fx_on ? 1 : 0, g_effects.size(), static_cast<unsigned long long>(g_fx_draws), static_cast<unsigned long long>(g_fx_again),
           static_cast<unsigned long long>(g_loads), static_cast<unsigned long long>(g_failed), static_cast<unsigned long long>(g_mismatch),
           g_frames.size(), g_load_ms_max, g_fx_last.c_str(), static_cast<unsigned long long>(engine::TexFieldFixes()),
           static_cast<unsigned long long>(g_fx_logged), static_cast<unsigned long long>(g_fx_logged_empty));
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
void FindFiles(const std::wstring& dir, const wchar_t* ext, Map* out) {
  for (const std::wstring& n : plat::FileNames(dir, L"", ext)) {
    const size_t dot = n.find(L'.');
    if (dot == std::wstring::npos || dot == 0 || dot > 8) continue;
    std::string res;
    for (size_t i = 0; i < dot; ++i) res += char(towupper(n[i]));
    (*out)[res].path = dir + n;
  }
}

const std::wstring HdDir() { return plat::GameDir().wstring() + L"\\pst_forever\\assets\\hires\\"; }

// The draw hooks, once.
bool DrawHooks() {
  static bool in = false, tried = false;
  if (tried) return in;
  tried = true;
  in = engine::GlWorldAvailable() && engine::InstallGlowGather() && engine::InstallWorldPreDraw(&PreDraw);
  if (!in) Log("hires: the creature draw hooks do not match; HD sprites and effects off");
  return in;
}

// Creatures. The list of files is read the first time this is on, at the start or from the options panel. False = it cannot be on.
bool Creatures(bool on, const IniMap& ini) {
  g_on = false;
  if (!on) return true;
  if (g_sprites.empty()) FindFiles(HdDir() + L"sprites\\", L".HDS", &g_sprites);
  if (g_sprites.empty()) {
    Log("hires: no HD sprites in pst_forever\\assets\\hires\\sprites (no .HDS)");
    return true;  // nothing a restart would change
  }
  if (!DrawHooks()) return false;
  engine::SetSpriteReplace(&Want, &Begin, &End);
  engine::SetSpriteLayers(&WantLayers);
  g_on = true;
  g_preload_area = IniBool(ini, "hires.preload_area", true);
  if (g_preload_area && g_anim_codes.empty()) {
    GameRes res(plat::GameDir().wstring());
    const std::vector<uint8_t> ini_bytes = res.Read("RESDATA", kResIni);
    g_anim_codes = ParseAnimCodes(std::string(ini_bytes.begin(), ini_bytes.end()));
    Log("hires: preload_area: %zu animations in RESDATA.INI", g_anim_codes.size());
  }
  g_preload_area = g_preload_area && !g_anim_codes.empty();
  return true;
}

// Spell effects and area animations. As above.
bool Effects(bool spells, bool anims, const IniMap& ini) {
  static bool have_spells = false, have_anims = false;
  g_spells_on = spells, g_anims_on = anims;
  g_hd_effects = spells;
  g_fx_on = false;
  if (!spells && !anims) return true;
  const auto read = [](const wchar_t* sub, bool anim) {
    SpriteMap found;
    FindFiles(HdDir() + sub, L".HDS", &found);
    for (auto& [res, f] : found) f.anim = anim;
    Log("hires: HD %s: %zu files", anim ? "area animations" : "effects", found.size());
    g_effects.merge(found);
    std::map<std::string, Motion> motion;  // merged: a map that is loaded already keeps its pictures
    FindFiles(HdDir() + sub, L".HDM", &motion);
    g_motion.merge(motion);
    g_preload_ask = true;
  };
  if (spells && !have_spells) have_spells = true, read(L"effects\\", false);
  if (anims && !have_anims) have_anims = true, read(L"anims\\", true);
  if (g_effects.empty()) return true;
  if (!DrawHooks()) return false;
  if (!g_on) engine::SetSpriteReplace(&Want, &Begin, &End);  // Begin and End serve both; Want asks g_on
  engine::SetEffectReplace(&WantFx);
  g_fx_on = true;
  g_preload_fx = IniBool(ini, "hires.preload_effects", true);
  return true;
}

void MotionOn(bool on) {
  g_motion_on = on && !g_motion.empty();
  if (g_fx_on) Log("hires: in-between pictures of effects %s: %zu motion files", g_motion_on ? "on" : "off", g_motion.size());
}

void StartPreload() {
  g_preloading = g_preload_area || g_preload_fx;
  if (g_preloading) Pre().Start(2);
}

void LiveHires(std::string_view id, int v) {
  const IniMap ini = ConfigOnDisk();
  const bool on = v != 0;
  bool ok = true;
  if (id == "hires.sprites") ok = Creatures(on, ini);
  else if (id == "hires.effects") ok = Effects(on, IniBool(ini, "hires.animations", false), ini);
  else if (id == "hires.animations") ok = Effects(IniBool(ini, "hires.effects", false), on, ini);
  MotionOn(id == "smooth.effects" ? on : IniBool(ini, "smooth.effects", false));
  if (g_motion_on) g_preload_ask = true;  // their maps
  StartPreload();
  Log("hires: %.*s = %d from the options panel: creatures %s, effects %s, area animations %s", static_cast<int>(id.size()), id.data(), v,
      g_on ? "on" : "off", g_fx_on && g_spells_on ? "on" : "off", g_fx_on && g_anims_on ? "on" : "off");
  if (!ok) LiveFailed();
}

}  // namespace

void InstallHiresSprites(const IniMap& ini, bool live) {
  dev::AddLuaFunction("PSTF_HiresSprites", &LuaSprites);
  dev::AddLuaFunction("PSTF_HiresDrawn", &LuaDrawn);
  dev::AddLuaFunction("PSTF_HiresLayers", &LuaLayers);
  dev::AddLuaFunction("PSTF_HiresOutline", &LuaOutline);
  dev::AddLuaFunction("PSTF_HiresEffects", &LuaEffects);
  dev::AddLuaFunction("PSTF_EffectMotion", &LuaMotion);
  dev::AddLuaFunction("PSTF_FlushGuard", &LuaFlushGuard);
  dev::AddLuaFunction("PSTF_ScratchQuad", &LuaScratchQuad);  // works with HD off: base tells whether re-draws are possible
  dev::AddLuaFunction("PSTF_HiresPreload", &LuaPreload);
  g_cache_ini_mb = IniInt(ini, "hires.cache_mb", 0);  // 0 = auto
  const bool sprites = IniBool(ini, "hires.sprites", false), fx = IniBool(ini, "hires.effects", false),
             anims = IniBool(ini, "hires.animations", false);
  if (!sprites) Log("hires: HD sprites disabled in ini");
  if (!fx) Log("hires: HD effects disabled in ini");
  if (!anims) Log("hires: HD area animations disabled in ini");
  Creatures(sprites, ini);
  Effects(fx, anims, ini);
  MotionOn(IniBool(ini, "smooth.effects", false));
  StartPreload();
  if (live)
    for (const char* id : {"hires.sprites", "hires.effects", "hires.animations", "smooth.effects"}) RegisterLive(id, &LiveHires);
  if (!g_on && !g_fx_on) return;
  Log("hires: preload: creatures on the map %s, every effect %s", g_preload_area ? "on" : "off", g_preload_fx ? "on" : "off");
  Log("hires: HD sprites %s: %zu files, HD effects and area animations %s: %zu files", g_on ? "on" : "off", g_sprites.size(),
      g_fx_on ? "on" : "off", g_effects.size());
}

}  // namespace pstf::hires
