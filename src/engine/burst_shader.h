// SPDX-License-Identifier: GPL-2.0-or-later
// GLSL of engine::DrawBursts (soft_draw.h) and of the strips that fly with them. tools/strike_preview draws the same text off screen.
#pragma once
#include "engine/walls.h"

namespace pstf::engine {

inline constexpr const char* kStripVs = R"(#version 130
uniform vec2 u_target;
out float v_t;
out vec4 v_col;
void main() {
  gl_Position = vec4(gl_Vertex.xy / u_target * 2.0 - 1.0, 0.0, 1.0);
  v_t = gl_MultiTexCoord0.x;
  v_col = gl_Color;
}
)";
// Across the strip t runs -1..1: a smooth bump, no hard edge.
inline constexpr const char* kStripFs = "#version 130\n" PSTF_WALL_GLSL R"(
uniform sampler2D u_occ;  // creatures in front of the owner hide it (occlusion.h)
uniform float u_owner;
uniform int u_occ_on;
in float v_t;
in vec4 v_col;
void main() {
  if (WallHides()) discard;
  if (u_occ_on == 1 && u_owner >= 0.0 && texelFetch(u_occ, ivec2(gl_FragCoord.xy), 0).r * 255.0 - 1.0 > u_owner) discard;
  float a = 1.0 - v_t * v_t;
  gl_FragColor = vec4(v_col.rgb, v_col.a * a * a);
}
)";

