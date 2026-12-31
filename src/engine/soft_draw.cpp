// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/soft_draw.h"

#include "engine/walls.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "core/log.h"
#include "engine/burst_shader.h"
#include "engine/gl_world.h"
#include "engine/occlusion.h"
#include "engine/render.h"
#include "modules/lighting/lighting_logic.h"

namespace pstf::engine {
namespace {

constexpr unsigned kQuads = 0x0007, kBlend = 0x0BE2, kVertexShader = 0x8B31, kFragmentShader = 0x8B30,
                   kCompileStatus = 0x8B81, kLinkStatus = 0x8B82, kSrcAlpha = 0x0302, kOneMinusSrcAlpha = 0x0303,
                   kOne = 1, kFuncAdd = 0x8006, kScissor = 0x0C11, kDepth = 0x0B71, kCull = 0x0B44,
                   kStencil = 0x0B90, kAlphaTest = 0x0BC0;

Gl g_gl = {};
bool g_loaded = false, g_off = false;
unsigned g_prog = 0;
int g_u_target = -1, g_u_occ = -1, g_u_occ_on = -1, g_u_owner = -1, g_u_walls = -1, g_u_wall_bits = -1;

// Puffs: uv -1..1 across the quad, z = seed. Two octaves of value noise break the outline and the fill;
// the top is lighter (lit from above), the edge fades out smoothly.
const char* kVsPuff = R"(#version 130
uniform vec2 u_target;
out vec4 v_uv;
out vec4 v_col;
void main() {
  gl_Position = vec4(gl_Vertex.xy / u_target * 2.0 - 1.0, 0.0, 1.0);
  v_uv = gl_MultiTexCoord0;
  v_col = gl_Color;
}
)";
const char* kFsPuff = "#version 130\n" PSTF_WALL_GLSL R"(
in vec4 v_uv;
in vec4 v_col;
uniform sampler2D u_occ;
uniform float u_owner;
uniform int u_occ_on;
float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float noise(vec2 p) {
  vec2 i = floor(p), f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
}
void main() {
  if (WallHides()) discard;
  if (u_occ_on == 1 && u_owner >= 0.0 && texelFetch(u_occ, ivec2(gl_FragCoord.xy), 0).r * 255.0 - 1.0 > u_owner + 0.5) discard;
  vec2 p = v_uv.xy;
  float s = v_uv.z;
  float n = 0.62 * noise(p * 2.3 + vec2(s, s * 0.7)) + 0.38 * noise(p * 5.1 + vec2(s * 1.9, -s));
  float r = length(p);
  float edge = 0.62 + 0.38 * n;
  float a = 1.0 - smoothstep(edge * 0.15, edge, r);
  a *= 0.7 + 0.3 * n;
  float shade = 0.82 + 0.22 * n + 0.12 * (-p.y);
  gl_FragColor = vec4(min(v_col.rgb * shade, vec3(1.0)), v_col.a * a);
}
)";

