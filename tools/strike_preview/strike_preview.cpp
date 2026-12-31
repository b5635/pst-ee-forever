// SPDX-License-Identifier: GPL-2.0-or-later
// Off-screen picture of the weapon actions' hit effects, drawn with the mod's own shaders (engine/burst_shader.h) and logic
// (modules/tbc/strike_fx.h), without the game. One row for each action, a column for each moment after the hit; the dummy is a
// stand-in of a person's height, struck from the left. Linux with an X server (Xvfb is enough, Mesa's software GL):
//   g++ -std=c++17 -O1 -Isrc tools/strike_preview/strike_preview.cpp -ldl -lX11 -o build/strike_preview
//   xvfb-run -s "-screen 0 1280x1024x24" build/strike_preview OUT.ppm [scale] [first] [rows] [bleeds] [angle]
// scale = screen px per area px (default 1.6). first, rows: which actions (0 = Cleave). bleeds 0: Lacerate and Rend on a body
// without blood. angle = the blow's, radians, y down (0 = from the left). The drops of blood themselves are the gore module's (tools/gore_preview).
#include <dlfcn.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <vector>

#include "engine/burst_shader.h"
#include "modules/tbc/strike_fx.h"

#include <X11/Xlib.h>  // after ours: it has macros named None and False
#include <X11/Xutil.h>

using namespace pstf;