inline constexpr const char* kBurstVs = R"(#version 130
uniform vec2 u_target;
out vec2 v_uv;
void main() {
  gl_Position = vec4(gl_Vertex.xy / u_target * 2.0 - 1.0, 0.0, 1.0);
  v_uv = gl_MultiTexCoord0.xy;
}
)";
// One hit, a quad of -1..1 (y down the screen, 1 = the burst's radius). Its parts, each with its own strength: a white-hot flash,
// rays thrown outward, a smoky ring that runs out, a star, a crescent slash (or two jaws, or three tears), a lance along the blow
// and cracks. Output premultiplied for (ONE, ONE_MINUS_SRC_ALPHA): light adds, smoke and blood cover.
inline constexpr const char* kBurstFs = "#version 130\n" PSTF_WALL_GLSL R"(
uniform sampler2D u_occ;
uniform float u_owner;
uniform int u_occ_on;
uniform vec4 u_a;      // flash, rays, ring, star
uniform vec4 u_b;      // slash, lance, cracks, ink (1 = blood: it covers, no light)
uniform vec4 u_c;      // rays' number, star's points, slash's form (1 one, 2 jaws, 3 tears; below 0: mirrored), how far the rays lean up (flames)
uniform vec4 u_t;      // age 0..1, seed, the blow's angle, the slash's angle
uniform vec3 u_hot;
uniform vec3 u_glow;
uniform vec3 u_deep;
in vec2 v_uv;
float h1(float n) { return fract(sin(n * 12.9898) * 43758.5453); }
float h2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float noise(vec2 p) {
  vec2 i = floor(p), f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(h2(i), h2(i + vec2(1.0, 0.0)), f.x), mix(h2(i + vec2(0.0, 1.0)), h2(i + vec2(1.0, 1.0)), f.x), f.y);
}
float fbm(vec2 p) { return noise(p) * 0.55 + noise(p * 2.1 + 3.7) * 0.3 + noise(p * 4.3 + 9.1) * 0.15; }
vec2 turn(vec2 p, float a) {
  float c = cos(a), s = sin(a);
  return vec2(c * p.x + s * p.y, c * p.y - s * p.x);
}
// Rays: each direction has its own length and strength; they leave the middle as they age.
float rays(vec2 p, float r, float t, float seed, float n) {
  vec2 d = p / max(r, 1e-3);
  float thin = noise(d * n + seed * 31.0), wide = noise(d * n * 0.34 + seed * 17.0);
  float k = pow(thin, 2.6) * 1.5 + pow(wide, 2.2) * 0.8;
  float out_at = 0.30 + 0.70 * (1.0 - pow(1.0 - t, 3.0));
  float len = out_at * (0.45 + 0.55 * wide + 0.25 * thin);
  float inner = smoothstep(0.75 * t - 0.12, 0.75 * t + 0.20, r / max(out_at, 1e-3));
  return k * inner * pow(clamp(1.0 - r / max(len, 1e-3), 0.0, 1.0), 0.9);
}
// A crescent: part of a circle, thick in its middle, cut from one end to the other. -> x: its light, y: its thin bright edge.
vec2 crescent(vec2 p, float bend, float len, float w, float head, float tail) {
  float R = 1.0 / bend;
  vec2 q = p + vec2(0.0, R);
  float s = atan(q.x, q.y) * R / len;               // -1..1 along it
  float d = length(q) - R;
  float body = clamp(1.0 - s * s, 0.0, 1.0);
  float cut = smoothstep(head + 0.02, head - 0.16, s) * smoothstep(tail - 0.5, tail + 0.5, s) * step(abs(s), 1.0);
  float wid = w * body + 0.004;
  float inside = smoothstep(-wid * 1.8, 0.0, d) * (1.0 - smoothstep(0.0, wid * 0.35, d));
  float edge = exp(-pow(d / (0.012 + 0.10 * wid), 2.0));
  return vec2(inside * inside, edge) * cut * sqrt(body);
}
void main() {
  if (WallHides()) discard;
  if (u_occ_on == 1 && u_owner >= 0.0 && texelFetch(u_occ, ivec2(gl_FragCoord.xy), 0).r * 255.0 - 1.0 > u_owner) discard;
  float t = u_t.x, seed = u_t.y;
  vec2 p = v_uv;
  float r = length(p);
  if (r >= 1.0) discard;
  float rim = smoothstep(1.0, 0.86, r), left = 1.0 - t;
  vec3 c = vec3(0.0);
  float cover = 0.0;

  // the flash: there at once, gone in the first third
  float f = u_a.x * pow(left, 5.0);
  float fr = r / (0.55 + 0.6 * t);
  c += (u_hot * exp(-fr * fr * 26.0) * 1.7 + u_glow * exp(-fr * fr * 6.5) * 0.85) * f;

  if (u_a.y > 0.0) {
    vec2 q = p;
    if (u_c.w > 0.0) q.y += u_c.w * (0.18 + 0.5 * t) * smoothstep(0.0, 0.7, r), q.x *= 1.0 + 0.5 * u_c.w;  // flames: up
    float qr = length(q), k = rays(q, qr, t, seed, u_c.x) * left * left * u_a.y;
    c += mix(u_deep, u_glow, clamp(k * 1.4, 0.0, 1.0)) * k * 1.5 + u_hot * smoothstep(0.55, 1.25, k) * 0.8;
  }
  if (u_a.z > 0.0) {  // the ring: streaked smoke lit from within, brightest at its front
    float at = 0.22 + 0.62 * (1.0 - pow(left, 2.6));
    vec2 d = p / max(r, 1e-3);
    float x = r / (at * (1.0 + 0.16 * (fbm(d * 3.4 + seed * 7.0) - 0.5)));
    float streak = 0.25 + 1.5 * pow(noise(d * 13.0 + vec2(seed * 13.0, seed)), 1.6) * (0.5 + fbm(d * 4.0 + r * 2.0 + seed * 3.0));
    float gap = smoothstep(0.22, 0.62, fbm(d * 1.6 + seed * 29.0));
    float disc = smoothstep(0.25, 0.92, x) * (1.0 - smoothstep(0.90, 1.18, x)) * streak * mix(0.20, 1.0, gap);
    float front = exp(-pow((x - 0.97) / 0.075, 2.0)) * gap * (0.35 + 0.65 * streak);
    float k = u_a.z * pow(left, 1.6);
    c += (mix(u_deep, u_glow, 0.50) * disc * 0.95 + u_glow * front * 0.32 + u_hot * front * 0.22 * left * left) * k;
    cover = max(cover, disc * k * 0.35);
  }
  if (u_a.w > 0.0) {  // the star: long thin points, their ends split into colours
    float k = u_a.w * pow(left, 2.2), size = 0.55 + 0.45 * (1.0 - pow(left, 4.0));
    vec3 s = vec3(0.0);
    int n = int(u_c.y + 0.5);
    for (int i = 0; i < 8; ++i) {
      if (i >= n) break;
      float a = u_t.z + 3.14159265 * float(i) / float(n) + (h1(seed + float(i) * 3.1) - 0.5) * 0.25;
      vec2 q = turn(p, a);
      float len = size * (i == 0 ? 1.0 : 0.50 + 0.40 * h1(seed * 5.0 + float(i)));
      float along = clamp(1.0 - abs(q.x) / len, 0.0, 1.0);
      float wd = 0.006 + 0.050 * along * along * left;
      float y = q.y / wd;
      s += vec3(exp(-pow(y - 0.35 * (1.0 - along), 2.0)), exp(-y * y), exp(-pow(y + 0.35 * (1.0 - along), 2.0))) * along;
    }
    c += (u_glow * s * 0.75 + u_hot * smoothstep(0.35, 1.1, s) * 0.9) * k;
  }
  if (u_b.x > 0.0) {  // the slash
    float go = 1.0 - pow(1.0 - clamp(t / 0.34, 0.0, 1.0), 2.0), k = u_b.x * (1.0 - smoothstep(0.40, 1.0, t));
    float head = -1.0 + 2.25 * go, tail = -1.6 + 2.2 * smoothstep(0.15, 0.95, t);
    float form = abs(u_c.z);
    vec2 q = turn(u_c.z < 0.0 ? vec2(-p.x, p.y) : p, u_t.w), s = vec2(0.0);
    if (form < 1.5) {
      s = crescent(q, 1.15, 0.86, 0.15, head, tail);
    } else if (form < 2.5) {  // jaws: two rows of fangs that snap together
      float open = 0.42 * (1.0 - pow(clamp(t / 0.20, 0.0, 1.0), 2.0));
      for (int i = 0; i < 2; ++i) {
        float up = i == 0 ? -1.0 : 1.0;                        // the upper row, the lower one
        vec2 j = vec2(q.x, q.y * up);                          // y: from the bite's middle out to the gum
        float gum = open + 0.30 - 0.55 * j.x * j.x;
        s.x += 0.45 * exp(-pow((j.y - gum) / 0.045, 2.0)) * smoothstep(0.62, 0.35, abs(j.x));
        for (int f = 0; f < 6; ++f) {
          float at = (float(f) - 2.5) * 0.165 + 0.04 * up, big = f == 1 || f == 4 ? 1.0 : 0.62;
          float root = open + 0.30 - 0.55 * at * at, tip = root - 0.36 * big;
          float g = clamp((j.y - tip) / (root - tip), 0.0, 1.0);     // 0 at the tip
          float wd = 0.006 + 0.034 * g;
          float in_it = smoothstep(tip - 0.02, tip + 0.02, j.y) * smoothstep(root + 0.05, root - 0.03, j.y);
          float dx = (j.x - at) / wd;
          s += vec2(exp(-dx * dx * 0.30) * 0.75, exp(-dx * dx) * (0.35 + 0.65 * (1.0 - g))) * in_it;
        }
      }
    } else {  // three tears side by side, one after the other
      for (int i = 0; i < 3; ++i) {
        float o = float(i) - 1.0, late = 0.16 * float(i);
        vec2 j = q + vec2(0.10 * o, 0.23 * o);
        s += crescent(j, 0.75, 0.60 - 0.10 * abs(o), 0.075, head - late * 2.0, tail);
      }
    }
    if (u_b.w > 0.5) {  // blood: dark, ragged, wet at its edge
      float rag = 0.30 + 1.15 * fbm(q * vec2(6.0, 20.0) + seed * 23.0);
      float a = clamp((s.x * 0.95 + s.y * 0.8) * rag, 0.0, 1.0) * k;
      a = smoothstep(0.10, 0.55, a);
      c = mix(c, mix(u_deep, u_glow, clamp(s.y, 0.0, 1.0)), a);
      c += u_hot * s.y * a * 0.10;
      cover = max(cover, a);
    } else {
      float stroke = 0.65 + 0.5 * noise(vec2(q.x * 3.0, q.y * 40.0) + seed * 11.0);
      c += (u_glow * s.x * stroke * 1.05 + mix(u_glow, u_hot, 0.8) * s.y * 1.25) * k;
    }
  }
  if (u_b.w > 0.5) {  // a little red mist where it opened
    float m = smoothstep(0.62, 0.0, r + 0.45 * (fbm(p * 4.0 + seed * 9.0) - 0.4)) * pow(left, 2.0) * smoothstep(0.0, 0.10, t) * 0.50;
    c = c * (1.0 - m * (1.0 - cover)) + u_deep * 1.2 * m * (1.0 - cover);
    cover = cover + m * (1.0 - cover);
  }
  if (u_b.y > 0.0) {  // the lance: in at one side, out at the other
    vec2 q = turn(p, u_t.z);
    float go = clamp(t / 0.20, 0.0, 1.0), front = -1.0 + 2.05 * go, back = -1.4 + 2.2 * smoothstep(0.10, 0.80, t);
    float on = smoothstep(front + 0.01, front - 0.08, q.x) * smoothstep(back - 0.35, back + 0.35, q.x);
    float wd = 0.010 + 0.030 * (1.0 - abs(q.x)) * left;
    float l = exp(-pow(q.y / wd, 2.0)), halo = exp(-pow(q.y / (wd * 4.5), 2.0));
    c += (u_hot * l * 1.2 + u_glow * halo * 0.5) * on * u_b.y * left;
  }
  if (u_b.z > 0.0) {  // cracks: broken lines that jump outward
    float k = 0.0;
    for (int i = 0; i < 9; ++i) {
      float a = 0.698 * float(i) + (h1(seed * 3.0 + float(i)) - 0.5) * 0.5, len = 0.45 + 0.50 * h1(seed * 9.0 + float(i) * 1.7);
      vec2 q = turn(p, a);
      float seg = q.x * 5.0, b0 = h1(floor(seg) + float(i) * 7.0 + seed), b1 = h1(floor(seg) + 1.0 + float(i) * 7.0 + seed);
      float off = (mix(b0, b1, fract(seg)) - 0.5) * 0.055 * smoothstep(0.0, 0.2, q.x);
      float reach = len * (1.0 - pow(1.0 - clamp(t / 0.25, 0.0, 1.0), 2.0));
      float on = step(0.02, q.x) * smoothstep(reach, reach - 0.10, q.x) * smoothstep(1.1 * t - 0.25, 1.1 * t, q.x + 0.05);
      float wd = 0.040 * pow(clamp(1.0 - q.x / len, 0.0, 1.0), 1.4) + 0.004;  // splinters: broad at the middle
      k = max(k, on * (exp(-pow((q.y - off) / wd, 2.0)) + 0.45 * exp(-pow((q.y - off) / (wd * 3.2), 2.0))));
    }
    c += (u_glow * k + u_hot * smoothstep(0.8, 1.4, k) * 0.9) * u_b.z * pow(left, 1.3);
  }
  gl_FragColor = vec4(min(c, vec3(1.0)) * rim, clamp(cover, 0.0, 1.0) * rim);
}
)";

}  // namespace pstf::engine
