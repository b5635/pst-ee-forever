// SPDX-License-Identifier: GPL-2.0-or-later
// Off-screen picture of the gore module's particles, drawn with its own shaders (gore_shader.h) and its own
// logic (gore_logic.*), without the game: a few hits on a fleshy creature and on a skeleton, stopped while
// the last spray is still in the air. Linux with an X server (Xvfb is enough, Mesa's software GL):
//   g++ -std=c++17 -O1 -Isrc tools/gore_preview/gore_preview.cpp src/modules/gore/gore_logic.cpp -ldl -lX11 \
//       -o build/gore_preview
//   xvfb-run -s "-screen 0 1280x1024x24" build/gore_preview OUT.ppm [scale] [floor.rgb] [hits|drips|fight] [seed] [severity]
// OUT.ppm: hits / drips = two panels side by side, each 480x300 px: hits = flesh | bone, drips = two badly hurt people
// bleeding (4 drops a second, as gore_module.cpp UpdateDrips: from 25..60 % of a 70 px body) for 6 s. fight = one 960x600
// picture of the floor after a short fight, three blows struck about the same way (with a severity: one
// blow of it): judge the floor by this one, it holds everything that lands. scale = screen px per area px (default 2.15: the world on a 2560x1440 screen). As in the
// game, only the size of a particle grows by particle_scale (1.5), never how far it flies: a preview that scaled both
// threw the far stains out of the picture, and nobody saw them before the game did. floor.rgb: raw RGB of the
// picture's size drawn first (else a flat dark floor). tools/gore_preview/compare.py makes the before / after page.
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <dlfcn.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

#include "modules/gore/gore_logic.h"
#include "modules/gore/gore_shader.h"

using namespace pstf::gore;

namespace {
constexpr int kPanelW = 480, kPanelH = 300, kW = kPanelW * 2;
int kH = kPanelH;  // 600 in a fight
constexpr float kParticleScale = 1.5f;  // [gore] particle_scale
constexpr unsigned kQuads = 7, kBlend = 0x0BE2, kSrcAlpha = 0x0302, kOneMinusSrcAlpha = 0x0303, kVertex = 0x8B31,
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
  void (*Uniform4f)(int, float, float, float, float);
} gl;

template <class F>
bool Load(void* lib, F* f, const char* name) {
  void* p = dlsym(lib, name);
  if (!p && gl.GetProc) p = gl.GetProc(reinterpret_cast<const unsigned char*>(name));
  *f = reinterpret_cast<F>(p);
  if (!p) std::fprintf(stderr, "gore_preview: no %s\n", name);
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
    std::fprintf(stderr, "gore_preview: shader failed: %s\n", buf);
    return 0;
  }
  return s;
}

// The two scenes: hits from three sides a moment apart (the last one still flying), and a few drips.
void Scene(Particles* ps, Material mat, float cx, float cy) {
  struct Blow {
    float at, dir;
    int severity;
    bool crit;
  };
  const Blow blows[] = {{0.0f, 0.2f, 2, false}, {0.7f, 2.6f, 3, false}, {1.3f, 5.5f, 2, true}, {1.62f, 0.9f, 3, false}};
  const float stop = 1.75f, dt = 1.0f / 60.0f;
  size_t next = 0;
  for (float t = 0; t < stop; t += dt) {
    while (next < sizeof blows / sizeof *blows && blows[next].at <= t) {
      HitEvent e;
      e.x = cx;
      e.y = cy;
      e.height = mat == Material::Bone ? 38.0f : 45.0f;
      e.mat = mat;
      e.severity = blows[next].severity;
      e.crit = blows[next].crit;
      e.dir = blows[next].dir;
      ps->Hit(e);
      ++next;
    }
    if (Bleeds(mat) && int(t / dt) % 25 == 0) ps->Drip(cx + 4.0f, cy, 30.0f);
    ps->Simulate(dt);
  }
}

// Drips only: someone at about 15 % HP (DripRate 4/s) standing still for 6 s, stopped with drops in the air.
void DripScene(Particles* ps, float cx, float cy) {
  DripClock clock;
  const float dt = 1.0f / 60.0f;
  for (float t = 0; t < 6.0f; t += dt) {
    for (int n = clock.Step(1, 4.0f, dt); n > 0; --n) ps->Drip(cx, cy, 70.0f * ps->rng.Range(0.25f, 0.6f));
    ps->Simulate(dt);
  }
}

