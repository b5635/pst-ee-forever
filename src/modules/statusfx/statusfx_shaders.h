// SPDX-License-Identifier: GPL-2.0-or-later
// GLSL of the statusfx module: flipbooks (premultiplied atlas), the distortions (heat haze, shock wave, frost)
// and the electric arc. All procedural, written for this mod.
#pragma once
#include "engine/walls.h"  // PSTF_WALL_GLSL: the walls in front of the owner

namespace pstf::statusfx {

// Sprites of the small atlas.
inline const char* kSpriteVs = R"(#version 130
uniform vec2 u_target;
out vec2 v_uv;
out vec4 v_col;
void main() {
  gl_Position = vec4(gl_Vertex.xy / u_target * 2.0 - 1.0, 0.0, 1.0);
  v_uv = gl_MultiTexCoord0.xy;
  v_col = gl_Color;
}
)";
// The occlusion gate (issue #2, same as kFsStrip): u_occ holds, per pixel, the draw slot of the
// frontmost creature (0 = none, else slot + 1); a pixel hides where a creature drawn after the owner
// (u_owner, -1 = unknown) is in front of it, so venom stays behind a creature in front of its owner.
inline const char* kSpriteFs = "#version 130\n" PSTF_WALL_GLSL R"(
uniform sampler2D u_tex;
uniform sampler2D u_occ;
uniform float u_owner;
uniform int u_occ_on;
in vec2 v_uv;
in vec4 v_col;
void main() {
  vec4 t = texture(u_tex, v_uv);
  if (WallHides()) discard;
  if (u_occ_on == 1 && u_owner >= 0.0) {
    float front = texelFetch(u_occ, ivec2(gl_FragCoord.xy), 0).r * 255.0 - 1.0;
    if (front > u_owner + 0.5) discard;
  }
  gl_FragColor = vec4(t.rgb * v_col.rgb, t.a * v_col.a);
}
)";

// Flipbooks. v_col = tint * alpha, alpha. mono: the art's brightness in the tint, white-hot on top.
// The occlusion gate (issue #2, same as the module's kFs): u_occ holds, per pixel, the draw slot of the
// frontmost creature (0 = none, else slot + 1); a pixel hides where a creature drawn after the owner
// (u_owner, -1 = unknown) is in front of it.
inline const char* kFsStrip = "#version 130\n" PSTF_WALL_GLSL R"(
uniform sampler2D u_tex;
uniform int u_mono;
uniform sampler2D u_occ;
uniform float u_owner;
uniform int u_occ_on;
in vec2 v_uv;
in vec4 v_col;
void main() {
  vec4 t = texture(u_tex, v_uv);
  if (WallHides()) discard;
  if (u_occ_on == 1 && u_owner >= 0.0) {
    float front = texelFetch(u_occ, ivec2(gl_FragCoord.xy), 0).r * 255.0 - 1.0;
    if (front > u_owner + 0.5) discard;
  }
  if (u_mono == 1) {
    float l = max(t.r, max(t.g, t.b));
    t.rgb = min(v_col.rgb * l * 1.25 + vec3(v_col.a) * smoothstep(0.6, 1.0, t.g) * 0.75, vec3(v_col.a));
    gl_FragColor = vec4(t.rgb, t.a * v_col.a);
  } else {
    gl_FragColor = vec4(t.rgb * v_col.rgb, t.a * v_col.a);
  }
}
)";

