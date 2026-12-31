// SPDX-License-Identifier: GPL-2.0-or-later
// Shader of the particles in the air (particles.cpp): quads in area px, a pixel's area point is phys * u_map.xy + u_map.zw.
#pragma once

namespace pstf::atmosphere {

inline constexpr const char* kSpeckVs = R"(#version 130
uniform vec4 u_map;
uniform vec2 u_vpSize;
out vec4 v_uv;  // xy -1..1, z = the floor under it (area y), w = how much it shines by itself
out vec2 v_m;
out vec4 v_color;
void main() {
  v_uv = gl_MultiTexCoord0;
  v_m = gl_Vertex.xy;
  v_color = gl_Color;
  gl_Position = vec4((gl_Vertex.xy - u_map.zw) / u_map.xy / u_vpSize * 2.0 - 1.0, 0.0, 1.0);
}
)";
// Premultiplied: what shines is added, what only takes the light covers a little.
inline constexpr const char* kSpeckFs = R"(#version 130
uniform sampler2D u_height;
uniform sampler2D u_info;
uniform sampler2D u_airLight;
uniform vec2 u_vpOrigin;
uniform vec2 u_vpSize;
uniform float u_texel;
uniform vec2 u_have;  // 1 = there: height, info
uniform float u_shown;
in vec4 v_uv;
in vec2 v_m;
in vec4 v_color;
void main() {
  vec2 p = floor(gl_FragCoord.xy - u_vpOrigin) + 0.5;
  float up = 0.0;
  bool body = false;
  if (u_have.y > 0.5) {
    vec4 si = texelFetch(u_info, ivec2(p), 0);
    if (si.g >= 0.0) { up = si.r; body = true; }
  }
  if (!body && u_have.x > 0.5) up = texelFetch(u_height, clamp(ivec2(floor(v_m / u_texel)), ivec2(0), textureSize(u_height, 0) - ivec2(1)), 0).r;
  if (v_m.y + up > v_uv.z + 6.0) discard;  // what is painted here stands nearer
  vec4 al = texture(u_airLight, p / u_vpSize);
  float r = dot(v_uv.xy, v_uv.xy);
  if (r >= 1.0) discard;
  float edge = 1.0 - r;
  // the quad is 3 times the speck: a small core, and round what shines a faint halo
  float core = exp(-r * 13.0), halo = exp(-r * 3.2) * edge * 0.24;
  float seen = smoothstep(0.06, 0.55, al.a) * u_shown * v_color.a;
  vec3 lit = min(al.rgb * 2.1 + 0.05, vec3(1.25)) * v_color.rgb;
  float a = core * edge * seen;
  gl_FragColor = vec4(mix(lit * a, v_color.rgb * (core + halo) * edge * seen, v_uv.w), a * (1.0 - v_uv.w));
}
)";

}  // namespace pstf::atmosphere
