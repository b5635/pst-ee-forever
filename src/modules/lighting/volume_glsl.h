// SPDX-License-Identifier: GPL-2.0-or-later
// Volumetric ground fog: the shaders of volume_fog.cpp. The rules are volume_logic.h's. Vertices come in the target's own px.
#pragma once

namespace pstf::lighting {

const char* const kVolVs = R"(#version 130
uniform vec2 u_target;
void main() { gl_Position = vec4(gl_Vertex.xy / u_target * 2.0 - 1.0, 0.0, 1.0); }
)";

// 1. The layers of the fog over every pixel: optical depth of ten layers from the floor up, how bright the smoke is, FogFall there.
const char* const kVolDensityFs = R"(#version 130
uniform float u_scale;     // framebuffer px per px here
uniform vec4 u_map;        // area = phys * xy + zw
uniform vec2 u_vpOrigin;
uniform vec2 u_vpSize;
uniform sampler2D u_height;
uniform int u_hasHeight;
uniform float u_texel;
uniform sampler2D u_wallH;
uniform int u_wallHOn;
uniform sampler2D u_info;
uniform sampler2D u_cov;
uniform int u_sprites;
uniform int u_covValid;
uniform vec2 u_air;
uniform float u_airTime;
uniform float u_airWind;
uniform float u_edge[11];  // SliceEdge
uniform float u_fall[11];  // FogFall there
)"
#include "modules/atmosphere/air_glsl.inc"
#include "modules/lighting/volume_low.inc"
R"(
float airNoise3(vec3 p) {
  float i = floor(p.z), f = p.z - i;
  f = f * f * (3.0 - 2.0 * f);
  return mix(airNoise(p.xy + i * vec2(17.3, 31.7)), airNoise(p.xy + (i + 1.0) * vec2(17.3, 31.7)), f);
}
void main() {
  vec2 p = min(gl_FragCoord.xy * u_scale, u_vpSize - 0.5);
  vec2 m = p * u_map.xy + u_map.zw;
  float part[11];
  float low = 0.0;
  float body = bodyLow(p);
  if (body >= 0.0) {
    float f = fogFall(bodyHeight(p));
    for (int i = 0; i < 11; ++i) part[i] = min(u_fall[i], f) * body / max(f, 0.001);
    low = body;
  } else {
    for (int i = 0; i < 11; ++i) part[i] = 0.0;
    for (int k = 0; k < 12; ++k) {
      float f = floorFall(p, m, k, 12);
      for (int i = 0; i < 11; ++i) part[i] += min(u_fall[i], f) / 12.0;
      low += f / 12.0;
    }
  }
  // The smoke over the floor point the pixel shows, and over the one its line of sight passes 80 px up: the banks have depth.
  vec2 a = airBank(vec2(m.x, m.y * 1.6)), b = airBank(vec2(m.x, (m.y + 80.0) * 1.6));
  float dens[10];
  for (int i = 0; i < 10; ++i) {
    float z = 0.5 * (u_edge[i] + u_edge[i + 1]), up = min(z / 80.0, 1.0);
    // Wisps: each height drifts at its own pace, the upper ones faster.
    vec3 w = vec3((m.x - u_airTime * (3.0 + 7.0 * up + u_airWind)) / 74.0, (m.y + z) * 1.6 / 74.0, z / 26.0 + u_airTime * 0.06);
    float wisp = airNoise3(w) * 0.65 + airNoise3(w * 2.3 + 5.1) * 0.35;
    float own = part[i] - part[i + 1];  // SliceShare
    float open = own / max(u_fall[i] - u_fall[i + 1], 0.0001);
    float t = -log(1.0 - airShare(mix(a.x, b.x, up))) * own * mix(1.0, 0.45 + 1.1 * smoothstep(0.25, 0.75, wisp), 0.35 + 0.65 * up);
    // A trace of haze at every height, so a lamp over the fog has air to shine in.
    dens[i] = t + 0.030 * u_air.y * open * (u_edge[i + 1] - u_edge[i]) / u_edge[10];
  }
  gl_FragData[0] = vec4(dens[0], dens[1], dens[2], dens[3]);
  gl_FragData[1] = vec4(dens[4], dens[5], dens[6], dens[7]);
  gl_FragData[2] = vec4(dens[8], dens[9], a.y, low);
}
)";

// 2. The fog in the area's own light: premultiplied colour, a = how much of the pixel it covers.
const char* const kVolAmbientFs = R"(#version 130
uniform sampler2D u_d0;
uniform sampler2D u_d1;
uniform sampler2D u_d2;
uniform vec3 u_ambient;
uniform vec3 u_airTint;
void main() {
  ivec2 t = ivec2(gl_FragCoord.xy);
  vec4 d2 = texelFetch(u_d2, t, 0);
  float a = 1.0 - exp(-dot(texelFetch(u_d0, t, 0) + texelFetch(u_d1, t, 0), vec4(1.0)) - d2.x - d2.y);
  float l = dot(u_ambient, vec3(0.299, 0.587, 0.114));
  vec3 c = u_airTint * (min(u_ambient, vec3(1.6)) + 0.16 * (1.0 - smoothstep(0.3, 0.8, l))) * 0.50 * d2.z;
  gl_FragColor = vec4(c * a, a);
}
)";