// The movement line. Premultiplied output (ONE, ONE_MINUS_SRC_ALPHA): the dark edge covers, the glow adds.
// v_uv: across in area px, px along the line, broken.
const char* kVsPath = R"(#version 130
uniform vec2 u_target;
out vec4 v_uv;
out vec4 v_col;
void main() {
  gl_Position = vec4(gl_Vertex.xy / u_target * 2.0 - 1.0, 0.0, 1.0);
  v_uv = gl_MultiTexCoord0;
  v_col = gl_Color;
}
)";
const char* kFsPath = R"(#version 130
uniform float u_time;
in vec4 v_uv;
in vec4 v_col;
void main() {
  float d = abs(v_uv.x), s = v_uv.y;
  float dash = mix(1.0, smoothstep(2.0, 4.0, abs(fract(s / 20.0) * 20.0 - 10.0) ), v_uv.z);
  // slow, long waves of light: brighter, hardly wider (a wave that widens the line reads as beads on a string)
  float f = fract((s + d * 1.5 - u_time * 52.0) / 84.0);
  float wave = smoothstep(0.15, 0.80, f) * (1.0 - smoothstep(0.80, 1.0, f)) * (1.0 - v_uv.z);
  float core = 1.0 - smoothstep(0.5, 1.5 + wave * 0.15, d);
  float glow = exp(-d * d / (5.0 + wave * 1.5));
  float edge = 1.0 - smoothstep(1.6, 5.2, d);
  vec3 ivory = vec3(1.0, 0.72 + 0.33 * v_col.g, 0.84);  // follows the line's own green (less at night)
  vec3 c = v_col.rgb * glow * (0.42 + 0.28 * wave) + mix(v_col.rgb, ivory, 0.40 + 0.35 * wave) * core * (0.62 + 0.25 * wave);
  float a = max(edge * 0.5, core * 0.85);
  float k = v_col.a * dash;
  gl_FragColor = vec4(c * k, a * k);
}
)";
// Marks: uv -1..1 over the quad, z = kind.
const char* kFsMark = R"(#version 130
uniform float u_time;
in vec4 v_uv;
in vec4 v_col;
const float TAU = 6.2831853;
float band(float r, float at, float w) { return 1.0 - smoothstep(w * 0.4, w, abs(r - at)); }
void main() {
  vec2 p = v_uv.xy;
  float r = length(p), light = 0.0, dark = 0.0, hot = 0.0;
  if (v_uv.z < 0.5) {
    // a worn ring with a gap at each quarter, four blades turning inside it, a slow ripple, a spark in the middle
    float a = atan(p.y, p.x);
    float gap = smoothstep(0.05, 0.16, abs(fract(a / TAU * 4.0 + 0.5) - 0.5));
    float ring = band(r, 0.70, 0.075) * gap;
    float t = a - u_time * 0.7;
    float q = abs(fract(t / TAU * 4.0) - 0.5) * 2.0;             // 0 on a blade's axis
    float blade = (1.0 - smoothstep(0.0, 0.46 - r * 0.42, q)) * smoothstep(0.26, 0.36, r) * (1.0 - smoothstep(0.50, 0.60, r));
    float w = fract(u_time * 0.55);
    float ripple = band(r, 0.70 + 0.26 * w, 0.05) * (1.0 - w) * 0.55;
    float spark = exp(-r * r * 70.0) * (0.75 + 0.25 * sin(u_time * 4.0));
    light = ring + blade * 0.8 + ripple + spark + 0.28 * exp(-pow((r - 0.68) * 5.0, 2.0));
    hot = ring * 0.55 + spark + blade * 0.25;
    dark = band(r, 0.70, 0.17) * 0.5 + (1.0 - smoothstep(0.2, 0.66, r)) * 0.22;
  } else if (v_uv.z < 1.5) {
    float m = 1.0 - smoothstep(0.62, 0.82, max(abs(p.x), abs(p.y)));
    float d = min(abs(p.x - p.y), abs(p.x + p.y)) * 0.707;
    float stroke = (1.0 - smoothstep(0.05, 0.12, d)) * m;
    light = stroke + exp(-d * d * 60.0) * m * 0.5;
    hot = stroke * 0.35;
    dark = (1.0 - smoothstep(0.08, 0.26, d)) * m * 0.55;
  } else {
    light = band(r, 0.6, 0.2) + exp(-r * r * 9.0) * 0.5;
    hot = band(r, 0.6, 0.12) * 0.6;
    dark = (1.0 - smoothstep(0.6, 0.95, r)) * 0.5;
  }
  vec3 c = mix(v_col.rgb, vec3(1.0, 0.95, 0.84), clamp(hot, 0.0, 0.85)) * light;
  gl_FragColor = vec4(c * v_col.a, clamp(max(dark, light * 0.6), 0.0, 1.0) * v_col.a);
}
)";
// A spell's area. The distance to its rim is measured on the ground (y stretched by 4/3, as the engine's range test does), so
// circles are ellipses on the screen. Looks after BG2RadarOverlay's SpellAreaRenderer ("Penumbra" and "LightRim"; Aleksandra
// Lukianchenko, MIT: third_party/bg2-radar-overlay), redone as shaders.
const char* kFsArea = R"(#version 130
uniform vec3 u_c[8];
uniform int u_n;
uniform vec2 u_p[3];
uniform vec4 u_look;  // x: 0 shade, 1 glow; y: glow fill; z: seconds; w: area px per screen px
in vec4 v_uv;
in vec4 v_col;
float triangle(vec2 p) {
  vec2 a = u_p[0], b = u_p[1], c = u_p[2];
  vec2 ab = b - a, bc = c - b, ca = a - c, pa = p - a, pb = p - b, pc = p - c;
  vec2 q0 = pa - ab * clamp(dot(pa, ab) / dot(ab, ab), 0.0, 1.0);
  vec2 q1 = pb - bc * clamp(dot(pb, bc) / dot(bc, bc), 0.0, 1.0);
  vec2 q2 = pc - ca * clamp(dot(pc, ca) / dot(ca, ca), 0.0, 1.0);
  float s = sign(ab.x * ca.y - ab.y * ca.x);
  vec2 d = min(min(vec2(dot(q0, q0), s * (pa.x * ab.y - pa.y * ab.x)), vec2(dot(q1, q1), s * (pb.x * bc.y - pb.y * bc.x))),
               vec2(dot(q2, q2), s * (pc.x * ca.y - pc.y * ca.x)));
  return -sqrt(d.x) * sign(d.y);
}
void main() {
  vec2 p = vec2(v_uv.x, v_uv.y * 4.0 / 3.0);
  float d = 1e6, size = 90.0;
  if (u_n == 0) {
    d = triangle(p);
  } else {
    for (int i = 0; i < u_n; ++i) {
      vec2 q = p - vec2(u_c[i].x, u_c[i].y * 4.0 / 3.0);
      float e = length(q) - u_c[i].z;
      if (e < d) d = e, size = u_c[i].z;
    }
  }
  float px = max(u_look.w, 0.5);
  if (u_look.x < 0.5) {
    float a = smoothstep(-2.0 * px, 16.0 * px, d) * v_col.a;
    gl_FragColor = vec4(v_col.rgb * a, a);
    return;
  }
  float t = clamp(1.0 + d / clamp(size * 0.42, 16.0, 130.0), 0.0, 1.0) * step(d, 0.0);
  float breathe = 0.92 + 0.08 * sin(u_look.z * 2.4);
  float glow = (0.10 * step(d, 0.0) + 0.52 * t * t) * u_look.y * breathe;
  float line = 1.0 - smoothstep(0.7 * px, 1.9 * px, abs(d));
  float dark = 0.35 * (1.0 - smoothstep(1.5 * px, 4.5 * px, abs(d)));
  vec3 bright = mix(v_col.rgb, vec3(1.0, 0.95, 0.84), 0.35);
  vec3 c = v_col.rgb * glow * (1.0 - line) + bright * line * 0.9;
  gl_FragColor = vec4(c * v_col.a, clamp(max(max(glow * 0.6, line * 0.9), dark), 0.0, 1.0) * v_col.a);
}
)";
unsigned g_prog_area = 0;
int g_u_area_target = -1, g_u_area_c = -1, g_u_area_n = -1, g_u_area_p = -1, g_u_area_look = -1;
bool g_off_area = false;
constexpr float kPathHalf = 7.0f;  // the ribbon's half width with its glow, area px
unsigned g_prog_path = 0, g_prog_mark = 0;
int g_u_path_target = -1, g_u_path_time = -1, g_u_mark_target = -1, g_u_mark_time = -1;
bool g_off_path = false;

