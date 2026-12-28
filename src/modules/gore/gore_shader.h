// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org> (ScenePolish soft shapes)
// The gore module's shaders (gore_module.cpp; tools/gore_preview.cpp draws the same text off screen for
// the before / after picture). Every particle is one quad: TexCoord (u, v) runs -1..1 across it, (z, w)
// carry its turn in radians and floor(stretch * 16) + seed (Shape in gore_logic.h). u_form = Form.
#pragma once

#include "engine/walls.h"

namespace pstf::gore {

inline constexpr const char* kGoreVs = R"(#version 130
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

// Forms: 0 blob = (1 - d^2)^2 (GemRB SoftShape), 1 disc = hard edge with a 30 % soft rim, 2 drop = a round
// head with a thin fading tail drawn out behind it (wet: darker inside, a small glint), 3 splat = a stain with a ragged
// edge, a crown of spikes, a streak and satellite drops the way the drop ran and a darker drying rim,
// 4 shard = a convex chip with 3 to 5 corners (a splinter when stretched) lit on one face with a dark rim.
// The edges of 2..4 are one pixel wide at any size (fwidth). The occlusion gate (issue #2): u_occ holds,
// per pixel, the draw slot of the frontmost creature (0 = none, else slot + 1); a pixel hides where a
// creature drawn after the owner (u_owner, -1 = unknown) is in front of it, so a hit's blood stays behind
// a creature standing between the camera and the owner. Walls: engine/walls.h.
inline constexpr const char* kGoreFs = "#version 130\n" PSTF_WALL_GLSL R"(
in vec2 v_uv;
in vec2 v_par;
in vec4 v_col;
uniform int u_form;
uniform sampler2D u_occ;
uniform float u_owner;
uniform int u_occ_on;
float Hash(float n) { return fract(sin(n) * 43758.5453); }
vec2 Turn(vec2 p, float a) {
  float c = cos(a), s = sin(a);
  return vec2(c * p.x + s * p.y, c * p.y - s * p.x);
}
// a drop: head of radius 0.85 at x = st - 1, a thin tail narrowing back to x = -st (p spans -st..st)
float DropDist(vec2 p, float st) {
  float hx = st - 1.0;
  float d = length(p - vec2(hx, 0.0)) - 0.85;
  if (st > 1.01 && p.x < hx && p.x > -st) d = min(d, abs(p.y) - 0.85 * pow((p.x + st) / (hx + st), 2.2));
  return d;
}
// a stain: body of radius 1 (st times as long ahead, +x), p spans -(st + 0.8)..st + 0.8; rim = r / edge
float SplatDist(vec2 p, float st, float seed, out float rim) {
  vec2 q = vec2(p.x / (p.x > 0.0 ? st : 1.0 + 0.3 * (st - 1.0)), p.y * (1.0 + 0.2 * (st - 1.0)));
  float r = length(q), ang = atan(q.y, q.x), s1 = seed * 6.2832;
  float edge = 1.0 + 0.09 * sin(3.0 * ang + s1) + 0.06 * sin(5.0 * ang + 2.3 * s1) + 0.035 * sin(11.0 * ang + 4.1 * s1);
  float spikes = floor(7.0 + Hash(seed * 91.0) * 5.0);
  float ahead = mix(1.0, smoothstep(-0.3, 1.0, cos(ang)), clamp(st - 1.0, 0.0, 1.0));
  edge += pow(max(0.0, cos(spikes * ang + s1 * 3.0)), 16.0) * (0.2 + 0.15 * (st - 1.0)) * ahead;
  rim = r / edge;
  float d = (r - edge) * 0.8;
  for (int i = 0; i < 6; ++i) {
    float fi = float(i);
    float h1 = Hash(seed * 13.0 + fi * 1.7), h2 = Hash(seed * 29.0 + fi * 3.1), h3 = Hash(seed * 47.0 + fi * 5.3);
    if (h3 < 0.3) continue;  // some splats throw fewer
    vec2 c = st > 1.2 ? vec2(st + 0.1 + 0.5 * h1, (h2 - 0.5) * 1.1)
                      : vec2(cos(h2 * 6.2832), sin(h2 * 6.2832)) * (1.25 + 0.4 * h1);
    float dd = length(p - c) - (0.04 + 0.13 * (h3 - 0.3));
    if (dd < d) {
      d = dd;
      rim = 1.0;
    }
  }
  return d;
}
// a chip: 3 to 5 corners around the centre (its outline the intersection of their edges' half planes, so
// always convex); thin when st > 1.5. side > 0 = the face the light falls on.
float ShardDist(vec2 p, float st, float seed, out float side) {
  float n = Hash(seed * 7.0) < 0.5 ? 3.0 : (Hash(seed * 11.0) < 0.6 ? 4.0 : 5.0);
  float a0 = Hash(seed * 17.0) * 6.2832;
  side = dot(p, vec2(cos(a0 + 1.3), sin(a0 + 1.3)));
  if (st > 1.5) p.y *= st;
  float d = -1000.0;
  for (int i = 0; i < 5; ++i) {
    float fi = float(i);
    if (fi >= n) break;
    float fj = mod(fi + 1.0, n);
    float aa = a0 + 6.2832 * (fi + 0.35 * (Hash(seed * 23.0 + fi) - 0.5)) / n;
    float ab = a0 + 6.2832 * (fj + 0.35 * (Hash(seed * 23.0 + fj) - 0.5)) / n;
    vec2 va = vec2(cos(aa), sin(aa)) * (fi == 0.0 ? 1.0 : 0.55 + 0.45 * Hash(seed * 31.0 + fi));
    vec2 vb = vec2(cos(ab), sin(ab)) * (fj == 0.0 ? 1.0 : 0.55 + 0.45 * Hash(seed * 31.0 + fj));
    vec2 e = vb - va, nrm = normalize(vec2(e.y, -e.x));
    if (dot(nrm, va) < 0.0) nrm = -nrm;
    d = max(d, dot(p - va, nrm));
  }
  return d;
}
void main() {
  bool hidden = WallHides();  // discarded after fwidth: derivatives want every pixel of the quad still running
  vec3 col = v_col.rgb;
  float a;
  if (u_form <= 1) {
    float d2 = dot(v_uv, v_uv);
    if (d2 >= 1.0 || hidden) discard;
    a = u_form == 1 ? 1.0 - smoothstep(0.7, 1.0, sqrt(d2)) : (1.0 - d2) * (1.0 - d2);
  } else {
    float st = max(1.0, floor(v_par.y) / 16.0), seed = fract(v_par.y);
    vec2 p = Turn(v_uv, v_par.x);
    float d, inner = 1.0;
    if (u_form == 2) {
      vec2 q = p * st;
      d = DropDist(q, st);
      col *= mix(1.0, 0.72, smoothstep(0.0, -0.6, d));
      float glint = 1.0 - smoothstep(0.0, 0.3, length(q - vec2(st - 1.25, -0.3)));
      col = mix(col, min(col * 2.4 + 0.06, vec3(1.0)), glint * 0.35);
      inner = mix(0.4, 1.0, clamp((q.x + st) / (2.0 * st - 1.0), 0.0, 1.0));  // the tail is a thin wet trace
    } else if (u_form == 3) {
      float rim;
      vec2 q = p * (st + 0.8);
      d = SplatDist(q, st, seed, rim);
      float ring = smoothstep(0.6, 1.0, rim);
      col *= mix(0.95, 0.62, ring) * (0.93 + 0.07 * sin(q.x * 4.7 + seed * 20.0) * sin(q.y * 5.3 - seed * 13.0));
      inner = mix(0.84, 1.0, ring);
    } else {
      float side;
      d = ShardDist(p, st, seed, side);
      col *= (side > 0.0 ? 1.14 : 0.82) * mix(0.55, 1.0, smoothstep(0.0, 0.22, -d));
    }
    float w = max(fwidth(d), 1e-4);
    a = (1.0 - smoothstep(-w, w, d)) * inner;
    if (a <= 0.0) discard;
  }
  if (hidden) discard;
  if (u_occ_on == 1 && u_owner >= 0.0) {
    float front = texelFetch(u_occ, ivec2(gl_FragCoord.xy), 0).r * 255.0 - 1.0;
    if (front > u_owner) discard;
  }
  gl_FragColor = vec4(col, v_col.a * a);
}
)";

// TexCoord (z, w) of a quad: the turn, and floor(stretch * 16) + seed (seed kept below 1).
inline float ShapeParam(float stretch, float seed) {
  const float s = seed < 0.0f ? 0.0f : (seed > 0.999f ? 0.999f : seed);
  return float(int(stretch * 16.0f + 0.5f)) + s;
}

}  // namespace pstf::gore