// Warps: u_kind = WarpKind (1 heat haze, 2 shock wave, 3 frost, 4 arc). v_uv -1..1 (y down the screen; arc: y
// along it), v_par = seed, age. v_col = strength, life 0..1.
inline const char* kWarpVs = R"(#version 130
uniform vec2 u_target;
out vec2 v_uv;
out vec2 v_par;
out vec4 v_col;
void main() {
  gl_Position = vec4(gl_Vertex.xy / u_target * 2.0 - 1.0, 0.0, 1.0);
  v_uv = gl_MultiTexCoord0.xy;
  v_par = gl_MultiTexCoord0.zw;
  v_col = gl_Color;
}
)";
inline const char* kWarpFs = "#version 130\n" PSTF_WALL_GLSL R"(
uniform sampler2D u_occ;    // as kFsStrip: creatures in front of the owner hide it
uniform float u_owner;
uniform int u_occ_on;
uniform sampler2D u_scene;  // the frame so far (viewport px)
uniform vec2 u_target;
uniform vec2 u_origin;      // viewport origin
uniform float u_px;         // framebuffer px per area px
uniform int u_kind;
in vec2 v_uv;
in vec2 v_par;
in vec4 v_col;
vec2 hash2(vec2 p) {
  p = vec2(dot(p, vec2(127.1, 311.7)), dot(p, vec2(269.5, 183.3)));
  return fract(sin(p) * 43758.5453);
}
float noise(vec2 p) {
  vec2 i = floor(p), f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash2(i).x, hash2(i + vec2(1.0, 0.0)).x, f.x),
             mix(hash2(i + vec2(0.0, 1.0)).x, hash2(i + vec2(1.0, 1.0)).x, f.x), f.y);
}
float fbm(vec2 p) { return noise(p) * 0.55 + noise(p * 2.1 + 3.7) * 0.3 + noise(p * 4.3 + 9.1) * 0.15; }
// offsets are x right, y down in area px; the scene's y is up
vec3 sceneAt(vec2 off) {
  vec2 p = gl_FragCoord.xy - u_origin + vec2(off.x, -off.y) * u_px;
  return texture(u_scene, clamp(p, vec2(0.5), u_target - 0.5) / u_target).rgb;
}
float arcLine(float x, float y, float seed, float t, float sway) {
  float env = sin(3.14159 * clamp(y, 0.0, 1.0));
  float o = (fbm(vec2(y * 5.0 + seed, t * 1.7)) - 0.5) * 1.7 + (noise(vec2(y * 26.0 - seed, t * 3.1)) - 0.5) * 0.35;
  float d = abs(x - o * env * sway);
  return 0.018 / (d * d * 6.0 + 0.012 * d + 0.012);
}
void main() {
  if (WallHides()) discard;
  if (u_occ_on == 1 && u_owner >= 0.0 && texelFetch(u_occ, ivec2(gl_FragCoord.xy), 0).r * 255.0 - 1.0 > u_owner + 0.5) discard;
  vec2 p = v_uv;
  float a = v_col.r, f = v_col.g, seed = v_par.x, age = v_par.y;
  if (u_kind == 4) {
    float y = p.y * 0.5 + 0.5, t = floor(age * 34.0) + seed;
    float l = arcLine(p.x, y, seed, t, 0.9) + 0.4 * arcLine(p.x, y, seed + 17.0, t + 5.0, 1.0) * step(0.25, y);
    l *= smoothstep(1.0, 0.6, abs(p.x)) * smoothstep(0.0, 0.06, y) * smoothstep(1.0, 0.94, y);
    vec3 c = vec3(0.30, 0.48, 1.0) * l * 0.75 + vec3(0.9, 0.95, 1.0) * smoothstep(0.75, 1.5, l);
    gl_FragColor = vec4(c * a, 0.0);
    return;
  }
  float r = length(p);
  if (r >= 1.0) discard;
  if (u_kind == 1) {  // hot air: noise rising through the patch
    float m = smoothstep(1.0, 0.15, r) * a;
    vec2 q = p * vec2(5.5, 4.0) + vec2(seed, age * 4.5);
    vec2 n = vec2(fbm(q), fbm(q + 31.4)) - 0.5;
    gl_FragColor = vec4(sceneAt(n * vec2(9.0, 6.0) * m), smoothstep(0.0, 0.08, m));
  } else if (u_kind == 2) {  // a ring of squeezed air running outward, quick at first
    float at = 0.12 + 0.8 * (1.0 - (1.0 - f) * (1.0 - f));
    float w = 0.10 + 0.06 * f;
    float b = (r - at) / w;
    float band = exp(-b * b) * (1.0 - f) * a * smoothstep(1.0, 0.9, r);
    vec3 c = sceneAt(-p / max(r, 1e-3) * band * 8.0 * (0.75 + 0.5 * noise(p * 4.0 + seed)));
    gl_FragColor = vec4(c * (1.0 + 0.22 * band * clamp(b, -1.0, 1.0)), smoothstep(0.0, 0.05, band));
  } else {  // frost: crystal facets, each bending the scene its own way, cracks between them
    vec2 g = (p + 0.08 * vec2(noise(p * 6.0 + seed), noise(p * 6.0 - seed))) * 5.5 + seed;
    vec2 ig = floor(g), best = vec2(0.0);
    float d1 = 9.0, d2 = 9.0;
    for (int j = -1; j <= 1; ++j)
      for (int i = -1; i <= 1; ++i) {
        vec2 c = ig + vec2(float(i), float(j));
        vec2 v = c + 0.15 + 0.7 * hash2(c) - g;
        float d = dot(v, v);
        if (d < d1) { d2 = d1; d1 = d; best = c; } else if (d < d2) { d2 = d; }
      }
    float m = smoothstep(1.0, 0.35, r + 0.35 * (fbm(p * 4.0 + seed) - 0.5)) * a;
    float crack = 1.0 - smoothstep(0.0, 0.10, sqrt(d2) - sqrt(d1));
    vec2 facet = hash2(best + 7.0) - 0.5;
    vec3 c = sceneAt(facet * 13.0 * m);
    float l = dot(c, vec3(0.299, 0.587, 0.114));
    c = mix(c, vec3(0.62, 0.82, 1.05) * (l * 1.1 + 0.05), 0.55 * m);
    c += vec3(0.35, 0.5, 0.62) * (crack * 0.5 + max(facet.x + facet.y, 0.0) * 0.28) * m * (0.25 + l);
    gl_FragColor = vec4(c, smoothstep(0.0, 0.15, m));
  }
}
)";