unsigned g_prog_puff = 0;
int g_u_target_puff = -1;
bool g_off_puff = false;

unsigned Compile(unsigned type, const char* src) {
  const unsigned s = g_gl.CreateShader(type);
  g_gl.ShaderSource(s, 1, &src, nullptr);
  g_gl.CompileShader(s);
  int ok = 0;
  g_gl.GetShaderiv(s, kCompileStatus, &ok);
  if (!ok) {
    char buf[1024] = {};
    g_gl.GetShaderInfoLog(s, sizeof buf - 1, nullptr, buf);
    Log("soft_draw: shader failed: %s", buf);
    return 0;
  }
  return s;
}

unsigned Link(const char* vs, const char* fs) {
  const unsigned v = Compile(kVertexShader, vs), f = Compile(kFragmentShader, fs);
  if (!v || !f) return 0;
  const unsigned p = g_gl.CreateProgram();
  g_gl.AttachShader(p, v);
  g_gl.AttachShader(p, f);
  g_gl.LinkProgram(p);
  g_gl.DeleteShader(v);
  g_gl.DeleteShader(f);
  int ok = 0;
  g_gl.GetProgramiv(p, kLinkStatus, &ok);
  if (!ok) {
    Log("soft_draw: program link failed");
    return 0;
  }
  return p;
}

bool LoadOnce() {
  if (g_loaded) return true;
  const std::string err = LoadGl(&g_gl);
  if (!err.empty()) {
    Log("soft_draw: off, GL %s", err.c_str());
    return false;
  }
  g_loaded = true;
  return true;
}

bool SetUp() {
  if (g_prog) return true;
  if (g_off) return false;
  g_off = true;
  if (!LoadOnce() || !EngineProgram(0)) return false;  // the engine runs without shaders
  const unsigned p = Link(kStripVs, kStripFs);
  if (!p) return false;
  g_prog = p;
  g_u_target = g_gl.GetUniformLocation(p, "u_target");
  g_u_occ = g_gl.GetUniformLocation(p, "u_occ");
  g_u_occ_on = g_gl.GetUniformLocation(p, "u_occ_on");
  g_u_owner = g_gl.GetUniformLocation(p, "u_owner");
  g_u_walls = g_gl.GetUniformLocation(p, "u_walls");
  g_u_wall_bits = g_gl.GetUniformLocation(p, "u_wall_bits");
  g_off = false;
  return true;
}

int g_u_walls_puff = -1, g_u_wall_bits_puff = -1, g_u_occ_puff = -1, g_u_occ_on_puff = -1, g_u_owner_puff = -1;
WallMask g_wall_puff, g_wall_seg, g_wall_burst;
unsigned g_prog_burst = 0;
bool g_off_burst = false;
struct BurstUniforms {
  int target, occ, occ_on, owner, walls, wall_bits, a, b, c, t, hot, glow, deep;
} g_ub;