namespace {
constexpr float kMoments[] = {25, 70, 130, 210, 320, 450};  // ms after the hit
constexpr int kCols = sizeof kMoments / sizeof *kMoments, kCell = 200, kW = kCols * kCell;
int kH = kCell;
constexpr unsigned kQuads = 7, kBlend = 0x0BE2, kOne = 1, kSrcAlpha = 0x0302, kOneMinusSrcAlpha = 0x0303, kVertex = 0x8B31,
                   kFragment = 0x8B30, kCompile = 0x8B81, kLink = 0x8B82, kRgb = 0x1907, kUByte = 0x1401,
                   kColorBuffer = 0x4000, kProjection = 0x1701, kModelView = 0x1700;
constexpr int kGlxRgba = 4, kGlxDouble = 5, kGlxRed = 8, kGlxGreen = 9, kGlxBlue = 10, kGlxAlpha = 11;

struct Gl {
  void* (*GetProc)(const unsigned char*);
  XVisualInfo* (*ChooseVisual)(Display*, int, int*);
  void* (*CreateContext)(Display*, XVisualInfo*, void*, int);
  int (*MakeCurrent)(Display*, unsigned long, void*);
  void (*Viewport)(int, int, int, int);
  void (*ClearColor)(float, float, float, float);
  void (*Clear)(unsigned);
  void (*Enable)(unsigned);
  void (*BlendFunc)(unsigned, unsigned);
  void (*Begin)(unsigned);
  void (*End)();
  void (*Color4f)(float, float, float, float);
  void (*TexCoord4f)(float, float, float, float);
  void (*Vertex2f)(float, float);
  void (*DrawPixels)(int, int, unsigned, unsigned, const void*);
  void (*RasterPos2f)(float, float);
  void (*MatrixMode)(unsigned);
  void (*LoadIdentity)();
  void (*Ortho)(double, double, double, double, double, double);
  void (*ReadPixels)(int, int, int, int, unsigned, unsigned, void*);
  void (*Finish)();
  unsigned (*CreateShader)(unsigned);
  void (*ShaderSource)(unsigned, int, const char* const*, const int*);
  void (*CompileShader)(unsigned);
  void (*GetShaderiv)(unsigned, unsigned, int*);
  void (*GetShaderInfoLog)(unsigned, int, int*, char*);
  unsigned (*CreateProgram)();
  void (*AttachShader)(unsigned, unsigned);
  void (*LinkProgram)(unsigned);
  void (*GetProgramiv)(unsigned, unsigned, int*);
  void (*UseProgram)(unsigned);
  int (*GetUniformLocation)(unsigned, const char*);
  void (*Uniform1i)(int, int);
  void (*Uniform1f)(int, float);
  void (*Uniform2f)(int, float, float);
  void (*Uniform3f)(int, float, float, float);
  void (*Uniform4f)(int, float, float, float, float);
} gl;

template <class F>
bool Load(void* lib, F* f, const char* name) {
  void* p = dlsym(lib, name);
  if (!p && gl.GetProc) p = gl.GetProc(reinterpret_cast<const unsigned char*>(name));
  *f = reinterpret_cast<F>(p);
  if (!p) std::fprintf(stderr, "strike_preview: no %s\n", name);
  return p != nullptr;
}

unsigned Compile(unsigned type, const char* src) {
  const unsigned s = gl.CreateShader(type);
  gl.ShaderSource(s, 1, &src, nullptr);
  gl.CompileShader(s);
  int ok = 0;
  gl.GetShaderiv(s, kCompile, &ok);
  if (!ok) {
    char buf[2048] = {};
    gl.GetShaderInfoLog(s, sizeof buf - 1, nullptr, buf);
    std::fprintf(stderr, "strike_preview: shader failed: %s\n", buf);
    return 0;
  }
  return s;
}


unsigned Link(const char* vs, const char* fs) {
  const unsigned v = Compile(kVertex, vs), f = Compile(kFragment, fs), p = gl.CreateProgram();
  if (!v || !f) return 0;
  gl.AttachShader(p, v);
  gl.AttachShader(p, f);
  gl.LinkProgram(p);
  int linked = 0;
  gl.GetProgramiv(p, kLink, &linked);
  gl.UseProgram(p);
  gl.Uniform2f(gl.GetUniformLocation(p, "u_target"), float(kW), float(kH));
  gl.Uniform4f(gl.GetUniformLocation(p, "u_wall_bits"), 0, 0, 0, 0);
  gl.Uniform1i(gl.GetUniformLocation(p, "u_occ_on"), 0);
  gl.Uniform1f(gl.GetUniformLocation(p, "u_owner"), -1);
  return linked ? p : 0;
}
void Strip(float x1, float y1, float x2, float y2, float hw) {  // soft_draw.cpp DrawSoftSegments
  const float dx = x2 - x1, dy = y2 - y1, len = std::sqrt(dx * dx + dy * dy);
  if (len < 1e-3f) return;
  const float nx = -dy / len * hw, ny = dx / len * hw, ex = dx / len * hw * 0.5f, ey = dy / len * hw * 0.5f;
  gl.TexCoord4f(-1, 0, 0, 0), gl.Vertex2f(x1 - ex + nx, y1 - ey + ny), gl.Vertex2f(x2 + ex + nx, y2 + ey + ny);
  gl.TexCoord4f(1, 0, 0, 0), gl.Vertex2f(x2 + ex - nx, y2 + ey - ny), gl.Vertex2f(x1 - ex - nx, y1 - ey - ny);
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return std::fprintf(stderr, "usage: strike_preview OUT.ppm [scale] [first] [rows] [bleeds] [angle]\n"), 2;
  const int all = int(std::size(tbc::kStrikeLooks));
  const float scale = argc > 2 ? float(std::atof(argv[2])) : 1.6f;
  const int first = argc > 3 ? std::clamp(std::atoi(argv[3]), 0, all - 1) : 0;
  const int rows = std::clamp(argc > 4 ? std::atoi(argv[4]) : all, 1, all - first);
  const bool bleeds = argc <= 5 || std::atoi(argv[5]) != 0;
  const float blow = argc > 6 ? float(std::atof(argv[6])) : 0.0f;
  kH = rows * kCell;
  void* lib = dlopen("libGL.so.1", RTLD_NOW);
  if (!lib) return std::fprintf(stderr, "strike_preview: no libGL.so.1\n"), 1;
  gl.GetProc = reinterpret_cast<void* (*)(const unsigned char*)>(dlsym(lib, "glXGetProcAddressARB"));
  bool ok = Load(lib, &gl.ChooseVisual, "glXChooseVisual") & Load(lib, &gl.CreateContext, "glXCreateContext") &
            Load(lib, &gl.MakeCurrent, "glXMakeCurrent");
  Display* dpy = XOpenDisplay(nullptr);
  if (!ok || !dpy) return std::fprintf(stderr, "strike_preview: no X display / GLX\n"), 1;
  int attrs[] = {kGlxRgba, kGlxRed, 8, kGlxGreen, 8, kGlxBlue, 8, kGlxDouble, 0};
  XVisualInfo* vi = gl.ChooseVisual(dpy, DefaultScreen(dpy), attrs);
  if (!vi) return std::fprintf(stderr, "strike_preview: no visual\n"), 1;
  XSetWindowAttributes swa{};
  swa.colormap = XCreateColormap(dpy, RootWindow(dpy, vi->screen), vi->visual, AllocNone);
  const Window win = XCreateWindow(dpy, RootWindow(dpy, vi->screen), 0, 0, kW, kH, 0, vi->depth, InputOutput,
                                   vi->visual, CWColormap, &swa);
  XMapWindow(dpy, win);
  XSync(dpy, False);
  void* ctx = gl.CreateContext(dpy, vi, nullptr, 1);
  if (!ctx || !gl.MakeCurrent(dpy, win, ctx)) return std::fprintf(stderr, "strike_preview: no context\n"), 1;
#define L(f, n) ok &= Load(lib, &gl.f, n)
  L(Viewport, "glViewport"); L(ClearColor, "glClearColor"); L(Clear, "glClear"); L(Enable, "glEnable");
  L(BlendFunc, "glBlendFunc"); L(Begin, "glBegin"); L(End, "glEnd"); L(Color4f, "glColor4f");
  L(TexCoord4f, "glTexCoord4f"); L(Vertex2f, "glVertex2f"); L(DrawPixels, "glDrawPixels");
  L(RasterPos2f, "glRasterPos2f"); L(MatrixMode, "glMatrixMode"); L(LoadIdentity, "glLoadIdentity");
  L(Ortho, "glOrtho"); L(ReadPixels, "glReadPixels"); L(Finish, "glFinish"); L(CreateShader, "glCreateShader");
  L(ShaderSource, "glShaderSource"); L(CompileShader, "glCompileShader"); L(GetShaderiv, "glGetShaderiv");
  L(GetShaderInfoLog, "glGetShaderInfoLog"); L(CreateProgram, "glCreateProgram"); L(AttachShader, "glAttachShader");
  L(LinkProgram, "glLinkProgram"); L(GetProgramiv, "glGetProgramiv"); L(UseProgram, "glUseProgram");
  L(GetUniformLocation, "glGetUniformLocation"); L(Uniform1i, "glUniform1i"); L(Uniform1f, "glUniform1f");
  L(Uniform2f, "glUniform2f"); L(Uniform3f, "glUniform3f"); L(Uniform4f, "glUniform4f");
#undef L
  if (!ok) return 1;


  gl.Viewport(0, 0, kW, kH);
  gl.ClearColor(0.13f, 0.115f, 0.10f, 1);
  gl.Clear(kColorBuffer);
  const unsigned strip = Link(engine::kStripVs, engine::kStripFs), burst = Link(engine::kBurstVs, engine::kBurstFs);
  if (!strip || !burst) return 1;
  const auto u = [&](const char* name) { return gl.GetUniformLocation(burst, name); };
  gl.Enable(kBlend);
  for (int row = 0; row < rows; ++row) {
    const tbc::StrikeLook& l = tbc::kStrikeLooks[first + row];
    const bool ink = l.blood && bleeds;
    const tbc::StrikeTone& tone = l.blood && !bleeds ? tbc::kToneGold : *l.tone;
    for (int col = 0; col < kCols; ++col) {
      const float ms = kMoments[col], fx = kCell * (col + 0.5f), fy = kH - kCell * float(row) - kCell * 0.80f;  // feet, y up
      gl.UseProgram(strip);
      gl.BlendFunc(kSrcAlpha, kOneMinusSrcAlpha);
      gl.Begin(kQuads);  // the dummy: legs, body, arms, head
      const auto limb = [&](float x1, float y1, float x2, float y2, float w, float g) {
        gl.Color4f(g, g * 0.95f, g * 0.88f, 1);
        for (int k = 0; k < 3; ++k) Strip(fx + x1 * scale, fy + y1 * scale, fx + x2 * scale, fy + y2 * scale, w * scale);
      };
      limb(-6, 1, -3, 30, 4, 0.20f), limb(7, 1, 3, 30, 4, 0.22f), limb(-9, 52, -13, 30, 3, 0.22f), limb(9, 52, 14, 31, 3, 0.24f);
      limb(0, 28, 0, 54, 10, 0.26f), limb(0, 62, 0, 66, 6, 0.30f);
      gl.End();
      const uint32_t seed = 77u + uint32_t(first + row) * 131u;
      const float size = tbc::StrikeScale(70), cy = fy + tbc::StrikeLift(70) * scale, r = l.radius * size * scale, angle = blow;
      if (ms < l.ms) {
        gl.UseProgram(burst);
        gl.BlendFunc(kOne, kOneMinusSrcAlpha);
        const tbc::StrikeBurst s = tbc::BurstOf(l, ink, ms, seed, angle);
        const auto v4 = [&](const char* name, const float* v) { gl.Uniform4f(u(name), v[0], v[1], v[2], v[3]); };
        v4("u_a", s.a), v4("u_b", s.b), v4("u_c", s.c), v4("u_t", s.t);
        gl.Uniform3f(u("u_hot"), tone.hot[0], tone.hot[1], tone.hot[2]);
        gl.Uniform3f(u("u_glow"), tone.glow[0], tone.glow[1], tone.glow[2]);
        gl.Uniform3f(u("u_deep"), tone.deep[0], tone.deep[1], tone.deep[2]);
        gl.Begin(kQuads);
        static const float kCorner[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
        for (const auto& c : kCorner) gl.TexCoord4f(c[0], -c[1], 0, 0), gl.Vertex2f(fx + c[0] * r, cy + c[1] * r);
        gl.End();
      }
      if (ink) continue;
      std::vector<tbc::Glow> sparks;
      tbc::StrikeSparks(l, tone, seed, ms, 0, 0, angle, size, &sparks);
      gl.UseProgram(strip);
      gl.BlendFunc(kSrcAlpha, kOne);
      gl.Begin(kQuads);
      for (const tbc::Glow& q : sparks) {
        gl.Color4f(float(q.bgr & 255) / 255.0f, float((q.bgr >> 8) & 255) / 255.0f, float((q.bgr >> 16) & 255) / 255.0f, q.alpha);
        Strip(fx + q.x1 * scale, cy - q.y1 * scale, fx + q.x2 * scale, cy - q.y2 * scale, q.half_width * scale);
      }
      gl.End();
    }
  }
  gl.Finish();
  std::vector<unsigned char> px(size_t(kW) * kH * 3);
  gl.ReadPixels(0, 0, kW, kH, kRgb, kUByte, px.data());
  FILE* out = std::fopen(argv[1], "wb");
  if (!out) return std::fprintf(stderr, "strike_preview: can't write %s\n", argv[1]), 1;
  std::fprintf(out, "P6\n%d %d\n255\n", kW, kH);
  for (int y = kH - 1; y >= 0; --y) std::fwrite(&px[size_t(y) * kW * 3], 1, size_t(kW) * 3, out);
  std::fclose(out);
  return 0;
}
