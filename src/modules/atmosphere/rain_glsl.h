// SPDX-License-Identifier: GPL-2.0-or-later
// Shaders of the rain (atmosphere_module.cpp DrawRain). Area px everywhere: a pixel's area point is phys * u_map.xy + u_map.zw.
#pragma once

namespace pstf::atmosphere {

// The whole view: the wet ground, the duller light and the fine rain further away.
inline constexpr const char* kWetVs = R"(#version 130
void main() { gl_Position = vec4(gl_Vertex.xy, 0.0, 1.0); }
)";
inline constexpr const char* kWetFs = R"(#version 130
uniform sampler2D u_scene;     // the lit picture (viewport px)
uniform sampler2D u_height;    // area height map, px
uniform sampler2D u_info;      // creatures: r = px above the feet, g < 0 = none (viewport px)
uniform sampler2D u_cov;       // how much of each pixel is a creature (window px)
uniform sampler2D u_airLight;  // rgb = the light in the air, a = what is to be seen (0 in the black outside a map)
uniform sampler2D u_open;      // floor under the open sky (Surface::open over the whole area)
uniform sampler2D u_mark;      // UI marks (circles, movement line; window px): rgb = as drawn, a = the mark's share
uniform vec4 u_map;
uniform vec2 u_vpOrigin;
uniform vec2 u_vpSize;
uniform vec2 u_area;           // size of u_open in area px
uniform float u_texel;
uniform vec4 u_have;           // 1 = there: height, info, cov, open
uniform vec4 u_weather;        // rain, wet, seconds, strength of the picture (a spell's black sky: 0)
uniform vec3 u_ambient;
uniform float u_slant;
uniform float u_haveMark;
float hash(ivec2 p) {
  uint n = uint(p.x) * 1597334677u ^ uint(p.y) * 3812015801u;
  n = (n ^ (n >> 15u)) * 2246822519u;
  n ^= n >> 13u;
  return float(n & 65535u) / 65535.0;
}
float noise(vec2 p) {
  vec2 i = floor(p), f = p - i;
  f = f * f * (3.0 - 2.0 * f);
  ivec2 c = ivec2(i);
  return mix(mix(hash(c), hash(c + ivec2(1, 0)), f.x), mix(hash(c + ivec2(0, 1)), hash(c + ivec2(1, 1)), f.x), f.y);
}
float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
float heightAt(vec2 m) {
  if (u_have.x < 0.5) return 0.0;
  ivec2 z = textureSize(u_height, 0);
  return texelFetch(u_height, clamp(ivec2(floor(m / u_texel)), ivec2(0), z - ivec2(1)), 0).r;
}
// How much of a pixel (viewport px) is a creature. The sprite buffer reaches 2 px past an HD figure, so its outline comes from the coverage
// buffer, soft edge and all; else a rim of dry floor stood round everybody. Self-lit ones (2048 = kSelfLitG) are in the sprite buffer only.
float figureAt(vec2 p) {
  float g = u_have.y > 0.5 ? texelFetch(u_info, ivec2(p), 0).g : -1.0;
  if (g >= 2047.5) return 1.0;
  if (u_have.z < 0.5) return g >= 0.0 ? 1.0 : 0.0;
  ivec2 q = ivec2(floor(p + u_vpOrigin)), z = textureSize(u_cov, 0);
  return q.x < z.x && q.y < z.y ? clamp(texelFetch(u_cov, q, 0).a, 0.0, 1.0) : 0.0;
}
// How much of a pixel is a UI mark that shows: it keeps its colour, no water over it. The lit picture has the mark mixed in by its share
// (lighting kMarkShowFs), so a pixel further off than the rest of the share allows was drawn over by something else.
float markAt(vec2 p, vec3 lit) {
  if (u_haveMark < 0.5) return 0.0;
  ivec2 q = ivec2(floor(p + u_vpOrigin)), z = textureSize(u_mark, 0);
  if (q.x >= z.x || q.y >= z.y) return 0.0;
  vec4 k = texelFetch(u_mark, q, 0);
  return any(greaterThan(abs(lit - k.rgb), vec3(1.0 - k.a + 1.5 / 255.0))) ? 0.0 : k.a;
}
// Rings where drops hit standing water: xy = slope, z = the bright rim.
vec3 rings(vec2 q, float t) {
  vec3 s = vec3(0.0);
  for (int k = 0; k < 2; ++k) {
    vec2 g = q / 20.0 + float(k) * vec2(0.37, 0.71);
    ivec2 c = ivec2(floor(g));
    float own = hash(c + ivec2(k * 131, 17)), at = t * (1.1 + 0.5 * own) + own * 9.0;
    int gen = int(floor(at));
    float age = at - floor(at);
    vec2 mid = vec2(hash(c + ivec2(gen * 7, 3 + k)), hash(c + ivec2(5 + k, gen * 11))) * 0.4 + 0.3;
    vec2 d = g - floor(g) - mid;
    float r = length(d), w = (r - age * 0.30) / 0.035;
    float ring = exp(-w * w) * (1.0 - age) * step(hash(c + ivec2(gen, gen * 3)), 0.12 + 0.25 * u_weather.x);
    s += vec3(d / max(r, 0.02) * ring, ring);
  }
  return s;
}
void main() {
  vec2 p = floor(gl_FragCoord.xy - u_vpOrigin) + 0.5;
  vec4 c = texelFetch(u_scene, ivec2(p), 0);
  float rain = u_weather.x, wet = u_weather.y, t = u_weather.z;
  vec2 m = p * u_map.xy + u_map.zw;
  vec4 al = texture(u_airLight, p / u_vpSize);
  float seen = smoothstep(0.10, 0.75, al.a);
  float figure = figureAt(p);
  vec3 col = c.rgb;
  float open = u_have.w > 0.5 ? texture(u_open, m / u_area).r * seen * (1.0 - figure) : 0.0;
  if (open > 0.0) open *= 1.0 - smoothstep(3.0, 10.0, heightAt(m));
  if (wet > 0.0 && open > 0.01) {
    vec2 q = vec2(m.x, m.y * 1.6);  // the floor is seen at a slant
    float n = noise(q / 74.0) * 0.56 + noise(q / 31.0 + 7.1) * 0.29 + noise(q / 12.0 + 3.7) * 0.15;
    // Water gathers in the low, dark parts of the painted ground.
    n += 0.06 * (0.35 - min(luma(c.rgb) / max(luma(al.rgb), 0.08), 0.7));
    // Shallow and clear at the shore, deeper further in; it draws back from the shore as the ground dries.
    float shore = n - (0.84 - 0.17 * wet);
    float pool = smoothstep(0.0, 0.055, shore) * smoothstep(0.0, 0.25, wet) * smoothstep(0.3, 0.8, open);
    float damp = wet * open;
    vec3 ring = rain > 0.0 && pool > 0.0 ? rings(q, t) * pool * min(rain * 1.5, 1.0) : vec3(0.0);
    float grey = luma(col);
    col = mix(vec3(grey), col, 1.0 + 0.16 * damp) * (1.0 - damp * (0.11 + 0.06 * pool));
    if (pool > 0.01) {  // only standing water mirrors; the damp stone round it is just darker
      // What stands behind the pixel, upside down: something h px high at a foot F shows at F - h, its image at F + h, 2 h further down.
      vec2 rough = (vec2(noise(q / 4.5), noise(q / 4.5 + 31.0)) - 0.5) * mix(3.0, 0.8, pool) + ring.xy * 7.0;
      // Water hides the grain of the stone under it.
      vec2 px = 1.0 / u_vpSize, r2 = vec2(2.5) / abs(u_map.xy);
      vec3 bed = (texture(u_scene, (p + vec2(r2.x, 0.0)) * px).rgb + texture(u_scene, (p - vec2(r2.x, 0.0)) * px).rgb +
                  texture(u_scene, (p + vec2(0.0, r2.y)) * px).rgb + texture(u_scene, (p - vec2(0.0, r2.y)) * px).rgb) * 0.25;
      col = mix(col, bed * 0.85, pool * 0.45);
      vec4 image = vec4(0.0);  // a = how much of an image there is
      for (int i = 1; i <= 36; ++i) {
        float s = float(i) * 3.4;
        vec2 a = m + rough * (0.3 + s / 70.0) - vec2(0.0, s);
        vec2 f = (a - u_map.zw) / u_map.xy;
        if (f.x < 0.0 || f.y < 0.0 || f.x >= u_vpSize.x || f.y >= u_vpSize.y) break;
        float h = heightAt(a);
        if (u_have.y > 0.5) {
          vec4 si = texelFetch(u_info, ivec2(f), 0);
          if (si.g >= 0.0 && figureAt(f) > 0.5) h = si.r;
        }
        if (h > 4.0 && abs(h - s * 0.5) < 4.0) {
          // a little blurred, more the further it stands from the water
          vec2 o = vec2(0.8 + s / 45.0, 0.0) / u_map.x, z = 1.0 / u_vpSize;
          vec3 mirror = texture(u_scene, f * z).rgb * 0.4 + (texture(u_scene, (f + o) * z).rgb + texture(u_scene, (f - o) * z).rgb) * 0.3;
          image = vec4(mirror, 1.0 - smoothstep(40.0, 120.0, s));
          break;
        }
      }
      col = mix(col, image.rgb, image.a * pool * 0.36);
      // Else Sigil's grey sky, faint and uneven, and the lamps near by.
      vec3 lamp = min(max(al.rgb - u_ambient, vec3(0.0)), vec3(1.0));
      col += (u_ambient * vec3(0.050, 0.056, 0.062) + lamp * 0.045) * noise(q / vec2(90.0, 40.0) + vec2(t * 0.03, 0.0)) * pool * (1.0 - image.a);
    }
    col += min(al.rgb, vec3(1.2)) * ring.z * 0.07;
  }
  if (rain > 0.0) {
    float dull = rain * seen;
    col = mix(col, vec3(luma(col)) * vec3(0.95, 1.0, 1.05), 0.16 * dull) * (1.0 - 0.04 * dull);
    float fine = 0.0;
    for (int k = 0; k < 2; ++k) {
      float w = k == 0 ? 3.4 : 5.2, len = k == 0 ? 30.0 : 48.0, speed = k == 0 ? 620.0 : 800.0;
      float x = (m.x - u_slant * m.y) / w + float(k) * 0.43;
      float col_x = floor(x), own = hash(ivec2(int(col_x), 91 + k));
      float y = (m.y - t * speed * (0.85 + 0.3 * own)) / len + own * 41.0;
      float on = step(1.0 - 0.025 * rain, hash(ivec2(int(col_x), int(floor(y)))));
      float along = y - floor(y), across = (x - col_x - 0.5) * 2.0;
      fine += on * smoothstep(0.0, 0.7, along) * (1.0 - smoothstep(0.85, 1.0, along)) * max(0.0, 1.0 - across * across * 4.0) * (k == 0 ? 0.6 : 1.0);
    }
    col += fine * dull * 0.055 * (min(al.rgb, vec3(1.3)) * 0.85 + 0.06) * vec3(0.95, 1.0, 1.06);
  }
  gl_FragColor = vec4(mix(c.rgb, clamp(col, 0.0, 1.0), u_weather.w * (1.0 - markAt(p, c.rgb))), c.a);
}
)";

