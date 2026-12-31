// SPDX-License-Identifier: GPL-2.0-or-later
// The deaths module's shaders. Body: the creature as the engine (or the HD module) drew it into our buffer, turned to stone, ice, char or
// rot. Noise and cracks are anchored to its feet in area px, so they hold still when the view moves or zooms. Out: premultiplied.
// Piece: a picture of the atlas.
#pragma once

#include "engine/walls.h"

namespace pstf::deaths {

inline constexpr const char* kBodyVs = R"(#version 130
uniform vec2 u_target;
out vec2 v_px;
out vec2 v_area;
void main() {
  gl_Position = vec4(gl_Vertex.xy / u_target * 2.0 - 1.0, 0.0, 1.0);
  v_px = gl_Vertex.xy;
  v_area = gl_MultiTexCoord0.xy;
}
)";

inline constexpr const char* kBodyFs = R"(#version 130
in vec2 v_px;
in vec2 v_area;          // px from the feet, y down
uniform sampler2D u_tex; // what was drawn, window px
uniform vec2 u_texel;    // 1 / its size
uniform int u_straight;
uniform vec3 u_tint;     // what the engine multiplied the body by: the light here
uniform vec4 u_look;     // stone, ice, burnt, ember
uniform vec4 u_more;     // acid, rot, crack, seconds
uniform vec2 u_scale;    // window px per area px (y with its sign)
uniform float u_height;  // of the body, area px
uniform float u_seed;
float Hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float Noise(vec2 p) {
  vec2 i = floor(p), f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(Hash(i), Hash(i + vec2(1, 0)), f.x), mix(Hash(i + vec2(0, 1)), Hash(i + vec2(1, 1)), f.x), f.y);
}
float Fbm(vec2 p) { return 0.5 * Noise(p) + 0.3 * Noise(p * 2.1 + 9.0) + 0.2 * Noise(p * 4.3 + 21.0); }
// distance to the nearest border between two cells: a net of cracks
float Cracks(vec2 p) {
  vec2 c = floor(p), f = fract(p);
  float a = 8.0, b = 8.0;
  for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x) {
      vec2 o = vec2(x, y), h = vec2(Hash(c + o), Hash(c + o + 57.0));
      float d = length(o + h - f);
      if (d < a) { b = a; a = d; } else if (d < b) b = d;
    }
  return b - a;
}
vec4 At(vec2 px) {  // straight colour, alpha
  vec4 t = texture(u_tex, px * u_texel);
  if (u_straight == 0 && t.a > 0.001) t.rgb /= t.a;
  return t;
}
void main() {
  vec2 p = v_area + vec2(u_seed * 37.0, 0.0);
  vec2 px = v_px;
  float keep = 1.0;
  float rot = u_more.y;
  float decay = Fbm(p * 0.13 + 7.0) * 0.75 + 0.25 * Noise(p * 0.9);  // where it goes first
  float eaten = 0.0;
  if (rot > 0.0) {  // it falls in a little and is eaten away in patches, thin ends first
    px = v_px + vec2(0.0, 0.10 * rot * v_area.y * u_scale.y);
    float thin = 1.0 - min(min(At(px + vec2(4.0 * u_scale.x, 0)).a, At(px - vec2(4.0 * u_scale.x, 0)).a),
                           min(At(px + vec2(0, 4.0 * u_scale.y)).a, At(px - vec2(0, 4.0 * u_scale.y)).a));
    float level = 1.25 * rot - 0.12 - 0.16 * (1.0 - thin);
    keep = smoothstep(level - 0.05, level + 0.05, decay);
    eaten = 1.0 - smoothstep(level, level + 0.22, decay);
  }
  vec4 s = At(px);
  float a = s.a * keep;
  if (a < 0.004) discard;
  vec3 light = max(u_tint, vec3(0.02));
  vec3 c = clamp(s.rgb / light, 0.0, 1.0);
  vec3 glow = vec3(0.0);
  float lum = dot(c, vec3(0.30, 0.59, 0.11));
  float grain = Fbm(p * 0.55), fine = Noise(p * 1.7);
  float edge = 1.0 - min(min(At(px + vec2(1.6 * u_scale.x, 0)).a, At(px - vec2(1.6 * u_scale.x, 0)).a),
                         min(At(px + vec2(0, 1.6 * u_scale.y)).a, At(px - vec2(0, 1.6 * u_scale.y)).a));
  float up = clamp(-v_area.y / max(u_height, 1.0), 0.0, 1.0);
  if (u_look.x > 0.0) {  // stone, from the feet up
    float k = smoothstep(0.0, 0.25, u_look.x * 1.55 - up - 0.3 * grain);
    float g = clamp(0.10 + 1.02 * pow(lum, 0.80), 0.0, 1.0);
    vec3 rock = vec3(0.84, 0.85, 0.86) * g * (0.52 + 0.62 * grain + 0.34 * fine);
    rock = mix(rock, vec3(0.42, 0.44, 0.36) * g, 0.35 * smoothstep(0.55, 0.75, Fbm(p * 0.12 + 40.0)));  // a little lichen
    float n = Cracks(p * 0.085);
    rock *= 1.0 - 0.88 * min(1.0, 1.8 * u_more.z) * (1.0 - smoothstep(0.02, 0.05 + 0.10 * u_more.z, n));
    c = mix(c, rock, k);
  }
  if (u_look.y > 0.0) {  // ice over it: the body shows through, rime on its edges
    float facet = Cracks(p * 0.07 + 11.0);
    vec3 cold = mix(vec3(lum), c, 0.25) * vec3(0.62, 0.84, 1.08) + vec3(0.10, 0.17, 0.25);
    cold += vec3(0.16, 0.20, 0.22) * smoothstep(0.35, 0.8, facet) * (0.4 + 0.6 * lum);
    float rime = clamp(edge * 0.75 + 0.6 * smoothstep(0.52, 0.72, grain) + 0.35 * up * fine, 0.0, 1.0);
    cold = mix(cold, vec3(0.86, 0.94, 1.0), 0.62 * rime);
    float n = Cracks(p * 0.1 + 5.0);
    cold = mix(cold, vec3(0.97, 1.0, 1.0), u_more.z * (1.0 - smoothstep(0.0, 0.03 + 0.06 * u_more.z, n)));
    c = mix(c, cold, u_look.y);
  }
  if (u_look.z > 0.0) {  // char
    float k = smoothstep(0.0, 0.3, u_look.z * 1.3 - 0.3 * grain);
    vec3 coal = vec3(0.105, 0.095, 0.09) * (0.35 + 1.5 * lum) * (0.6 + 0.8 * grain);
    coal += vec3(0.075, 0.072, 0.07) * smoothstep(0.62, 0.8, fine) * lum;  // ash
    c = mix(c, coal, k);
    float vein = 1.0 - smoothstep(0.0, 0.09, Cracks(p * 0.16 + 3.0));
    float beat = 0.6 + 0.4 * sin(u_more.w * 2.3 + 9.0 * Noise(p * 0.08));
    glow = vec3(0.95, 0.26, 0.04) * vein * smoothstep(0.52, 0.74, Fbm(p * 0.1 + 60.0)) * beat * u_look.w * k;
  }
  if (u_more.x > 0.0) {  // acid: it turns green, then rots to brown and black
    float k = u_more.x * (0.7 + 0.3 * smoothstep(0.3, 0.6, grain));
    vec3 slime = vec3(0.27, 0.40, 0.11) * (0.16 + 1.25 * lum) + vec3(0.02, 0.045, 0.0);
    slime = mix(slime, vec3(0.12, 0.17, 0.04), 0.55 * smoothstep(0.5, 0.7, Fbm(p * 0.2)));
    vec3 rotten = vec3(0.23, 0.21, 0.10) * (0.12 + 1.1 * lum) * (0.6 + 0.7 * grain);
    slime = mix(slime, rotten, smoothstep(0.05, 0.6, rot) * (0.55 + 0.45 * smoothstep(0.35, 0.65, fine)));
    slime *= 1.0 - 0.8 * eaten;
    c = mix(c, slime, k);
  }
  gl_FragColor = vec4((clamp(c, 0.0, 1.0) * light + glow) * a, a);
}
)";

inline constexpr const char* kPieceVs = R"(#version 130
uniform vec2 u_target;
out vec2 v_uv;
out vec4 v_col;
void main() {
  gl_Position = vec4(gl_Vertex.xy / u_target * 2.0 - 1.0, 0.0, 1.0);
  v_uv = gl_MultiTexCoord0.xy;
  v_col = gl_Color;
}
)";
inline constexpr const char* kPieceFs = "#version 130\n" PSTF_WALL_GLSL R"(
in vec2 v_uv;
in vec4 v_col;
uniform sampler2D u_tex;
uniform sampler2D u_occ;  // as in statusfx_shaders.h: a creature in front of its owner hides a flying piece
uniform float u_owner;
uniform int u_occ_on;
void main() {
  if (WallHides()) discard;
  if (u_occ_on == 1 && u_owner >= 0.0 && texelFetch(u_occ, ivec2(gl_FragCoord.xy), 0).r * 255.0 - 1.0 > u_owner + 0.5) discard;
  vec4 t = texture(u_tex, v_uv);
  t.rgb *= t.a;
  t *= vec4(v_col.rgb * v_col.a, v_col.a);
  if (t.a < 0.004) discard;
  gl_FragColor = t;
}
)";

}  // namespace pstf::deaths