// 3. One light, added: every layer gets what reaches it past walls (height map), creatures (posts) and the fog in front.
const char* const kVolLightFs = R"(#version 130
uniform sampler2D u_d0;
uniform sampler2D u_d1;
uniform sampler2D u_d2;
uniform float u_scale;
uniform vec4 u_map;
uniform vec2 u_vpOrigin;
uniform sampler2D u_height;
uniform int u_hasHeight;
uniform float u_texel;
uniform float u_edge[11];
uniform vec4 u_lightPos;   // ground x, ground y, height, radius
uniform vec3 u_lightColor;
uniform vec3 u_airTint;
uniform int u_steps;       // of the march to the light, 0 = nothing blocks it
uniform vec4 u_post[8];    // Post: x, y, radius, height
uniform int u_posts;
uniform float u_postK;
uniform sampler2D u_walls; // engine WallMask, as in the light pass
uniform int u_wallOn;
uniform vec4 u_wallW[8];
float wallShade(vec2 phys) {
  if (u_wallOn == 0) return 0.0;
  ivec4 t = ivec4(texelFetch(u_walls, ivec2(floor(phys + u_vpOrigin)), 0) * 255.0 + 0.5);
  if (t == ivec4(0)) return 0.0;
  float k = 0.0;
  for (int c = 0; c < 4; ++c)
    for (int b = 0; b < 8; ++b)
      if ((t[c] & (1 << b)) != 0) k = max(k, u_wallW[c * 2 + b / 4][b - b / 4 * 4]);
  return k;
}
float heightAt(vec2 area) {
  ivec2 t = clamp(ivec2(floor(area / max(u_texel, 1.0))), ivec2(0), textureSize(u_height, 0) - ivec2(1));
  return texelFetch(u_height, t, 0).r;
}
float posts(vec3 q) {  // volume_logic PostShade
  float open = 1.0;
  vec2 d = (u_lightPos.xy - q.xy) / vec2(1.0, 0.72);
  float dd = max(dot(d, d), 1.0);
  for (int i = 0; i < 8; ++i) {
    if (i >= u_posts) break;
    vec4 o = u_post[i];
    vec2 c = (o.xy - q.xy) / vec2(1.0, 0.72);
    float t = clamp(dot(c, d) / dd, 0.0, 1.0);
    float up = mix(q.z, u_lightPos.z, t);
    open *= 1.0 - u_postK * (1.0 - smoothstep(o.z * 0.5, o.z * 1.4, length(d * t - c))) * (1.0 - smoothstep(o.w * 0.8, o.w * 1.1, up));
  }
  return open;
}
float walls(vec3 q, float jitter) {
  float hits = 0.0;
  for (int i = 0; i < u_steps; ++i) {
    vec3 s = mix(q, u_lightPos.xyz, (float(i) + jitter) / float(u_steps) * 0.94);
    // The point is inside or behind what the picture shows there: up to 34 px deep, behind that it is open again.
    float d = heightAt(vec2(s.x, s.y - s.z)) - s.z;
    hits += smoothstep(1.0, 5.0, d) * (1.0 - smoothstep(26.0, 34.0, d));
  }
  return 1.0 - clamp(hits / 1.5, 0.0, 1.0);
}
void main() {
  ivec2 t = ivec2(gl_FragCoord.xy);
  vec2 p = gl_FragCoord.xy * u_scale;
  vec2 m = p * u_map.xy + u_map.zw;
  vec4 d0 = texelFetch(u_d0, t, 0), d1 = texelFetch(u_d1, t, 0), d2 = texelFetch(u_d2, t, 0);
  float grain = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
  float through = 1.0, sum = 0.0;
  for (int i = 9; i >= 0; --i) {  // the top layer is the nearest to the eye
    float tau = i < 4 ? d0[i] : i < 8 ? d1[i - 4] : d2[i - 8];
    float share = through * (1.0 - exp(-tau));
    through *= exp(-tau);
    if (share < 0.0004) continue;
    float z = 0.5 * (u_edge[i] + u_edge[i + 1]);
    vec3 q = vec3(m.x, m.y + z, z);
    float d = length((u_lightPos.xyz - q) / vec3(1.0, 0.72, 1.0)) / u_lightPos.w;
    if (d >= 1.0) continue;
    float att = 1.0 - d * d;
    att *= att * (1.0 + 2.0 * (1.0 - d) * (1.0 - d));  // brightest round the flame itself
    att *= posts(q);
    if (u_steps > 0 && u_hasHeight == 1) att *= walls(q, fract(grain + float(i) * 0.618034));
    sum += share * att;
  }
  sum *= 1.0 - wallShade(p);
  if (sum <= 0.0) discard;
  gl_FragColor = vec4(u_airTint * u_lightColor * (sum * 1.10 * d2.z), 0.0);
}
)";

