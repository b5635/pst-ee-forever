// SPDX-License-Identifier: GPL-2.0-or-later
// Off-screen picture of the weapon actions' hit effects, drawn with the mod's own shaders and logic (engine/burst_shader.h,
// modules/tbc/strike_fx.h; Lacerate and Rend: modules/gore; Flare and Fire Blast: modules/statusfx, without its bent air), without the game. One row for each action, a column for each moment after the hit; the dummy is a
// stand-in of a person's height, struck from the left. Linux with an X server (Xvfb is enough, Mesa's software GL):
//   g++ -std=c++17 -O1 -Isrc tools/strike_preview/strike_preview.cpp src/modules/gore/gore_logic.cpp \
//       src/modules/statusfx/statusfx_logic.cpp -ldl -lX11 -lz -o build/strike_preview
//   xvfb-run -s "-screen 0 1280x1024x24" build/strike_preview OUT.ppm [scale] [first] [rows] [bleeds] [angle]
// Fear (statusfx Fx::Fear / Fx::FearOld) instead, one picture every STEP ms from START ms on, 8 to a row:
//   ... build/strike_preview OUT.ppm fear|fearold [scale] [START] [STEP] [rows] [BACK.ppm]
// BACK.ppm = a square picture drawn in every cell in place of the dummy (a creature's feet at 50 %, 80 % of it); its size is the cell's.
// scale = screen px per area px (default 1.6). first, rows: which actions (0 = Cleave). bleeds 0: Lacerate, Rend, Flare and Fire Blast
// as they look when those modules show nothing. angle = the blow's, radians, y down (0 = from the left). Run it in the repository (it reads data/*_atlas.bin).
#include <dlfcn.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "engine/burst_shader.h"
#include "modules/gore/gore_logic.h"
#include "modules/gore/gore_shader.h"
#include "modules/statusfx/statusfx_logic.h"
#include "modules/statusfx/statusfx_shaders.h"
#include "modules/tbc/strike_fx.h"

#include <zlib.h>

#include <X11/Xlib.h>  // after ours: it has macros named None and False
#include <X11/Xutil.h>

using namespace pstf;