bool SetUpPuff() {
  if (g_prog_puff) return true;
  if (g_off_puff) return false;
  g_off_puff = true;
  if (!LoadOnce() || !EngineProgram(0)) return false;
  const unsigned p = Link(kVsPuff, kFsPuff);
  if (!p) return false;
  g_prog_puff = p;
  g_u_target_puff = g_gl.GetUniformLocation(p, "u_target");
  g_u_walls_puff = g_gl.GetUniformLocation(p, "u_walls");
  g_u_wall_bits_puff = g_gl.GetUniformLocation(p, "u_wall_bits");
  g_u_occ_puff = g_gl.GetUniformLocation(p, "u_occ");
  g_u_occ_on_puff = g_gl.GetUniformLocation(p, "u_occ_on");
  g_u_owner_puff = g_gl.GetUniformLocation(p, "u_owner");
  g_off_puff = false;
  return true;
}

bool SetUpBurst() {
  if (g_prog_burst) return true;
  if (g_off_burst) return false;
  g_off_burst = true;
  if (!LoadOnce() || !EngineProgram(0)) return false;
  const unsigned p = Link(kBurstVs, kBurstFs);
  if (!p) return false;
  g_prog_burst = p;
  const auto u = [&](const char* name) { return g_gl.GetUniformLocation(p, name); };
  g_ub = {u("u_target"), u("u_occ"), u("u_occ_on"), u("u_owner"), u("u_walls"), u("u_wall_bits"), u("u_a"),
          u("u_b"),      u("u_c"),   u("u_t"),      u("u_hot"),   u("u_glow"),  u("u_deep")};
  g_off_burst = false;
  return true;
}

bool SetUpPath() {
  if (g_prog_path) return true;
  if (g_off_path) return false;
  g_off_path = true;
  if (!LoadOnce() || !EngineProgram(0)) return false;
  const unsigned p = Link(kVsPath, kFsPath), m = Link(kVsPath, kFsMark);
  if (!p || !m) return false;
  g_prog_path = p, g_prog_mark = m;
  g_u_path_target = g_gl.GetUniformLocation(p, "u_target");
  g_u_path_time = g_gl.GetUniformLocation(p, "u_time");
  g_u_mark_target = g_gl.GetUniformLocation(m, "u_target");
  g_u_mark_time = g_gl.GetUniformLocation(m, "u_time");
  g_off_path = false;
  return true;
}

bool SetUpArea() {
  if (g_prog_area) return true;
  if (g_off_area) return false;
  g_off_area = true;
  if (!LoadOnce() || !EngineProgram(0)) return false;
  const unsigned p = Link(kVsPath, kFsArea);
  if (!p) return false;
  g_prog_area = p;
  g_u_area_target = g_gl.GetUniformLocation(p, "u_target");
  g_u_area_c = g_gl.GetUniformLocation(p, "u_c[0]");
  g_u_area_n = g_gl.GetUniformLocation(p, "u_n");
  g_u_area_p = g_gl.GetUniformLocation(p, "u_p[0]");
  g_u_area_look = g_gl.GetUniformLocation(p, "u_look");
  g_off_area = false;
  return true;
}

// Saves the GL state and sets up one of the path programs; false (state put back) when there is no view.
struct PathPass {
  GlState saved;
  lighting::ViewMap vm;
  bool ok = false;
  PathPass(bool marks, float seconds) {
    EngineFlushBatch();
    if (!SetUpPath()) return;
    auto& gl = g_gl;
    SaveGlState(gl, &saved);
    const int vw = saved.viewport[2], vh = saved.viewport[3];
    float st[4], ox, oy;
    WorldMatrix(st);
    WorldPassOffset(&ox, &oy);
    if (vw <= 0 || vh <= 0 || st[0] == 0 || st[1] == 0) {
      RestoreGlState(gl, saved);
      return;
    }
    vm = lighting::MakeViewMap(vw, vh, st, ox, oy);
    for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);
    gl.ColorMask(1, 1, 1, 0);
    gl.UseProgram(marks ? g_prog_mark : g_prog_path);
    gl.Uniform2f(marks ? g_u_mark_target : g_u_path_target, float(vw), float(vh));
    gl.Uniform1f(marks ? g_u_mark_time : g_u_path_time, seconds);
    gl.Enable(kBlend);
    gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
    gl.BlendFuncSeparate(kOne, kOneMinusSrcAlpha, kOne, kOneMinusSrcAlpha);
    ok = true;
  }
  ~PathPass() {
    if (!ok) return;
    g_gl.Color4f(1, 1, 1, 1);
    RestoreGlState(g_gl, saved);
  }
};

}  // namespace