// 4. Takes the grain of the march out, never across the edge of something that stands in the fog.
const char* const kVolBlurFs = R"(#version 130
uniform sampler2D u_src;
uniform sampler2D u_d2;
uniform vec2 u_dir;
void main() {
  ivec2 t = ivec2(gl_FragCoord.xy), last = textureSize(u_src, 0) - ivec2(1);
  float own = texelFetch(u_d2, t, 0).a, k = 0.0;
  vec3 s = vec3(0.0);
  for (int i = -3; i <= 3; ++i) {
    ivec2 q = clamp(t + ivec2(u_dir) * i, ivec2(0), last);
    float w = exp(-float(i * i) / 6.0 - abs(texelFetch(u_d2, q, 0).a - own) * 9.0);
    s += texelFetch(u_src, q, 0).rgb * w;
    k += w;
  }
  gl_FragColor = vec4(s / k, texelFetch(u_src, t, 0).a);
}
)";

// 5. Over the lit picture, in its own px: of the four nearest px of the fog those that stand as high as this one.
const char* const kVolShowFs = R"(#version 130
uniform sampler2D u_src;
uniform sampler2D u_d2;
uniform float u_scale;
uniform vec4 u_map;
uniform vec2 u_vpOrigin;
uniform vec2 u_vpSize;
uniform sampler2D u_height;
uniform int u_hasHeight;
uniform float u_texel;
uniform sampler2D u_wallH;
uniform int u_wallHOn;
uniform sampler2D u_info;
uniform sampler2D u_cov;
uniform int u_sprites;
uniform int u_covValid;
uniform sampler2D u_airLight;  // a = how much there is to see (0 in the black void)
uniform sampler2D u_emis;
uniform int u_emisValid;
uniform sampler2D u_fxm;
uniform int u_fxmValid;
uniform vec2 u_side;       // window x from, to: the lit side of a wipe
uniform int u_measure;     // 1 = the share alone, in red
float fogFall(float h) { return exp(-max(h, 0.0) / 42.0) * clamp(1.0 - h / 150.0, 0.0, 1.0); }
float bodyFogFall(float h) { return 1.0 - smoothstep(0.0, 36.0, h); }
)"
#include "modules/lighting/volume_low.inc"
R"(
void main() {
  if (gl_FragCoord.x < u_side.x || gl_FragCoord.x >= u_side.y) discard;
  vec2 p = gl_FragCoord.xy - u_vpOrigin;
  vec2 m = p * u_map.xy + u_map.zw;
  float low = bodyLow(p);
  if (low < 0.0) {
    low = 0.0;
    for (int k = 0; k < 12; ++k) low += floorFall(p, m, k, 12) / 12.0;
  }
  vec2 g = p / u_scale - 0.5, f = fract(g);
  ivec2 b = ivec2(floor(g)), last = textureSize(u_src, 0) - ivec2(1);
  vec4 c = vec4(0.0);
  float k = 0.0, near = 0.0;
  for (int i = 0; i < 4; ++i) {
    ivec2 o = ivec2(i - i / 2 * 2, i / 2), q = clamp(b + o, ivec2(0), last);
    float there = texelFetch(u_d2, q, 0).a;
    vec2 e = mix(vec2(1.0) - f, f, vec2(o));
    float w = (e.x * e.y + 0.001) * exp(-abs(there - low) * 14.0);
    c += texelFetch(u_src, q, 0) * w;
    near += there * w;
    k += w;
  }
  c *= min((low + 0.03) / (near / k + 0.03), 1.0) / k;
  c *= smoothstep(0.10, 0.75, texture(u_airLight, p / u_vpSize).a);
  if (u_measure == 1) { gl_FragColor = vec4(c.a); return; }
  // A strong light glows, it never burns the floor under the fog out to a white blob.
  c.rgb /= 1.0 + 2.6 * max(max(c.r, max(c.g, c.b)) - 0.08, 0.0);
  // Spells and flames shine through, as in the flat fog (the composite's fxCover and untinted).
  ivec2 w = ivec2(floor(gl_FragCoord.xy));
  float cover = 0.0;
  if (u_emisValid == 1) {
    vec4 si = u_sprites == 1 ? texelFetch(u_info, ivec2(floor(p)), 0) : vec4(-1.0);
    vec4 e = texelFetch(u_emis, w, 0) * (si.g < 0.0 || si.g >= 2047.5 ? 1.0 : 0.0);
    cover = max(smoothstep(0.01, 0.12, max(e.r, max(e.g, e.b))), e.a);
  }
  ivec2 z = textureSize(u_fxm, 0);
  if (u_fxmValid == 1 && w.x < z.x && w.y < z.y) {
    vec4 e = texelFetch(u_fxm, w, 0);
    cover = max(cover, max(sqrt(clamp(e.a, 0.0, 1.0)), smoothstep(0.01, 0.12, max(e.r, max(e.g, e.b)))));
  }
  c *= 1.0 - 0.75 * cover;
  float n = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5;  // no bands in thin fog
  gl_FragColor = vec4(max(c.rgb + n / 255.0 * step(0.001, c.a), vec3(0.0)), c.a);
}
)";

}  // namespace pstf::lighting