// Near drops and their splashes: quads in area px.
inline constexpr const char* kDropVs = R"(#version 130
uniform vec4 u_map;
uniform vec2 u_vpSize;
out vec4 v_uv;    // xy -1..1, z = foot of the drop (area y), w = -1 a streak, else the splash's age 0..1
out vec2 v_m;
out float v_k;
void main() {
  v_uv = gl_MultiTexCoord0;
  v_m = gl_Vertex.xy;
  v_k = gl_Color.a;
  gl_Position = vec4((gl_Vertex.xy - u_map.zw) / u_map.xy / u_vpSize * 2.0 - 1.0, 0.0, 1.0);
}
)";
inline constexpr const char* kDropFs = R"(#version 130
uniform sampler2D u_height;
uniform sampler2D u_info;
uniform sampler2D u_airLight;
uniform vec2 u_vpOrigin;
uniform vec2 u_vpSize;
uniform float u_texel;
uniform vec4 u_have;
in vec4 v_uv;
in vec2 v_m;
in float v_k;
void main() {
  vec2 p = floor(gl_FragCoord.xy - u_vpOrigin) + 0.5;
  float up = 0.0;
  bool body = false;
  if (u_have.y > 0.5) {
    vec4 si = texelFetch(u_info, ivec2(p), 0);
    if (si.g >= 0.0) { up = si.r; body = true; }
  }
  if (!body && u_have.x > 0.5) up = texelFetch(u_height, clamp(ivec2(floor(v_m / u_texel)), ivec2(0), textureSize(u_height, 0) - ivec2(1)), 0).r;
  if (v_m.y + up > v_uv.z + 6.0) discard;  // what is painted here stands nearer than the drop
  vec4 al = texture(u_airLight, p / u_vpSize);
  float a = 0.0;
  if (v_uv.w < 0.0) {
    a = exp(-v_uv.x * v_uv.x * 3.0) * smoothstep(-1.0, 0.8, v_uv.y) * (1.0 - smoothstep(0.88, 1.0, v_uv.y));
  } else {
    if (body) discard;
    float age = v_uv.w;
    vec2 e = vec2(v_uv.x, (v_uv.y + 0.35) * 2.0);  // the ring lies on the floor
    float r = length(e), ring = (r - (0.20 + 0.70 * age)) / 0.16;
    a = exp(-ring * ring) * (1.0 - age) * 0.75;
    // One bead jumps back up. Several over a ring look like a paw print.
    vec2 o = v_uv.xy - vec2(0.0, -0.35 + 3.4 * age * (1.0 - age));
    a += exp(-dot(o * vec2(1.0, 0.6), o * vec2(1.0, 0.6)) * 130.0) * (1.0 - age) * 0.8;
  }
  a *= v_k * smoothstep(0.10, 0.75, al.a);
  gl_FragColor = vec4(min(al.rgb * 0.95 + 0.10, vec3(1.0)) * vec3(0.93, 0.98, 1.04), min(a, 1.0));
}
)";

}  // namespace pstf::atmosphere