bool DrawPathRibbon(const PathPt* p, int n, float seconds) {
  if (n < 2) return true;
  if (!WorldPassArea()) return false;
  PathPass pass(false, seconds);
  if (!pass.ok) return false;
  auto& gl = g_gl;
  // each point's two sides: across the line through its neighbours
  struct Side {
    float lx, ly, rx, ry;
  };
  std::vector<Side> side(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i) {
    const PathPt &a = p[i > 0 ? i - 1 : 0], &b = p[i + 1 < n ? i + 1 : n - 1];
    const float dx = b.x - a.x, dy = b.y - a.y, len = std::max(0.001f, std::sqrt(dx * dx + dy * dy));
    const float nx = -dy / len * kPathHalf, ny = dx / len * kPathHalf;
    Side& q = side[static_cast<size_t>(i)];
    lighting::ToPhys(pass.vm, p[i].x + nx, p[i].y + ny, &q.lx, &q.ly);
    lighting::ToPhys(pass.vm, p[i].x - nx, p[i].y - ny, &q.rx, &q.ry);
  }
  gl.Begin(kQuads);
  const auto v = [&](int i, bool left) {
    const PathPt& q = p[i];
    const Side& s = side[static_cast<size_t>(i)];
    gl.Color4f(q.rgb[0], q.rgb[1], q.rgb[2], q.alpha);
    gl.TexCoord4f(left ? kPathHalf : -kPathHalf, q.s, q.broken, 0);
    gl.Vertex2f(left ? s.lx : s.rx, left ? s.ly : s.ry);
  };
  for (int i = 0; i + 1 < n; ++i) v(i, true), v(i + 1, true), v(i + 1, false), v(i, false);
  gl.End();
  return true;
}

bool DrawPathMarks(const PathMarkDraw* m, int n, float seconds) {
  if (n <= 0) return true;
  if (!WorldPassArea()) return false;
  PathPass pass(true, seconds);
  if (!pass.ok) return false;
  auto& gl = g_gl;
  gl.Begin(kQuads);
  for (int i = 0; i < n; ++i) {
    const PathMarkDraw& q = m[i];
    gl.Color4f(q.rgb[0], q.rgb[1], q.rgb[2], q.alpha);
    static const float kCorner[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    for (const auto& c : kCorner) {
      float px, py;
      lighting::ToPhys(pass.vm, q.x + c[0] * q.radius, q.y + c[1] * q.radius * 0.75f, &px, &py);
      gl.TexCoord4f(c[0], c[1], float(static_cast<int>(q.kind)), 0);
      gl.Vertex2f(px, py);
    }
  }
  gl.End();
  return true;
}

namespace {
// The whole view, each pixel told where on the ground it is.
bool DrawArea(const GroundArea& a, const float rgb[3], float alpha, bool glow, float fill, float seconds) {
  if (alpha <= 0.003f || (!a.circles && !a.triangle)) return true;
  if (!WorldPassArea()) return false;
  EngineFlushBatch();
  if (!SetUpArea()) return false;
  auto& gl = g_gl;
  GlState saved;
  SaveGlState(gl, &saved);
  const int vw = saved.viewport[2], vh = saved.viewport[3];
  float st[4], ox, oy;
  WorldMatrix(st);
  WorldPassOffset(&ox, &oy);
  if (vw <= 0 || vh <= 0 || st[0] == 0 || st[1] == 0) {
    RestoreGlState(gl, saved);
    return false;
  }
  const lighting::ViewMap vm = lighting::MakeViewMap(vw, vh, st, ox, oy);
  for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);
  gl.ColorMask(1, 1, 1, 0);
  gl.UseProgram(g_prog_area);
  gl.Uniform2f(g_u_area_target, float(vw), float(vh));
  const int n = a.triangle ? 0 : std::min(a.circles, 8);
  gl.Uniform1i(g_u_area_n, n);
  for (int i = 0; i < n; ++i) gl.Uniform3f(g_u_area_c + i, a.x[i], a.y[i], a.r[i]);
  for (int i = 0; i < 3 && a.triangle; ++i) gl.Uniform2f(g_u_area_p + i, a.px[i], a.py[i] * 4.0f / 3.0f);
  gl.Uniform4f(g_u_area_look, glow ? 1.0f : 0.0f, fill, seconds, std::fabs(vm.ax));
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  gl.BlendFuncSeparate(kOne, kOneMinusSrcAlpha, kOne, kOneMinusSrcAlpha);
  gl.Begin(kQuads);
  gl.Color4f(rgb[0], rgb[1], rgb[2], alpha);
  const float w = float(vw), h = float(vh);
  const float pts[4][2] = {{0, 0}, {w, 0}, {w, h}, {0, h}};
  for (const auto& c : pts) {
    float ax, ay;
    lighting::ToArea(vm, c[0], c[1], &ax, &ay);
    gl.TexCoord4f(ax, ay, 0, 0);
    gl.Vertex2f(c[0], c[1]);
  }
  gl.End();
  gl.Color4f(1, 1, 1, 1);
  RestoreGlState(gl, saved);
  return true;
}
}  // namespace