// The floor after a fight: three blows on one creature, all struck about the same way (down and to the left), settled.
void FightScene(Particles* ps, float cx, float cy, int severity) {
  const float dt = 1.0f / 60.0f;
  for (int i = 0; i < (severity >= 0 ? 1 : 3); ++i) {
    HitEvent e;
    e.x = cx + float(i) * 4.0f;
    e.y = cy;
    e.severity = severity >= 0 ? severity : i == 1 ? 3 : 2;
    e.dir = DirectionAngle(i == 2 ? 2 : 3);
    ps->Hit(e);
    for (int k = 0; k < 90; ++k) ps->Simulate(dt);
  }
}

void DrawPass(const Particles& ps, bool floor, float ox, float scale, float ax, float ay, int u_form) {
  for (int form = 0; form <= int(Form::Shard); ++form) {
    gl.Uniform1i(u_form, form);
    gl.Begin(kQuads);
    for (const Particle& q : ps.p) {
      if (IsDecal(q.kind) != floor || IsAdditive(q.kind)) continue;
      const Shape s = ShapeOf(q);
      if (int(s.form) != form || s.a <= 0.003f) continue;
      // as the game: viewport y up, the area y down, so the turn flips (gore_module.cpp Draw)
      const float x = ox + (s.x - ax) * scale, y = kH - (s.y - ay) * scale;
      const float rx = s.rx * scale * kParticleScale, ry = s.ry * scale * kParticleScale, turn = -s.angle, par = ShapeParam(s.stretch, s.seed);
      gl.Color4f(s.r, s.g, s.b, std::fmin(1.0f, s.a));
      gl.TexCoord4f(-1, -1, turn, par);
      gl.Vertex2f(x - rx, y - ry);
      gl.TexCoord4f(1, -1, turn, par);
      gl.Vertex2f(x + rx, y - ry);
      gl.TexCoord4f(1, 1, turn, par);
      gl.Vertex2f(x + rx, y + ry);
      gl.TexCoord4f(-1, 1, turn, par);
      gl.Vertex2f(x - rx, y + ry);
    }
    gl.End();
  }
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: gore_preview OUT.ppm [scale] [floor.rgb]\n");
    return 2;
  }
  const float scale = argc > 2 ? float(std::atof(argv[2])) : 2.15f;
  const bool fight = argc > 4 && std::strcmp(argv[4], "fight") == 0;
  const unsigned seed = argc > 5 ? unsigned(std::atoi(argv[5])) : 0u;
  if (fight) kH = 600;
  void* lib = dlopen("libGL.so.1", RTLD_NOW);
  if (!lib) return std::fprintf(stderr, "gore_preview: no libGL.so.1\n"), 1;
  gl.GetProc = reinterpret_cast<void* (*)(const unsigned char*)>(dlsym(lib, "glXGetProcAddressARB"));
  bool ok = Load(lib, &gl.ChooseVisual, "glXChooseVisual") & Load(lib, &gl.CreateContext, "glXCreateContext") &
            Load(lib, &gl.MakeCurrent, "glXMakeCurrent");
  Display* dpy = XOpenDisplay(nullptr);
  if (!ok || !dpy) return std::fprintf(stderr, "gore_preview: no X display / GLX\n"), 1;
  int attrs[] = {kGlxRgba, kGlxRed, 8, kGlxGreen, 8, kGlxBlue, 8, kGlxDouble, 0};
  XVisualInfo* vi = gl.ChooseVisual(dpy, DefaultScreen(dpy), attrs);
  if (!vi) return std::fprintf(stderr, "gore_preview: no visual\n"), 1;
  XSetWindowAttributes swa{};
  swa.colormap = XCreateColormap(dpy, RootWindow(dpy, vi->screen), vi->visual, AllocNone);
  const Window win = XCreateWindow(dpy, RootWindow(dpy, vi->screen), 0, 0, kW, kH, 0, vi->depth, InputOutput,
                                   vi->visual, CWColormap, &swa);
  XMapWindow(dpy, win);
  XSync(dpy, False);
  void* ctx = gl.CreateContext(dpy, vi, nullptr, 1);
  if (!ctx || !gl.MakeCurrent(dpy, win, ctx)) return std::fprintf(stderr, "gore_preview: no context\n"), 1;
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
  L(Uniform2f, "glUniform2f"); L(Uniform4f, "glUniform4f");
