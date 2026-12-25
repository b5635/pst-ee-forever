// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/ui_draw.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/log.h"
#include "engine/gl_world.h"

namespace pstf::engine {
namespace {

constexpr unsigned kTriangles = 0x0004, kBlend = 0x0BE2, kVertexShader = 0x8B31, kFragmentShader = 0x8B30,
                   kCompileStatus = 0x8B81, kLinkStatus = 0x8B82, kSrcAlpha = 0x0302, kOneMinusSrcAlpha = 0x0303,
                   kOne = 1, kFuncAdd = 0x8006, kScissor = 0x0C11, kDepth = 0x0B71, kCull = 0x0B44, kStencil = 0x0B90,
                   kAlphaTest = 0x0BC0, kTexture2D = 0x0DE1, kTexture0 = 0x84C0, kRgba = 0x1908,
                   kUnsignedByte = 0x1401, kMinFilter = 0x2801, kMagFilter = 0x2800, kLinear = 0x2601,
                   kLinearMipLinear = 0x2703, kWrapS = 0x2802, kWrapT = 0x2803, kClampToEdge = 0x812F,
                   kUnpackAlignment = 0x0CF5, kUnpackRowLength = 0x0CF2;

Gl g_gl = {};
using TexSubFn = void(__stdcall*)(unsigned, int, int, int, int, int, unsigned, unsigned, const void*);
TexSubFn g_tex_sub = nullptr;
void(__stdcall* g_gen_mipmap)(unsigned) = nullptr;
bool g_tried = false, g_ready = false, g_open = false;
unsigned g_prog = 0;
int u_target = -1, u_rect = -1, u_rad = -1, u_top = -1, u_bot = -1, u_border = -1, u_bw = -1, u_glow = -1,
    u_glw = -1, u_shadow = -1, u_sha = -1, u_grain = -1, u_alpha = -1, u_mode = -1, u_split = -1, u_t0 = -1,
    u_t1 = -1, u_uv0 = -1, u_uv1 = -1, u_rep = -1;
struct Tex {
  unsigned id = 0;
  int w = 0, h = 0;
} g_tex[8];
GlState g_saved;
float g_sx = 1, g_sy = 1;
int g_vx = 0, g_vy = 0, g_vw = 0, g_vh = 0;
uint64_t g_shapes = 0, g_frames = 0, g_failed = 0;
std::string g_why = "not drawn yet";

const char* kVs = R"(#version 130
uniform vec2 u_target;
out vec2 v_t;
void main() {
  gl_Position = vec4(gl_Vertex.x / u_target.x * 2.0 - 1.0, 1.0 - gl_Vertex.y / u_target.y * 2.0, 0.0, 1.0);
  v_t = gl_MultiTexCoord0.xy;
}
)";
// Everything in window px (gl_FragCoord): the rounded box's signed distance d (< 0 inside) gives the edge, the
// border band, the inner glow and the shadow outside; the fill is a gradient or a picture.
const char* kFs = R"(#version 130
uniform vec4 u_rect;     // x0, y0 (bottom left), w, h
uniform float u_rad, u_bw, u_glw, u_shadow, u_sha, u_grain, u_alpha, u_split;
uniform vec4 u_top, u_bot, u_border, u_glow;
uniform int u_mode;      // 0 colour, 1 picture, 2 two pictures split at u_split, 3 an atlas piece (u_uv0, u_rep)
uniform vec2 u_rep;      // mode 3: repeats across the quad (mirrored)
in vec2 v_t;
uniform sampler2D u_t0, u_t1;
uniform vec4 u_uv0, u_uv1;
float hash(vec2 q) { return fract(sin(dot(q, vec2(12.9898, 78.233))) * 43758.5453); }
float vnoise(vec2 q) {
  vec2 i = floor(q), f = fract(q);
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
float box(vec2 p, vec2 b, float r) {
  vec2 q = abs(p) - b + r;
  return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}
void main() {
  if (u_mode == 3) {
    vec2 f = mod(v_t * u_rep, 2.0);
    f = mix(f, 2.0 - f, step(1.0, f));
    vec4 c = texture(u_t0, mix(u_uv0.xy, u_uv0.zw, f)) * u_top;
    gl_FragColor = vec4(c.rgb, c.a * u_alpha);
    return;
  }
  vec2 hsz = u_rect.zw * 0.5;  // not `half`: a reserved word, strict compilers refuse the shader (gl_caps.h)
  vec2 p = gl_FragCoord.xy - (u_rect.xy + hsz);
  float d = box(p, hsz, min(u_rad, min(hsz.x, hsz.y)));
  float inside = clamp(0.5 - d, 0.0, 1.0);
  vec2 t = clamp((gl_FragCoord.xy - u_rect.xy) / u_rect.zw, 0.0, 1.0);
  vec4 col;
  if (u_mode == 0) {
    col = mix(u_bot, u_top, t.y);
  } else {
    vec2 uv = vec2(t.x, 1.0 - t.y);
    col = texture(u_t0, mix(u_uv0.xy, u_uv0.zw, uv));
    if (u_mode == 2 && t.x > u_split) col = texture(u_t1, mix(u_uv1.xy, u_uv1.zw, uv));
  }
  if (u_grain > 0.0) {
    float n = vnoise(gl_FragCoord.xy * 0.35) * 0.6 + hash(floor(gl_FragCoord.xy)) * 0.4;
    col.rgb *= 1.0 + (n - 0.5) * u_grain;
  }
  if (u_glw > 0.0) {
    float g = clamp(1.0 + d / u_glw, 0.0, 1.0);
    col.rgb = mix(col.rgb, u_glow.rgb, g * g * u_glow.a);
  }
  if (u_bw > 0.0) {
    float b = clamp(d + u_bw + 0.5, 0.0, 1.0);
    col.rgb = mix(col.rgb, u_border.rgb, b * u_border.a);
    col.a = max(col.a, b * u_border.a);
  }
  col.a *= inside;
  float sh = 0.0;
  if (u_shadow > 0.0 && d > -1.0) {
    float k = 1.0 - clamp(d / u_shadow, 0.0, 1.0);
    sh = u_sha * k * k;
  }
  float a = col.a + sh * (1.0 - col.a);
  vec3 rgb = a > 0.0 ? col.rgb * col.a / a : vec3(0.0);
  gl_FragColor = vec4(rgb, a * u_alpha);
}
)";

unsigned Compile(unsigned type, const char* src) {
  const unsigned s = g_gl.CreateShader(type);
  g_gl.ShaderSource(s, 1, &src, nullptr);
  g_gl.CompileShader(s);
  int ok = 0;
  g_gl.GetShaderiv(s, kCompileStatus, &ok);
  if (!ok) {
    char buf[1024] = {};
    g_gl.GetShaderInfoLog(s, sizeof buf - 1, nullptr, buf);
    Log("ui draw: shader failed: %s", buf);
    g_gl.DeleteShader(s);
    return 0;
  }
  return s;
}

bool SetUp() {
  if (g_ready) return true;
  if (g_tried) return false;
  g_tried = true;
  if (!GlWorldAvailable()) {
    g_why = "GL symbols differ";
    return false;
  }
  const std::string err = LoadGl(&g_gl);
  if (!err.empty()) {
    g_why = "GL " + err;
    return false;
  }
  if (!EngineProgram(0)) {
    g_why = "engine runs without shaders";
    return false;
  }
  if (HMODULE gl = GetModuleHandleW(L"opengl32.dll")) {
    g_tex_sub = reinterpret_cast<TexSubFn>(GetProcAddress(gl, "glTexSubImage2D"));
    if (auto wgl = reinterpret_cast<PROC(WINAPI*)(LPCSTR)>(GetProcAddress(gl, "wglGetProcAddress")))
      g_gen_mipmap = reinterpret_cast<void(__stdcall*)(unsigned)>(wgl("glGenerateMipmap"));
  }
  const unsigned v = Compile(kVertexShader, kVs), f = Compile(kFragmentShader, kFs);
  if (!v || !f) {
    g_why = "shader compile";
    return false;
  }
  const unsigned p = g_gl.CreateProgram();
  g_gl.AttachShader(p, v);
  g_gl.AttachShader(p, f);
  g_gl.LinkProgram(p);
  g_gl.DeleteShader(v);
  g_gl.DeleteShader(f);
  int ok = 0;
  g_gl.GetProgramiv(p, kLinkStatus, &ok);
  if (!ok) {
    g_why = "program link";
    return false;
  }
  g_prog = p;
  auto U = [p](const char* n) { return g_gl.GetUniformLocation(p, n); };
  u_target = U("u_target"), u_rect = U("u_rect"), u_rad = U("u_rad"), u_top = U("u_top"), u_bot = U("u_bot");
  u_border = U("u_border"), u_bw = U("u_bw"), u_glow = U("u_glow"), u_glw = U("u_glw"), u_shadow = U("u_shadow");
  u_sha = U("u_sha"), u_grain = U("u_grain"), u_alpha = U("u_alpha"), u_mode = U("u_mode"), u_split = U("u_split");
  u_t0 = U("u_t0"), u_t1 = U("u_t1"), u_uv0 = U("u_uv0"), u_uv1 = U("u_uv1"), u_rep = U("u_rep");
  g_ready = true;
  Log("ui draw: GL program ready (mipmaps %s)", g_gen_mipmap ? "on" : "off");
  return true;
}

void Color(int loc, uint32_t c) {
  g_gl.Uniform4f(loc, float((c >> 16) & 255) / 255.0f, float((c >> 8) & 255) / 255.0f, float(c & 255) / 255.0f,
                 float(c >> 24) / 255.0f);
}

// The part of a picture that covers a box of aspect `aspect` (w/h), centred: u0 v0 u1 v1.
void Cover(int slot, float aspect, float uv[4]) {
  uv[0] = 0, uv[1] = 0, uv[2] = 1, uv[3] = 1;
  if (slot < 0 || slot >= 8 || g_tex[slot].w <= 0 || g_tex[slot].h <= 0 || aspect <= 0) return;
  const float pa = float(g_tex[slot].w) / float(g_tex[slot].h);
  if (pa > aspect) {
    const float k = aspect / pa;
    uv[0] = 0.5f - k / 2, uv[2] = 0.5f + k / 2;
  } else {
    const float k = pa / aspect;
    uv[1] = 0.5f - k / 2, uv[3] = 0.5f + k / 2;
  }
}

}  // namespace