bool DrawAreaShade(const GroundArea& a, float dark) {
  static const float kInk[3] = {16 / 255.0f, 12 / 255.0f, 10 / 255.0f};
  return DrawArea(a, kInk, dark, false, 0, 0);
}
bool DrawAreaGlow(const GroundArea& a, const float rgb[3], float fill, float alpha, float seconds) {
  return DrawArea(a, rgb, alpha, true, fill, seconds);
}

bool DrawSoftSegments(const SoftSeg* s, int n, bool add) {
  if (n <= 0) return true;
  if (!WorldPassArea()) return false;
  EngineFlushBatch();
  if (!SetUp()) return false;
  auto& gl = g_gl;
  GlState saved;
  SaveGlState(gl, &saved);
  const int vw = saved.viewport[2], vh = saved.viewport[3];
  float st[4], ox, oy;
  WorldMatrix(st);
  WorldPassOffset(&ox, &oy);
  if (vw <= 0 || vh <= 0 || st[0] == 0 || st[1] == 0) {
    RestoreGlState(gl, saved);
    return false;
  }
  const lighting::ViewMap vm = lighting::MakeViewMap(vw, vh, st, ox, oy);
  const float px_per_area = 1.0f / std::fabs(vm.ax);
  std::vector<uint32_t> wall(size_t(n), 0);
  if (g_wall_seg.Begin(WorldPassArea(), vm, vw, vh)) {
    for (int i = 0; i < n; ++i) {
      const SoftSeg& q = s[i];
      const float r = q.half_width * 1.5f;
      if (q.walls) wall[size_t(i)] = g_wall_seg.Bits(q.feet_x, q.feet_y, std::min(q.x1, q.x2) - r, std::min(q.y1, q.y2) - r,
                                                     std::max(q.x1, q.x2) + r, std::max(q.y1, q.y2) + r);
    }
    g_wall_seg.Render(saved, vm);
  }
  for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);
  gl.ColorMask(1, 1, 1, 0);
  gl.UseProgram(g_prog);
  gl.Uniform2f(g_u_target, float(vw), float(vh));
  const bool occ = OcclusionReady() && OcclusionTex() != 0;
  gl.Uniform1i(g_u_walls, kWallTexUnit);
  gl.Uniform1i(g_u_occ, 1);
  gl.Uniform1i(g_u_occ_on, occ ? 1 : 0);
  gl.ActiveTexture(0x84C1 /*TEXTURE1*/);
  if (occ) gl.BindTexture(0x0DE1 /*TEXTURE_2D*/, OcclusionTex());
  int slot = -1;
  uint32_t bits = 0;
  const auto gate = [&](int to_slot, uint32_t to_bits) {
    float b[4];
    WallBitsVec(bits = to_bits, b);
    gl.Uniform4f(g_u_wall_bits, b[0], b[1], b[2], b[3]);
    gl.Uniform1f(g_u_owner, float(slot = to_slot));
  };
  gate(-1, 0);
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  if (add) gl.BlendFuncSeparate(kSrcAlpha, kOne, kSrcAlpha, kOne);
  else gl.BlendFuncSeparate(kSrcAlpha, kOneMinusSrcAlpha, kSrcAlpha, kOneMinusSrcAlpha);
  gl.Begin(kQuads);
  for (int i = 0; i < n; ++i) {
    const SoftSeg& q = s[i];
    if (q.alpha <= 0.003f) continue;
    float ax, ay, bx, by;
    lighting::ToPhys(vm, q.x1, q.y1, &ax, &ay);
    lighting::ToPhys(vm, q.x2, q.y2, &bx, &by);
    float dx = bx - ax, dy = by - ay;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 1e-3f) continue;
    if (q.slot != slot || wall[size_t(i)] != bits) {
      gl.End();
      gate(q.slot, wall[size_t(i)]);
      gl.Begin(kQuads);
    }
    const float hw = q.half_width * px_per_area;
    const float nx = -dy / len * hw, ny = dx / len * hw;
    // the strip runs a little past both ends so joined segments overlap without a gap
    const float ex = dx / len * hw * 0.5f, ey = dy / len * hw * 0.5f;
    gl.Color4f(float(q.bgr & 0xFF) / 255.0f, float((q.bgr >> 8) & 0xFF) / 255.0f, float((q.bgr >> 16) & 0xFF) / 255.0f,
               q.alpha);
    gl.TexCoord2f(-1, 0);
    gl.Vertex2f(ax - ex + nx, ay - ey + ny);
    gl.TexCoord2f(-1, 0);
    gl.Vertex2f(bx + ex + nx, by + ey + ny);
    gl.TexCoord2f(1, 0);
    gl.Vertex2f(bx + ex - nx, by + ey - ny);
    gl.TexCoord2f(1, 0);
    gl.Vertex2f(ax - ex - nx, ay - ey - ny);
  }
  gl.End();
  gate(-1, 0);  // the flat tints use this program too
  gl.Uniform1i(g_u_occ_on, 0);
  gl.Color4f(1, 1, 1, 1);
  RestoreGlState(gl, saved);
  return true;
}

