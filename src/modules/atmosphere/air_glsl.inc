// SPDX-License-Identifier: GPL-2.0-or-later
// GLSL of the air (haze, ground fog), one string literal: the lighting composite includes it between its own pieces.
// Needs u_air, u_airTime, u_airWind.
R"(// Air (atmosphere_logic AreaAir, FogFall): value noise on a grid fixed to the area, so the fog stays where it is while the view moves.
float airHash(ivec2 p) {
  uint n = uint(p.x) * 1597334677u ^ uint(p.y) * 3812015801u;
  n = (n ^ (n >> 15u)) * 2246822519u;
  n ^= n >> 13u;
  return float(n & 65535u) / 65535.0;
}
float airNoise(vec2 p) {
  vec2 i = floor(p), f = p - i;
  f = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
  ivec2 c = ivec2(i);
  return mix(mix(airHash(c), airHash(c + ivec2(1, 0)), f.x), mix(airHash(c + ivec2(0, 1)), airHash(c + ivec2(1, 1)), f.x), f.y);
}
float airFbm(vec2 p) {  // smoke: each finer layer turned, so no grid shows
  float s = 0.0, a = 0.5;
  for (int i = 0; i < 4; ++i) {
    s += a * airNoise(p);
    p = mat2(0.80, 0.60, -0.60, 0.80) * p * 2.03 + 19.7;
    a *= 0.5;
  }
  return s / 0.9375;
}
// x = ground fog, y = haze (shares of the pixel), z = how bright the smoke is there (folds light and dark). m: area px, low: the fog that is
// left at the pixel's height (fogFall), seen: 0 in the black void, glow: light above the ambient, far: 1 at the far (top) edge of the view.
float fogFall(float h) { return exp(-max(h, 0.0) / 42.0) * clamp(1.0 - h / 150.0, 0.0, 1.0); }  // atmosphere_logic FogFall
float bodyFogFall(float h) { return 1.0 - smoothstep(0.0, 36.0, h); }  // atmosphere_logic BodyFogFall: feet and legs only
// How thick the smoke is over a point of the floor (x) and how bright (y). q: area px, y already stretched.
vec2 airBank(vec2 q) {
  float t = u_airTime;
  // Smoke = noise bent by noise: the bends move at their own pace, so it curls instead of sliding along as a picture. Gentle bends
  // only: strong ones fold the noise into hard creases. As in Diablo II Resurrected the fog hovers: it sways a few px and churns
  // where it lies. Only outside a light wind (u_airWind) carries it along as well.
  vec2 sway = vec2(sin(t * 0.23 + q.y / 210.0), sin(t * 0.17 + q.x / 260.0)) * 9.0;
  vec2 w = (q - vec2(1.0, 0.27) * (t * u_airWind) - sway) / 260.0;
  vec2 bend = vec2(airNoise(w * 1.1 + vec2(t * 0.055, 5.2)), airNoise(w * 1.1 + vec2(8.3, -t * 0.045))) - 0.5;
  float n = airFbm(w * vec2(1.0, 1.35) + bend * 0.8);
  float wisp = airFbm(w * vec2(2.3, 3.6) + bend * 1.9 + vec2(t * 0.035, 31.0 - t * 0.022));
  // Banks thin out over a long way and never quite end: a thin veil lies between them. More fog (u_air.x) = wider and thicker.
  // Each bank swells and thins in its own time (15 to 30 s).
  vec2 b = (q - vec2(0.7, 0.2) * (t * u_airWind)) / 560.0;
  float own = airNoise(b * 1.7 + 11.9);
  float bank = airNoise(b + 3.4) + 0.13 * sin(t * 0.30 + own * 18.0);
  float body = smoothstep(0.24, 0.86, n * 0.55 + bank * 0.45 + 0.10 * (min(u_air.x, 1.4) - 0.7));
  return vec2(0.16 + 2.1 * body * body * (0.35 + 1.3 * smoothstep(0.25, 0.75, wisp)), 0.82 + 0.36 * smoothstep(0.30, 0.70, wisp));
}
// Light through smoke: it never turns into a flat sheet of paint, and the floor always shows through.
float airShare(float thick) { return 0.37 * (1.0 - exp(-thick * u_air.x)); }
vec3 airAt(vec2 m, float low, float seen, float glow, float far) {
  vec2 q = vec2(m.x, m.y * 1.6);  // the floor is seen at a slant: banks are longer across than down
  float t = u_airTime;
  float fog = 0.0, shade = 1.0;
  if (u_air.x > 0.0 && low > 0.0) {
    vec2 k = airBank(q);
    shade = k.y;
    fog = airShare(k.x) * low * seen;
  }
  // Smoke rises round a flame: the haze there is torn into plumes that creep up the screen (6 to 8 px a second: faster
  // ones stood out against fog that only hovers).
  float plume = 0.0;
  if (glow > 0.01) plume = glow * (0.35 + 1.1 * smoothstep(0.35, 0.72, airNoise(vec2(q.x + 14.0 * sin(q.y / 60.0 + t * 0.2), q.y + t * 9.0) / vec2(58.0, 120.0)) * 0.6 + airNoise(vec2(q.x, q.y + t * 13.0) / vec2(27.0, 52.0) + 7.7) * 0.4));
  float slow = airNoise((q - vec2(1.0, 0.4) * (t * (1.0 + u_airWind))) / 540.0 + 7.3);
  float haze = 0.012 + 0.014 * slow + 0.09 * far * far * (0.7 + 0.6 * slow) + 0.025 * plume;
  return vec3(clamp(fog, 0.0, 0.88), clamp(haze * u_air.y * seen, 0.0, 0.6), shade);
}
)"