#undef L
  if (!ok) return 1;

  gl.Viewport(0, 0, kW, kH);
  gl.ClearColor(0.11f, 0.095f, 0.08f, 1);
  gl.Clear(kColorBuffer);
  if (argc > 3) {  // the floor
    std::ifstream f(argv[3], std::ios::binary);
    std::vector<unsigned char> px(size_t(kW) * kH * 3);
    if (f.read(reinterpret_cast<char*>(px.data()), std::streamsize(px.size()))) {
      gl.MatrixMode(kProjection);
      gl.LoadIdentity();
      gl.Ortho(0, kW, 0, kH, -1, 1);
      gl.MatrixMode(kModelView);
      gl.LoadIdentity();
      gl.RasterPos2f(0, 0);
      gl.DrawPixels(kW, kH, kRgb, kUByte, px.data());
    }
  }
  const unsigned v = Compile(kVertex, kGoreVs), fs = Compile(kFragment, kGoreFs);
  if (!v || !fs) return 1;
  const unsigned prog = gl.CreateProgram();
  gl.AttachShader(prog, v);
  gl.AttachShader(prog, fs);
  gl.LinkProgram(prog);
  int linked = 0;
  gl.GetProgramiv(prog, kLink, &linked);
  if (!linked) return std::fprintf(stderr, "gore_preview: link failed\n"), 1;
  gl.UseProgram(prog);
  gl.Uniform2f(gl.GetUniformLocation(prog, "u_target"), float(kW), float(kH));
  gl.Uniform4f(gl.GetUniformLocation(prog, "u_wall_bits"), 0, 0, 0, 0);
  gl.Uniform1i(gl.GetUniformLocation(prog, "u_occ_on"), 0);
  gl.Uniform1f(gl.GetUniformLocation(prog, "u_owner"), -1);
  const int u_form = gl.GetUniformLocation(prog, "u_form");
  gl.Enable(kBlend);
  gl.BlendFunc(kSrcAlpha, kOneMinusSrcAlpha);

  const float aw = kPanelW / scale, ah = kPanelH / scale;  // area px in a panel
  const bool drips = argc > 4 && std::strcmp(argv[4], "drips") == 0;
  const Material mats[] = {Material::Flesh, drips ? Material::Flesh : Material::Bone};
  for (int i = 0; i < (fight ? 1 : 2); ++i) {
    Particles ps;
    ps.rng.s = (0x2545F491u + unsigned(i)) ^ (seed * 0x9E3779B9u);
    if (fight) FightScene(&ps, float(kW) / scale * 0.74f, float(kH) / scale * 0.36f, argc > 6 ? std::atoi(argv[6]) : -1);
    else if (drips) DripScene(&ps, aw * 0.5f, ah * 0.62f);
    else Scene(&ps, mats[i], aw * 0.5f, ah * 0.62f);
    for (bool floor : {true, false}) DrawPass(ps, floor, float(i * kPanelW), scale, 0, 0, u_form);
    int counts[9] = {};
    for (const Particle& q : ps.p) ++counts[int(q.kind)];
    std::fprintf(stderr, "gore_preview: %s: %d drops, %d stains, %d chips, %d debris, %d dust\n", MaterialName(mats[i]),
                 counts[int(Kind::Blood)], counts[int(Kind::Stain)], counts[int(Kind::Chip)],
                 counts[int(Kind::Debris)], counts[int(Kind::Dust)]);
  }
  gl.Finish();
  std::vector<unsigned char> out(size_t(kW) * kH * 3);
  gl.ReadPixels(0, 0, kW, kH, kRgb, kUByte, out.data());
  std::ofstream o(argv[1], std::ios::binary);
  o << "P6\n" << kW << " " << kH << "\n255\n";
  for (int y = kH - 1; y >= 0; --y) o.write(reinterpret_cast<const char*>(&out[size_t(y) * kW * 3]), kW * 3);
  return o ? 0 : 1;
}