bool UiTexture(int slot, const uint8_t* rgba, int w, int h, bool mipmaps) {
  if (slot < 0 || slot >= 8 || !rgba || w <= 0 || h <= 0 || !SetUp()) return false;
  GlState saved;
  if (!g_open) SaveGlState(g_gl, &saved);
  Tex& t = g_tex[slot];
  g_gl.ActiveTexture(kTexture0);
  if (!t.id) g_gl.GenTextures(1, &t.id);
  g_gl.BindTexture(kTexture2D, t.id);
  g_gl.PixelStorei(kUnpackAlignment, 4);
  g_gl.PixelStorei(kUnpackRowLength, 0);
  if (t.w == w && t.h == h && g_tex_sub) {
    g_tex_sub(kTexture2D, 0, 0, 0, w, h, kRgba, kUnsignedByte, rgba);
  } else {
    g_gl.TexImage2D(kTexture2D, 0, kRgba, w, h, 0, kRgba, kUnsignedByte, rgba);
    g_gl.TexParameteri(kTexture2D, kWrapS, kClampToEdge);
    g_gl.TexParameteri(kTexture2D, kWrapT, kClampToEdge);
    g_gl.TexParameteri(kTexture2D, kMagFilter, kLinear);
    g_gl.TexParameteri(kTexture2D, kMinFilter, g_gen_mipmap && mipmaps ? kLinearMipLinear : kLinear);
    t.w = w, t.h = h;
  }
  if (g_gen_mipmap && mipmaps) g_gen_mipmap(kTexture2D);
  if (!g_open) RestoreGlState(g_gl, saved);
  return true;
}