bool DrawBursts(const Burst* b, int n) {
  if (n <= 0) return true;
  if (!WorldPassArea()) return false;
  EngineFlushBatch();
  if (!SetUpBurst()) return false;
  auto& gl = g_gl;
  GlState saved;
  SaveGlState(gl, &saved);
  const int vw = saved.viewport[2], vh = saved.viewport[3];
  float st[4], ox, oy;
  WorldMatrix(st);
  WorldPassOffset(&ox, &oy);
  if (vw <= 0 || vh <= 0 || st[0] == 0 || st[1] == 0) {
    RestoreGlState(gl, saved);
    return false;
  }
  const lighting::ViewMap vm = lighting::MakeViewMap(vw, vh, st, ox, oy);
  std::vector<uint32_t> wall(size_t(n), 0);
  if (g_wall_burst.Begin(WorldPassArea(), vm, vw, vh)) {
    for (int i = 0; i < n; ++i)
      wall[size_t(i)] = g_wall_burst.Bits(b[i].feet_x, b[i].feet_y, b[i].x - b[i].radius, b[i].y - b[i].radius, b[i].x + b[i].radius,
                                          b[i].y + b[i].radius);
    g_wall_burst.Render(saved, vm);
  }
  for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);
  gl.ColorMask(1, 1, 1, 0);
  gl.UseProgram(g_prog_burst);
  gl.Uniform2f(g_ub.target, float(vw), float(vh));
  const bool occ = OcclusionReady() && OcclusionTex() != 0;
  gl.Uniform1i(g_ub.walls, kWallTexUnit);
  gl.Uniform1i(g_ub.occ, 1);
  gl.Uniform1i(g_ub.occ_on, occ ? 1 : 0);
  gl.ActiveTexture(0x84C1 /*TEXTURE1*/);
  if (occ) gl.BindTexture(0x0DE1 /*TEXTURE_2D*/, OcclusionTex());
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  gl.BlendFuncSeparate(kOne, kOneMinusSrcAlpha, kOne, kOneMinusSrcAlpha);
  const auto v4 = [&](int u, const float* v) { gl.Uniform4f(u, v[0], v[1], v[2], v[3]); };
  const auto v3 = [&](int u, const float* v) { gl.Uniform3f(u, v[0], v[1], v[2]); };
  for (int i = 0; i < n; ++i) {
    const Burst& q = b[i];
    float bits[4];
    WallBitsVec(wall[size_t(i)], bits);
    v4(g_ub.wall_bits, bits);
    gl.Uniform1f(g_ub.owner, float(q.slot));
    v4(g_ub.a, q.a), v4(g_ub.b, q.b), v4(g_ub.c, q.c), v4(g_ub.t, q.t);
    v3(g_ub.hot, q.hot), v3(g_ub.glow, q.glow), v3(g_ub.deep, q.deep);
    gl.Begin(kQuads);
    static const float kCorner[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    for (const auto& c : kCorner) {
      float px, py;
      lighting::ToPhys(vm, q.x + c[0] * q.radius, q.y + c[1] * q.radius, &px, &py);
      gl.TexCoord2f(c[0], c[1]);
      gl.Vertex2f(px, py);
    }
    gl.End();
  }
  RestoreGlState(gl, saved);
  return true;
}

