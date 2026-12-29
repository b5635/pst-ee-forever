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

// Forms: 0 blob = (1 - d^2)^2 (GemRB SoftShape), 1 disc = hard edge with a 30 % soft rim, 2 drop = a thin
// streak along its path like a flick of ink (no cartoon teardrop), 3 splat = a crisp ink-like stain with a
// lumpy edge, an uneven broken stroke when the drop hit running, fine specks,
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
// value noise and 3 octaves of it (0..1), for ragged soaked-in edges and the mottling inside a stain
float VNoise(vec2 p) {
  vec2 i = floor(p), f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  float n = i.x + i.y * 57.0;
  return mix(mix(Hash(n), Hash(n + 1.0), f.x), mix(Hash(n + 57.0), Hash(n + 58.0), f.x), f.y);
}
float Fbm(vec2 p) { return 0.5 * VNoise(p) + 0.3 * VNoise(p * 2.03 + 17.0) + 0.2 * VNoise(p * 4.11 + 31.0); }
// a drop in flight, radius 1 at its front (x = st - 1) back to x = 1 - st: barely stretched it is a lumpy
// rounded blob (no teardrop point), drawn out it thins behind into a streak like a flick of ink (to 0.2) and
// a little at its front too, so it has no round head
float DropDist(vec2 p, float st, float seed) {
  float hx = st - 1.0, bx = 1.0 - st;
  float t = clamp((p.x - bx) / max(hx - bx, 1e-3), 0.0, 1.0);
  float back = mix(0.85, 0.2, smoothstep(1.4, 3.0, st));
  float wobble = (VNoise(p * 1.8 + seed * 41.0) - 0.5) * 0.35;
  return length(p - vec2(mix(bx, hx, t), 0.0)) - mix(back, 1.0, pow(t, 1.5)) * (1.0 - 0.45 * smoothstep(0.6, 1.0, t) * smoothstep(1.4, 3.0, st)) + wobble;
}
// a stain, crisp like ink. A drop that fell straight (st <= 1.3) is a lumpy body of radius about 1 with a crown of thin
// spikes and specks all round. One that hit running is a stroke along +x, never a round head on a thin tail (a floor
// full of those reads as tadpoles): thinner the longer it ran, widest anywhere along its length (its seed says where), its
// edges uneven, the far end often broken off into pieces, fine specks ahead.
// p spans -(st + 0.8)..st + 0.8; rim = how near the edge (0 = the middle)
float SplatDist(vec2 p, float st, float seed, out float rim) {
  float d;
  if (st <= 1.3) {
    float r = length(p);
    vec2 dir = p / max(r, 1e-3);
    float edge = 0.75 + 0.45 * Fbm(dir * 1.9 + vec2(seed * 37.0, seed * 11.0)) + 0.1 * Fbm(p * 4.0 + seed * 23.0);
    rim = r / edge;
    d = (r - edge) * 0.8;
  } else {
    float h1 = Hash(seed * 61.0), h2 = Hash(seed * 67.0), h3 = Hash(seed * 73.0);
    float run = clamp((st - 1.3) / 3.2, 0.0, 1.0);
    float x0 = -mix(0.95, 0.6 * st, run * h3), x1 = mix(1.15, st + 0.3, 0.35 + 0.65 * run);
    float t = (p.x - x0) / (x1 - x0), tc = clamp(t, 0.0, 1.0);
    float peak = 0.22 + 0.5 * h1;
    float w = tc < peak ? pow(tc / peak, 0.55) : pow((1.0 - tc) / (1.0 - peak), mix(0.6, 1.0, run));
    float half_w = mix(0.8, 0.3, sqrt(run)) * (0.75 + 0.5 * h2);
    float wob = VNoise(vec2(p.x * 1.7 + seed * 91.0, seed * 19.0)), side = p.y > 0.0 ? 7.0 : 0.0;
    w *= half_w * (0.6 + 0.55 * wob + 0.35 * VNoise(vec2(p.x * 3.6 + seed * 53.0, side)));
    float bend = (h2 - 0.5) * 0.3 * tc * tc * st * 0.5;
    d = abs(p.y - bend) - w;
    d = max(d, max(x0 - p.x, p.x - x1));
    // the thin end breaks up: gaps in it where a slow noise runs low
    float gap = 0.4 - 0.7 * VNoise(vec2(p.x * 1.6 + seed * 131.0, seed * 29.0)) - 0.3 * VNoise(p * 5.0 + seed * 77.0);
    if (h3 > 0.35) d = max(d, gap - 0.25 * (1.0 - smoothstep(0.35, 0.7, tc)));
    rim = 1.0 + d / max(w, 0.05);
  }
  if (st <= 1.3) {  // a drop that fell straight: a crown of thin spikes thrown out all round
    for (int i = 0; i < 7; ++i) {
      float fi = float(i);
      float h1 = Hash(seed * 71.0 + fi * 2.3), h2 = Hash(seed * 83.0 + fi * 4.7);
      if (h2 < 0.3) continue;
      float ang = (fi + h1 * 0.8) * 0.8976;  // 7 around, jittered
      vec2 dir = vec2(cos(ang), sin(ang));
      float len = 1.05 + 0.6 * h2, t = clamp((dot(p, dir) - 0.5) / (len - 0.5), 0.0, 1.0);
      float dd = length(p - dir * mix(0.5, len, t)) - mix(0.2, 0.025, t);
      if (dd < d) {
        d = dd;
        rim = 0.8;
      }
    }
  }
  for (int i = 0; i < 9; ++i) {  // specks
    float fi = float(i);
    float h1 = Hash(seed * 13.0 + fi * 1.7), h2 = Hash(seed * 29.0 + fi * 3.1), h3 = Hash(seed * 47.0 + fi * 5.3);
    if (h3 < (st > 1.3 ? 0.6 : 0.35)) continue;
    float ang = st > 1.3 ? (h2 - 0.5) * 0.7 : h2 * 6.2832;
    vec2 c = vec2(cos(ang), sin(ang)) * (st > 1.3 ? 1.0 + (st - 0.4) * h1 : 1.15 + 0.55 * h1);
    float dd = length(p - c) - (0.03 + 0.09 * (h3 - 0.35));
    if (dd < d) {
      d = dd;
      rim = 0.9;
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
      d = DropDist(q, st, seed);
      col *= mix(1.0, 0.85, smoothstep(0.0, -0.7, d));
      inner = mix(0.6, 1.0, clamp((q.x + st - 1.0) / (2.0 * st - 2.0 + 1e-3), 0.0, 1.0));  // a touch fainter behind
    } else if (u_form == 3) {
      float rim;
      vec2 q = p * (st + 0.8);
      d = SplatDist(q, st, seed, rim);
      // dense like ink: a little darker where it pools, a slightly thinner edge, a faint mottle
      float thick = 1.0 - smoothstep(0.2, 1.0, rim);
      float mottle = Fbm(q * 2.6 + seed * 50.0);
      col *= mix(1.05, 0.8, thick) * (0.94 + 0.12 * mottle);
      inner = mix(0.88, 1.0, thick);
    } else {
      float side;
      d = ShardDist(p, st, seed, side);
      col *= (side > 0.0 ? 1.14 : 0.82) * mix(0.55, 1.0, smoothstep(0.0, 0.22, -d));
    }
    float w = max(fwidth(d), 1e-4);  // a one-pixel edge: crisp like ink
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