void UiTextureSize(int slot, int* w, int* h) {
  *w = slot >= 0 && slot < 8 ? g_tex[slot].w : 0;
  *h = slot >= 0 && slot < 8 ? g_tex[slot].h : 0;
}

bool UiDrawBegin(float ui_w, float ui_h) {
  if (g_open) return true;
  if (!SetUp() || ui_w <= 0 || ui_h <= 0) {
    if (g_failed++ == 0) Log("ui draw: not drawn (%s)", g_why.c_str());
    return false;
  }
  EngineFlushBatch();  // the menu's items so far go under ours
  SaveGlState(g_gl, &g_saved);
  g_vx = g_saved.viewport[0], g_vy = g_saved.viewport[1], g_vw = g_saved.viewport[2], g_vh = g_saved.viewport[3];
  if (g_vw <= 0 || g_vh <= 0) {
    RestoreGlState(g_gl, g_saved);
    ++g_failed;
    g_why = "no viewport";
    return false;
  }
  g_sx = float(g_vw) / ui_w, g_sy = float(g_vh) / ui_h;
  for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest}) g_gl.Disable(cap);
  g_gl.ColorMask(1, 1, 1, 0);
  g_gl.UseProgram(g_prog);
  g_gl.Uniform2f(u_target, float(g_vw), float(g_vh));
  g_gl.Uniform1i(u_t0, 0);
  g_gl.Uniform1i(u_t1, 1);
  g_gl.Enable(kBlend);
  g_gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  g_gl.BlendFuncSeparate(kSrcAlpha, kOneMinusSrcAlpha, kOne, kOneMinusSrcAlpha);
  g_open = true;
  ++g_frames;
  g_why = "ok";
  return true;
}