bool DrawSoftPuffs(const SoftPuff* s, int n) {
  if (n <= 0) return true;
  if (!WorldPassArea()) return false;
  EngineFlushBatch();
  if (!SetUpPuff()) return false;
  auto& gl = g_gl;
  GlState saved;
  SaveGlState(gl, &saved);
  const int vw = saved.viewport[2], vh = saved.viewport[3];
  float st[4], ox, oy;
  WorldMatrix(st);
  WorldPassOffset(&ox, &oy);
  if (vw <= 0 || vh <= 0 || st[0] == 0 || st[1] == 0) {
    RestoreGlState(gl, saved);
    return false;
  }
  const lighting::ViewMap vm = lighting::MakeViewMap(vw, vh, st, ox, oy);
  std::vector<uint32_t> wall(size_t(n), 0);
  if (g_wall_puff.Begin(WorldPassArea(), vm, vw, vh)) {
    for (int i = 0; i < n; ++i)
      wall[i] = g_wall_puff.Bits(s[i].feet_x, s[i].feet_y, s[i].x - s[i].rx, s[i].y - s[i].ry, s[i].x + s[i].rx, s[i].y + s[i].ry);
    g_wall_puff.Render(saved, vm);
  }
  for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);
  gl.ColorMask(1, 1, 1, 0);
  gl.UseProgram(g_prog_puff);
  gl.Uniform2f(g_u_target_puff, float(vw), float(vh));
  gl.Uniform1i(g_u_walls_puff, kWallTexUnit);
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  gl.BlendFuncSeparate(kSrcAlpha, kOneMinusSrcAlpha, kSrcAlpha, kOneMinusSrcAlpha);
  const bool occ = OcclusionReady() && OcclusionTex() != 0;
  gl.Uniform1i(g_u_occ_puff, 1);
  gl.Uniform1i(g_u_occ_on_puff, occ ? 1 : 0);
  if (occ) {
    gl.ActiveTexture(0x84C1 /*TEXTURE1*/);
    gl.BindTexture(0x0DE1 /*TEXTURE_2D*/, OcclusionTex());
  }
  uint32_t cur = 0;
  int slot = -1;
  gl.Uniform1f(g_u_owner_puff, -1.0f);
  gl.Uniform4f(g_u_wall_bits_puff, 0, 0, 0, 0);
  gl.Begin(kQuads);
  for (int i = 0; i < n; ++i) {
    const SoftPuff& q = s[i];
    if (q.alpha <= 0.003f || q.rx <= 0 || q.ry <= 0) continue;
    if (wall[i] != cur || q.slot != slot) {
      gl.End();
      float b[4];
      WallBitsVec(cur = wall[i], b);
      gl.Uniform1f(g_u_owner_puff, float(slot = q.slot));
      gl.Uniform4f(g_u_wall_bits_puff, b[0], b[1], b[2], b[3]);
      gl.Begin(kQuads);
    }
    float k[3];  // dust is as bright as the ground it comes from
    SceneTint(WorldPassArea(), int(q.x), int(q.y), k);
    gl.Color4f(float(q.bgr & 0xFF) / 255.0f * k[0], float((q.bgr >> 8) & 0xFF) / 255.0f * k[1],
               float((q.bgr >> 16) & 0xFF) / 255.0f * k[2], q.alpha);
    static const float kCorner[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    for (const auto& c : kCorner) {
      float px, py;
      lighting::ToPhys(vm, q.x + c[0] * q.rx, q.y + c[1] * q.ry, &px, &py);
      gl.TexCoord4f(c[0], c[1], q.seed, 0);
      gl.Vertex2f(px, py);
    }
  }
  gl.End();
  gl.Color4f(1, 1, 1, 1);
  RestoreGlState(gl, saved);
  return true;
}

namespace {
bool DrawWorldQuad(uint32_t bgr, float alpha, bool multiply) {
  if (!WorldPassArea()) return false;
  EngineFlushBatch();
  if (!SetUp()) return false;
  auto& gl = g_gl;
  GlState saved;
  SaveGlState(gl, &saved);
  const int vw = saved.viewport[2], vh = saved.viewport[3];
  if (vw <= 0 || vh <= 0) {
    RestoreGlState(gl, saved);
    return false;
  }
  for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);
  gl.ColorMask(1, 1, 1, 0);
  gl.UseProgram(g_prog);  // the strip program with t = 0 everywhere: a flat colour
  gl.Uniform2f(g_u_target, float(vw), float(vh));
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  if (multiply) gl.BlendFuncSeparate(0x0306 /*DST_COLOR*/, 1 /*ONE*/, 0, 1);  // what is there * (1 + our colour)
  else gl.BlendFuncSeparate(kSrcAlpha, kOneMinusSrcAlpha, kSrcAlpha, kOneMinusSrcAlpha);
  gl.Begin(kQuads);
  gl.Color4f(float(bgr & 0xFF) / 255.0f, float((bgr >> 8) & 0xFF) / 255.0f, float((bgr >> 16) & 0xFF) / 255.0f, alpha);
  const float w = float(vw), h = float(vh);
  const float pts[4][2] = {{0, 0}, {w, 0}, {w, h}, {0, h}};
  for (const auto& c : pts) {
    gl.TexCoord2f(0, 0);
    gl.Vertex2f(c[0], c[1]);
  }
  gl.End();
  gl.Color4f(1, 1, 1, 1);
  RestoreGlState(gl, saved);
  return true;
}
}  // namespace

bool DrawWorldTint(uint32_t bgr, float alpha) { return alpha <= 0.003f || DrawWorldQuad(bgr, alpha, false); }

bool DrawWorldBrighter(float times) {
  const float step = std::sqrt(std::min(4.0f, times)) - 1.0f;  // two passes, each at most twice as bright
  if (step <= 0.004f) return true;
  const uint32_t c = uint32_t(step * 255.0f + 0.5f);
  return DrawWorldQuad(c | c << 8 | c << 16, 1.0f, true) && DrawWorldQuad(c | c << 8 | c << 16, 1.0f, true);
}

}  // namespace pstf::engine