namespace {
constexpr float kMoments[] = {25, 70, 130, 210, 320, 450, 650, 900};  // ms after the hit
constexpr int kCols = sizeof kMoments / sizeof *kMoments;
int kCell = 200, kW = kCols * kCell;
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
  void (*GenTextures)(int, unsigned*);
  void (*BindTexture)(unsigned, unsigned);
  void (*TexParameteri)(unsigned, unsigned, int);
  void (*TexImage2D)(unsigned, int, int, int, int, int, unsigned, unsigned, const void*);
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
// data/*_atlas.bin: a header, then zlib RGBA8.
unsigned Atlas(const char* path, size_t header, int w, int h) {
  std::ifstream f(path, std::ios::binary);
  const std::vector<unsigned char> in((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  std::vector<unsigned char> px(size_t(w) * h * 4);
  uLongf n = uLongf(px.size());
  if (in.size() <= header || uncompress(px.data(), &n, in.data() + header, uLong(in.size() - header)) != Z_OK) {
    std::fprintf(stderr, "strike_preview: can't read %s\n", path);
    return 0;
  }
  unsigned tex = 0;
  gl.GenTextures(1, &tex);
  gl.BindTexture(0x0DE1, tex);
  gl.TexParameteri(0x0DE1, 0x2800, 0x2601);
  gl.TexParameteri(0x0DE1, 0x2801, 0x2601);
  gl.TexImage2D(0x0DE1, 0, 0x1908, w, h, 0, 0x1908, kUByte, px.data());
  return tex;
}
// gore_module.cpp Draw: fx, fy = the feet on the picture (y up).
void DrawBlood(unsigned prog, const gore::Particles& ps, float fx, float fy, float scale) {
  gl.UseProgram(prog);
  gl.BlendFunc(kSrcAlpha, kOneMinusSrcAlpha);
  for (int pass = 0; pass < 2; ++pass)
    for (int form = 0; form <= int(gore::Form::Shard); ++form) {
      gl.Uniform1i(gl.GetUniformLocation(prog, "u_form"), form);
      gl.Begin(kQuads);
      for (const gore::Particle& q : ps.p) {
        if (gore::IsDecal(q.kind) != (pass == 0)) continue;
        const gore::Shape s = gore::ShapeOf(q);
        if (int(s.form) != form || s.a <= 0.003f) continue;
        const float x = fx + s.x * scale, y = fy - s.y * scale, rx = s.rx * scale * 1.5f, ry = s.ry * scale * 1.5f;
        const float par = gore::ShapeParam(s.stretch, s.seed);
        gl.Color4f(s.r, s.g, s.b, std::min(1.0f, s.a));
        static const float kCorner[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
        for (const auto& c : kCorner) gl.TexCoord4f(c[0], c[1], -s.angle, par), gl.Vertex2f(x + c[0] * rx, y + c[1] * ry);
      }
      gl.End();
    }
}
// statusfx_module.cpp Draw
void DrawFire(unsigned sprite, unsigned strip, unsigned small, unsigned big, const statusfx::System& sys, float fx, float fy, float scale) {
  using namespace statusfx;
  std::vector<Quad> quads;
  Anchor a;
  a.head_px = 70;
  sys.Draw(1, a, &quads);
  for (const Quad& q : quads) {
    const bool st = q.strip != kNoStrip;
    const unsigned prog = st ? strip : sprite;
    gl.UseProgram(prog);
    gl.BindTexture(0x0DE1, st ? big : small);
    if (st) gl.Uniform1i(gl.GetUniformLocation(prog, "u_mono"), q.mono ? 1 : 0);
    if (st) gl.BlendFunc(kOne, kOneMinusSrcAlpha);
    else gl.BlendFunc(kSrcAlpha, q.additive ? kOne : kOneMinusSrcAlpha);
    const auto put = [&](float u0, float v0, float u1, float v1) {
      const float c = std::cos(q.rot), s = std::sin(q.rot), hw = q.w * 0.5f, hh = q.h * 0.5f;
      const float cx[4] = {-hw, hw, hw, -hw}, cy[4] = {-hh, -hh, hh, hh}, tu[4] = {u0, u1, u1, u0}, tv[4] = {v0, v0, v1, v1};
      for (int i = 0; i < 4; ++i) {
        gl.TexCoord4f(tu[i], tv[i], 0, 0);
        gl.Vertex2f(fx + (q.x + cx[i] * c - cy[i] * s) * scale, fy - (q.y + cx[i] * s + cy[i] * c) * scale);
      }
    };
    gl.Begin(kQuads);
    if (!st) {
      const float cw = 1.0f / kAtlasCols, ch = 1.0f / kAtlasRows, u0 = float(q.cell % kAtlasCols) * cw, v0 = float(q.cell / kAtlasCols) * ch;
      gl.Color4f(q.r, q.g, q.b, q.a);
      put(u0, v0, u0 + cw, v0 + ch);
    } else {
      const StripDef& s = kStrips[q.strip];
      const int f0 = std::clamp(int(q.frame), 0, s.n - 1);
      for (int k = 0; k < 2; ++k) {
        const float al = q.a * (k ? q.frame - float(f0) : 1 - q.frame + float(f0));
        const int f = (f0 + k) % s.n;
        const float x0 = float(s.x + (f % s.cols) * s.w), y0 = float(s.y + (f / s.cols) * s.h);
        gl.Color4f(q.r * al, q.g * al, q.b * al, al);
        put((x0 + 0.5f) / kVfxW, (y0 + 0.5f) / kVfxH, (x0 + float(s.w) - 0.5f) / kVfxW, (y0 + float(s.h) - 0.5f) / kVfxH);
      }
    }
    gl.End();
  }
}
void DrawDummy(unsigned strip, float fx, float fy, float scale) {
  gl.UseProgram(strip);
  gl.BlendFunc(kSrcAlpha, kOneMinusSrcAlpha);
  gl.Begin(kQuads);  // legs, body, arms, head
  const auto limb = [&](float x1, float y1, float x2, float y2, float w, float g) {
    gl.Color4f(g, g * 0.95f, g * 0.88f, 1);
    for (int k = 0; k < 3; ++k) Strip(fx + x1 * scale, fy + y1 * scale, fx + x2 * scale, fy + y2 * scale, w * scale);
  };
  limb(-6, 1, -3, 30, 4, 0.20f), limb(7, 1, 3, 30, 4, 0.22f), limb(-9, 52, -13, 30, 3, 0.22f), limb(9, 52, 14, 31, 3, 0.24f);
  limb(0, 28, 0, 54, 10, 0.26f), limb(0, 62, 0, 66, 6, 0.30f);
  gl.End();
}
}  // namespace

// The fear sheet's cell picture, bottom row first (as glDrawPixels takes it); the cells get its size.
bool ReadBack(const char* path, std::vector<unsigned char>* back) {
  std::ifstream f(path, std::ios::binary);
  std::string magic;
  int w = 0, h = 0, top = 0;
  f >> magic >> w >> h >> top;
  f.get();
  if (magic != "P6" || w < 16 || w > 512 || h != w || top != 255)
    return std::fprintf(stderr, "strike_preview: %s is not a square P6 picture\n", path), false;
  const std::ptrdiff_t line = std::ptrdiff_t(w) * 3;
  back->resize(size_t(line) * size_t(h));
  for (int y = h - 1; y >= 0; --y) f.read(reinterpret_cast<char*>(back->data() + y * line), line);
  kCell = w, kW = kCols * w;
  return bool(f);
}

// The fear effect over time (usage at the top).
int FearSheet(int argc, char** argv, const std::vector<unsigned char>& back, unsigned sprite, unsigned flame, unsigned small, unsigned big,
              unsigned limbs) {
  const float scale = argc > 3 ? float(std::atof(argv[3])) : 1.6f;
  const int start = argc > 4 ? std::atoi(argv[4]) : 300, step = argc > 5 ? std::max(1, std::atoi(argv[5])) : 400;
  statusfx::System sys;
  sys.rng.s = 77u;
  sys.Start(std::string(argv[2]) == "fearold" ? statusfx::Fx::FearOld : statusfx::Fx::Fear, 1);
  int now = 0;
  for (int k = 0; k < kH / kCell * kCols; ++k) {
    for (; now < start + k * step; now += 5) sys.Update(0.005f);
    const int x0 = kCell * (k % kCols), y0 = kH - kCell * (k / kCols + 1);
    if (back.empty()) DrawDummy(limbs, float(x0) + kCell * 0.5f, float(y0) + kCell * 0.2f, scale);
    else {
      gl.UseProgram(0);
      gl.RasterPos2f(float(x0) * 2 / kW - 1, float(y0) * 2 / float(kH) - 1);
      gl.DrawPixels(kCell, kCell, kRgb, kUByte, back.data());
    }
    DrawFire(sprite, flame, small, big, sys, float(x0) + kCell * 0.5f, float(y0) + kCell * 0.2f, scale);
  }
  return 0;
}

int main(int argc, char** argv) {
  if (argc < 2) return std::fprintf(stderr, "usage: strike_preview OUT.ppm [scale] [first] [rows] [bleeds] [angle]\n"), 2;
  const bool fear = argc > 2 && std::string(argv[2]).rfind("fear", 0) == 0;
  const int all = int(std::size(tbc::kStrikeLooks));
  const float scale = argc > 2 ? float(std::atof(argv[2])) : 1.6f;
  const int first = argc > 3 ? std::clamp(std::atoi(argv[3]), 0, all - 1) : 0;
  const int rows = std::clamp(argc > 4 ? std::atoi(argv[4]) : all, 1, all - first);
  const bool bleeds = argc <= 5 || std::atoi(argv[5]) != 0;
  const float blow = argc > 6 ? float(std::atof(argv[6])) : 0.0f;
  std::vector<unsigned char> back;
  if (fear && argc > 7 && !ReadBack(argv[7], &back)) return 1;
  kH = (fear ? std::clamp(argc > 6 ? std::atoi(argv[6]) : 1, 1, 8) : rows) * kCell;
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
  L(GenTextures, "glGenTextures"); L(BindTexture, "glBindTexture"); L(TexParameteri, "glTexParameteri"); L(TexImage2D, "glTexImage2D");
#undef L
  if (!ok) return 1;


  gl.Viewport(0, 0, kW, kH);
  gl.ClearColor(0.13f, 0.115f, 0.10f, 1);
  gl.Clear(kColorBuffer);
  const unsigned strip = Link(engine::kStripVs, engine::kStripFs), burst = Link(engine::kBurstVs, engine::kBurstFs);
  const unsigned blood = Link(gore::kGoreVs, gore::kGoreFs), sprite = Link(statusfx::kSpriteVs, statusfx::kSpriteFs);
  const unsigned flame = Link(statusfx::kSpriteVs, statusfx::kFsStrip);
  const unsigned small = Atlas("data/statusfx_atlas.bin", 12, statusfx::kAtlasCell * statusfx::kAtlasCols, statusfx::kAtlasCell * statusfx::kAtlasRows);
  const unsigned big = Atlas("data/vfx_atlas.bin", 8, statusfx::kVfxW, statusfx::kVfxH);
  if (!strip || !burst || !blood || !sprite || !flame || !small || !big) return 1;
  const auto u = [&](const char* name) { return gl.GetUniformLocation(burst, name); };
  gl.Enable(kBlend);
  if (fear && FearSheet(argc, argv, back, sprite, flame, small, big, strip)) return 1;
  for (int row = 0; row < rows && !fear; ++row) {
    const tbc::StrikeLook& l = tbc::kStrikeLooks[first + row];
    const bool elsewhere = l.by != tbc::StrikeBy::Burst && bleeds;
    const tbc::StrikeTone& tone = *l.tone;
    for (int col = 0; col < kCols; ++col) {
      const float ms = kMoments[col], fx = kCell * (col + 0.5f), fy = kH - kCell * float(row) - kCell * 0.80f;  // feet, y up
      DrawDummy(strip, fx, fy, scale);
      const uint32_t seed = 77u + uint32_t(first + row) * 131u;
      const float size = tbc::StrikeScale(70), cy = fy + tbc::StrikeLift(70) * scale, r = l.radius * size * scale, angle = blow;
      if (elsewhere && l.by == tbc::StrikeBy::Blood) {
        gore::Particles ps;
        ps.rng.s = seed;
        gore::HitEvent e;
        e.dir = angle < 0 ? angle + 6.2831853f : angle;
        ps.Tear(e, tbc::StrikeCuts(l));
        for (float t = 0; t < ms; t += 5) ps.Simulate(0.005f);
        DrawBlood(blood, ps, fx, fy, scale);
      } else if (elsewhere) {
        statusfx::System sys;
        sys.rng.s = seed;
        const bool blast = l.act == tbc::WeaponAct::FireBlast;
        sys.Start(blast ? statusfx::Fx::Blast : statusfx::Fx::Flare, 1, blast ? 1.5f : 1.0f);
        for (float t = 0; t < ms; t += 5) sys.Update(0.005f);
        DrawFire(sprite, flame, small, big, sys, fx, fy, scale);
      }
      if (elsewhere) continue;
      if (const double at = tbc::BurstMs(l, ms); at >= 0 && at < l.ms) {
        gl.UseProgram(burst);
        gl.BlendFunc(kOne, kOneMinusSrcAlpha);
        const tbc::StrikeBurst s = tbc::BurstOf(l, at, seed, angle);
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
      std::vector<tbc::Glow> sparks;
      tbc::StrikeSparks(l, tone, seed, ms, 0, 0, angle, size, &sparks);
      // Nordom's bolt on its way, from 80 px off; in the game the burst waits until it lands
      if (const tbc::BoltLook* b = tbc::BoltLookOf(l.act)) tbc::BoltFlight(*b, ms, -80 * std::cos(angle), -80 * std::sin(angle), 0, 0, &sparks);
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