void UiDraw(const UiShape& s) {
  if (!g_open || s.w <= 0 || s.h <= 0) return;
  const float k = 0.5f * (g_sx + g_sy);
  const float x = s.x * g_sx, y = s.y * g_sy, w = s.w * g_sx, h = s.h * g_sy;  // viewport px, y down
  const float pad = s.shadow * k + 1.5f;
  g_gl.Uniform4f(u_rect, float(g_vx) + x, float(g_vy) + float(g_vh) - (y + h), w, h);
  g_gl.Uniform1f(u_rad, s.radius * k);
  Color(u_top, s.top);
  Color(u_bot, s.bottom);
  Color(u_border, s.border);
  g_gl.Uniform1f(u_bw, s.border_w * k);
  Color(u_glow, s.glow);
  g_gl.Uniform1f(u_glw, s.glow_w * k);
  g_gl.Uniform1f(u_shadow, s.shadow * k);
  g_gl.Uniform1f(u_sha, s.shadow_a);
  g_gl.Uniform1f(u_grain, s.grain);
  g_gl.Uniform1f(u_alpha, s.alpha);
  const bool pic = s.tex >= 0 && s.tex < 8 && g_tex[s.tex].id;
  const bool two = pic && s.tex2 >= 0 && s.tex2 < 8 && g_tex[s.tex2].id && s.split >= 0;
  g_gl.Uniform1i(u_mode, two ? 2 : (pic ? 1 : 0));
  g_gl.Uniform1f(u_split, s.split);
  if (pic) {
    float uv[4];
    Cover(s.tex, w / h, uv);
    g_gl.Uniform4f(u_uv0, uv[0], uv[1], uv[2], uv[3]);
    g_gl.ActiveTexture(kTexture0);
    g_gl.BindTexture(kTexture2D, g_tex[s.tex].id);
    if (two) {
      Cover(s.tex2, w / h, uv);
      g_gl.Uniform4f(u_uv1, uv[0], uv[1], uv[2], uv[3]);
      g_gl.ActiveTexture(kTexture0 + 1);
      g_gl.BindTexture(kTexture2D, g_tex[s.tex2].id);
      g_gl.ActiveTexture(kTexture0);
    }
  }
  const float x0 = x - pad, y0 = y - pad, x1 = x + w + pad, y1 = y + h + pad;
  g_gl.Begin(kTriangles);
  const float quad[12] = {x0, y0, x1, y0, x1, y1, x0, y0, x1, y1, x0, y1};
  for (int i = 0; i < 12; i += 2) g_gl.Vertex2f(quad[i], quad[i + 1]);
  g_gl.End();
  ++g_shapes;
}