// Paralysis: the marked creatures' outline (alpha of u_tex, window px) as a yellow glow: strongest along the edge, a tint over
// the body, a soft halo outside. v_col.r = brightness. Screen blend (1, 1 - SRC_COLOR), so a bright spot does not burn out.
// One creature's pixels (u_tex, its coverage in alpha) into the pulse mask, in draw order: green = a paralyzed creature is
// frontmost here, red = another one drawn after it is. Each creature takes the pixels it covers from those behind it.
inline const char* kPulseMaskFs = R"(#version 130
uniform sampler2D u_tex;
in vec4 v_col;
void main() {
  gl_FragColor = vec4(v_col.rgb, texelFetch(u_tex, ivec2(gl_FragCoord.xy), 0).a);
}
)";

inline const char* kPulseFs = "#version 130\n" PSTF_WALL_GLSL R"(
uniform sampler2D u_tex;
uniform vec2 u_size;   // the buffer's size
uniform float u_px;    // framebuffer px per area px
in vec2 v_uv;
in vec4 v_col;
float maskAt(vec2 p) { return texture(u_tex, p / u_size).g; }
void main() {
  vec2 p = gl_FragCoord.xy;
  float m = maskAt(p), nearby = 0.0, wide = 0.0;
  if (m < 0.5 && WallHides()) discard;  // the creature's own pixels are cut at the wall already, the halo is not
  for (int i = 0; i < 12; ++i) {
    float a = 6.2831853 * float(i) / 12.0;
    vec2 d = vec2(cos(a), sin(a)) * u_px;
    nearby += maskAt(p + d * 2.0) + maskAt(p + d * 4.0);
    wide += maskAt(p + d * 7.0) + maskAt(p + d * 11.0);
  }
  nearby /= 24.0;
  wide /= 24.0;
  float inside = m * (0.20 + 0.75 * (1.0 - nearby));
  float halo = (1.0 - m) * (0.75 * nearby + 0.55 * wide);
  vec3 c = vec3(1.0, 0.78, 0.18) * (inside + halo) + vec3(0.25, 0.22, 0.12) * inside;
  c *= 1.0 - texture(u_tex, p / u_size).r;  // a creature in front: no glow on it
  gl_FragColor = vec4(min(c * v_col.r, vec3(1.0)), 0.0);
}
)";

}  // namespace pstf::statusfx
