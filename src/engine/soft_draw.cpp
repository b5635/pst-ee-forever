// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/soft_draw.h"

#include <cmath>
#include <string>

#include "core/log.h"
#include "engine/gl_world.h"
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
int g_u_target = -1;

const char* kVs = R"(#version 130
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
const char* kFs = R"(#version 130
in float v_t;
in vec4 v_col;
void main() {
  float a = 1.0 - v_t * v_t;
  gl_FragColor = vec4(v_col.rgb, v_col.a * a * a);
}
)";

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
const char* kFsPuff = R"(#version 130
in vec4 v_uv;
in vec4 v_col;
float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float noise(vec2 p) {
  vec2 i = floor(p), f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
}
void main() {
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
  const unsigned p = Link(kVs, kFs);
  if (!p) return false;
  g_prog = p;
  g_u_target = g_gl.GetUniformLocation(p, "u_target");
  g_off = false;
  return true;
}

bool SetUpPuff() {
  if (g_prog_puff) return true;
  if (g_off_puff) return false;
  g_off_puff = true;
  if (!LoadOnce() || !EngineProgram(0)) return false;
  const unsigned p = Link(kVsPuff, kFsPuff);
  if (!p) return false;
  g_prog_puff = p;
  g_u_target_puff = g_gl.GetUniformLocation(p, "u_target");
  g_off_puff = false;
  return true;
}

}  // namespace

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
  for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);
  gl.ColorMask(1, 1, 1, 0);
  gl.UseProgram(g_prog);
  gl.Uniform2f(g_u_target, float(vw), float(vh));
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
  gl.Color4f(1, 1, 1, 1);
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
  for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);
  gl.ColorMask(1, 1, 1, 0);
  gl.UseProgram(g_prog_puff);
  gl.Uniform2f(g_u_target_puff, float(vw), float(vh));
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  gl.BlendFuncSeparate(kSrcAlpha, kOneMinusSrcAlpha, kSrcAlpha, kOneMinusSrcAlpha);
  gl.Begin(kQuads);
  for (int i = 0; i < n; ++i) {
    const SoftPuff& q = s[i];
    if (q.alpha <= 0.003f || q.rx <= 0 || q.ry <= 0) continue;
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