void UiDrawSprite(const UiSprite& s) {
  if (!g_open || s.w <= 0 || s.h <= 0 || s.slot < 0 || s.slot >= 8 || !g_tex[s.slot].id) return;
  const Tex& t = g_tex[s.slot];
  g_gl.Uniform1i(u_mode, 3);
  Color(u_top, s.tint);
  g_gl.Uniform1f(u_alpha, 1.0f);
  g_gl.ActiveTexture(kTexture0);
  g_gl.BindTexture(kTexture2D, t.id);
  // insets in UI px, shrunk when the box is smaller than both corners
  float l = s.l * s.k, r = s.r * s.k, tp = s.t * s.k, b = s.b * s.k;
  if (l + r > s.w) { const float q = s.w / (l + r); l *= q, r *= q; }
  if (tp + b > s.h) { const float q = s.h / (tp + b); tp *= q, b *= q; }
  const float dx[4] = {s.x, s.x + l, s.x + s.w - r, s.x + s.w}, dy[4] = {s.y, s.y + tp, s.y + s.h - b, s.y + s.h};
  const float ax[4] = {s.sx, s.sx + s.l, s.sx + s.sw - s.r, s.sx + s.sw}, ay[4] = {s.sy, s.sy + s.t, s.sy + s.sh - s.b, s.sy + s.sh};
  for (int j = 0; j < 3; ++j)
    for (int i = 0; i < 3; ++i) {
      const float w = dx[i + 1] - dx[i], h = dy[j + 1] - dy[j], aw = ax[i + 1] - ax[i], ah = ay[j + 1] - ay[j];
      if (w <= 0.01f || h <= 0.01f || aw <= 0 || ah <= 0) continue;
      // half a texel in from the piece's edges: no bleeding from the next piece
      g_gl.Uniform4f(u_uv0, (ax[i] + 0.5f) / t.w, (ay[j] + 0.5f) / t.h, (ax[i + 1] - 0.5f) / t.w, (ay[j + 1] - 0.5f) / t.h);
      const float rx = (i == 1 && s.tile) ? std::max(1.0f, w / (aw * s.k)) : 1.0f;
      const float ry = (j == 1 && s.tile) ? std::max(1.0f, h / (ah * s.k)) : 1.0f;
      g_gl.Uniform2f(u_rep, std::round(rx), std::round(ry));
      const float x0 = dx[i] * g_sx, x1 = dx[i + 1] * g_sx, y0 = dy[j] * g_sy, y1 = dy[j + 1] * g_sy;
      g_gl.Begin(kTriangles);
      const float v[6][4] = {{x0, y0, 0, 0}, {x1, y0, 1, 0}, {x1, y1, 1, 1}, {x0, y0, 0, 0}, {x1, y1, 1, 1}, {x0, y1, 0, 1}};
      for (const auto& p : v) {
        g_gl.TexCoord2f(p[2], p[3]);
        g_gl.Vertex2f(p[0], p[1]);
      }
      g_gl.End();
      ++g_shapes;
    }
}

void UiDrawEnd() {
  if (!g_open) return;
  g_gl.Color4f(1, 1, 1, 1);
  RestoreGlState(g_gl, g_saved);
  g_open = false;
}

std::string UiDrawStats() {
  char b[160];
  std::snprintf(b, sizeof b, "%llu %llu %llu %s", static_cast<unsigned long long>(g_shapes),
                static_cast<unsigned long long>(g_frames), static_cast<unsigned long long>(g_failed), g_why.c_str());
  return b;
}

}  // namespace pstf::engine
