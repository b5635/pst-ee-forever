// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/atmosphere/particles.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <utility>

#include "core/log.h"
#include "core/perf.h"
#include "engine/gl_world.h"
#include "engine/lua.h"
#include "modules/atmosphere/particles_glsl.h"
#include "modules/dev/lua_bridge.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::atmosphere {
namespace {

constexpr unsigned kTex2D = 0x0DE1, kTexture0 = 0x84C0, kFramebuffer = 0x8D40, kRgba = 0x1908, kUByte = 0x1401, kBlend = 0x0BE2, kOne = 1,
                   kOneMinusSrcAlpha = 0x0303, kFuncAdd = 0x8006, kQuads = 7, kVertexShader = 0x8B31, kFragmentShader = 0x8B30,
                   kCompileStatus = 0x8B81, kLinkStatus = 0x8B82;
constexpr int kMost = 1600;  // quads a frame

ParticleTable g_table;
AreaMotes g_motes;
std::string g_wed;
std::vector<PaintedFire> g_painted;

unsigned g_prog = 0;
bool g_failed = false;
struct Uni {
  int height, info, air, map, origin, size, texel, have, shown;
} g_u;

int g_specks = 0, g_embers = 0, g_fires = 0, g_frames = 0;
double g_cost_ms = -1;
bool g_cost_req = false;

bool SetUp(const engine::Gl& gl) {
  if (g_prog || g_failed) return g_prog != 0;
  perf::Scope timed("particles GL set-up (shader)");
  g_failed = true;
  const unsigned p = gl.CreateProgram();
  char text[1024] = {};
  int ok = 0;
  for (const auto& s : {std::pair<unsigned, const char*>{kVertexShader, kSpeckVs}, {kFragmentShader, kSpeckFs}}) {
    const unsigned id = gl.CreateShader(s.first);
    gl.ShaderSource(id, 1, &s.second, nullptr);
    gl.CompileShader(id);
    gl.GetShaderiv(id, kCompileStatus, &ok);
    if (!ok) {
      gl.GetShaderInfoLog(id, sizeof text - 1, nullptr, text);
      Log("particles: shader: %s", text);
    }
    gl.AttachShader(p, id);
    gl.DeleteShader(id);
  }
  gl.LinkProgram(p);
  gl.GetProgramiv(p, kLinkStatus, &ok);
  if (!ok) {
    gl.GetProgramInfoLog(p, sizeof text - 1, nullptr, text);
    Log("particles: off, the program does not link: %s", text);
    return false;
  }
  auto u = [&](const char* n) { return gl.GetUniformLocation(p, n); };
  g_u = {u("u_height"), u("u_info"), u("u_airLight"), u("u_map"), u("u_vpOrigin"), u("u_vpSize"), u("u_texel"), u("u_have"), u("u_shown")};
  g_prog = p;
  g_failed = false;
  return true;
}

struct View {
  float x0, y0, x1, y1, px;  // area px; px = of one screen pixel
};

bool Put(const engine::Gl& gl, const View& v, Speck s, float fade) {
  if (!s.on) return false;
  float a = s.alpha * fade;
  AtLeastAPixel(v.px, &s.size, &a);
  const float r = s.size * 3.0f, len = std::sqrt(s.dx * s.dx + s.dy * s.dy);
  // along = the way it flies, across = to the side of it
  const float ux = len > 0.01f ? s.dx / len : 1, uy = len > 0.01f ? s.dy / len : 0, l = r + len;
  if (s.x + l < v.x0 || s.x - l > v.x1 || s.y + l < v.y0 || s.y - l > v.y1) return false;
  gl.Color4f(s.color.r, s.color.g, s.color.b, a);
  for (const auto& c : {std::pair<float, float>{-1.0f, -1.0f}, {1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 1.0f}}) {
    gl.TexCoord4f(c.first, c.second, s.foot, s.glow);
    gl.Vertex2f(s.x + ux * l * c.first - uy * r * c.second, s.y + uy * l * c.first + ux * r * c.second);
  }
  return true;
}

// PSTF_Particles() -> specks and embers drawn in the last frame, fires in view, CPU + GPU ms of a frame after the last call,
// "dust:0.50;ash:0.25;" of this area.
int __cdecl LuaParticles(engine::LuaState* L) {
  std::string kinds;
  char t[40];
  for (int k = 0; k < kMotes; ++k)
    if (g_motes.amount[k] > 0) {
      std::snprintf(t, sizeof t, "%s:%.2f;", MoteName(Mote(k)), g_motes.amount[k]);
      kinds += t;
    }
  engine::LuaPushNumber(L, g_specks);
  engine::LuaPushNumber(L, g_embers);
  engine::LuaPushNumber(L, g_fires);
  engine::LuaPushNumber(L, g_cost_ms);
  engine::LuaPushString(L, kinds.c_str());
  Log("lua: PSTF_Particles -> %s: %d specks, %d embers over %d fires, %.3f ms, %s", g_wed.c_str(), g_specks, g_embers, g_fires, g_cost_ms, kinds.c_str());
  g_cost_req = true;
  return 5;
}

}  // namespace

void InstallParticles() {
  std::ifstream f(plat::Local(std::string(DataDir()) + "\\assets\\lighting\\particles.tsv"), std::ios::binary);
  if (f) g_table = ParseParticles(std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()));
  dev::AddLuaFunction("PSTF_Particles", &LuaParticles);
  Log("particles: %zu areas and %zu painted fires in particles.tsv", g_table.areas.size(), g_table.fires.size());
}

void ResetParticleCounts() { g_specks = g_embers = g_fires = 0; }

void EnterParticles(const std::string& wed, uint16_t area_type) {
  bool own = false;
  g_wed = wed;
  g_motes = MotesFor(g_table, wed, area_type, &own);
  g_painted.clear();
  for (const PaintedFire& f : g_table.fires)
    if (wed == f.wed) g_painted.push_back(f);
  std::string kinds;
  for (int k = 0; k < kMotes; ++k)
    if (g_motes.amount[k] > 0) kinds += std::string(" ") + MoteName(Mote(k)) + " " + std::to_string(int(g_motes.amount[k] * 100 + 0.5f)) + " %";
  Log("particles: %s:%s, %zu painted fires%s", wed.c_str(), kinds.empty() ? " none" : kinds.c_str(), g_painted.size(),
      own ? "" : " (not in particles.tsv: by the area's type)");
}

void DrawParticles(const engine::Gl& gl, const RainScene& s, const Air& air, const std::vector<Fire>& burning) {
  const float fade = FarFade(std::fabs(s.vm.ax));
  if (air.particles <= 0 || s.shown <= 0 || fade <= 0) return;
  engine::GlState saved;
  engine::SaveGlState(gl, &saved);
  if (!SetUp(gl)) {
    engine::RestoreGlState(gl, saved);
    return;
  }
  uint8_t one[4];
  const bool cost = g_cost_req;
  if (cost) gl.ReadPixels(s.vx, s.vy, 1, 1, kRgba, kUByte, one);  // waits for the card
  const double t0 = plat::NowMs();

  View v;
  lighting::ToArea(s.vm, 0, float(s.vh), &v.x0, &v.y0);
  lighting::ToArea(s.vm, float(s.vw), 0, &v.x1, &v.y1);
  if (v.y0 > v.y1) std::swap(v.y0, v.y1);
  v.px = std::fabs(s.vm.ax);

  gl.BindFramebuffer(kFramebuffer, s.draw_fbo);
  gl.Viewport(s.vx, s.vy, s.vw, s.vh);
  auto bind = [&](int unit, unsigned tex) {
    gl.ActiveTexture(kTexture0 + unit);
    gl.BindTexture(kTex2D, tex);
  };
  bind(1, s.height_tex), bind(2, s.info_tex), bind(3, s.air_tex);
  gl.ActiveTexture(kTexture0);
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  gl.BlendFuncSeparate(kOne, kOneMinusSrcAlpha, 0, 1);  // the picture keeps its alpha
  gl.UseProgram(g_prog);
  gl.Uniform1i(g_u.height, 1), gl.Uniform1i(g_u.info, 2), gl.Uniform1i(g_u.air, 3);
  gl.Uniform4f(g_u.map, s.vm.ax, s.vm.ay, s.vm.bx, s.vm.by);
  gl.Uniform2f(g_u.origin, float(s.vx), float(s.vy));
  gl.Uniform2f(g_u.size, float(s.vw), float(s.vh));
  gl.Uniform1f(g_u.texel, float(s.height && s.height->texel > 0 ? s.height->texel : 2));
  gl.Uniform2f(g_u.have, s.height_tex ? 1.0f : 0.0f, s.info_tex ? 1.0f : 0.0f);
  gl.Uniform1f(g_u.shown, s.shown);

  gl.Begin(kQuads);
  // The fires first: when there is too much of everything, they stay.
  auto fire = [&](const Fire& f) {
    if (f.x + f.width + 60 < v.x0 || f.x - f.width - 60 > v.x1 || f.y + f.width < v.y0 || f.y - 220 > v.y1) return;
    ++g_fires;
    for (int k = 0, n = EmberCount(f, air.particles); k < n && g_embers < kMost / 2; ++k) g_embers += Put(gl, v, EmberAt(f, k, air.time), fade);
  };
  for (const Fire& f : burning) fire(f);
  for (const PaintedFire& p : g_painted) {
    // painted on whatever the height map has there: just in front of it
    const float high = s.height && !s.height->empty() ? lighting::HeightAt(*s.height, p.x, p.y) : 0.0f;
    fire({p.x, p.y, p.y + std::min(high, 400.0f) + 14.0f + p.width * 0.3f, p.width, p.power});
  }
  for (int k = 0; k < kMotes; ++k) {
    const Mote kind = Mote(k);
    float amount = std::min(4.0f, g_motes.amount[k] * air.particles);
    if (kind != Mote::Wisps && kind != Mote::Spores) amount *= 1.0f - 0.85f * std::max(0.0f, std::min(1.0f, air.rain));  // the rain washes it down
    const float cell = MoteCell(kind), reach = MoteReach(kind);
    for (int layer = 0; amount > 0; ++layer, amount -= 1.0f)
      for (int cy = int(std::floor((v.y0 - reach) / cell)); cy * cell < v.y1 + reach; ++cy)
        for (int cx = int(std::floor((v.x0 - reach) / cell)); cx * cell < v.x1 + reach && g_specks + g_embers < kMost; ++cx)
          g_specks += Put(gl, v, SpeckAt(kind, cx, cy, layer, air.time, amount), fade);
  }
  gl.End();
  gl.Color4f(1, 1, 1, 1);

  if (cost) {
    gl.ReadPixels(s.vx, s.vy, 1, 1, kRgba, kUByte, one);
    g_cost_ms = plat::NowMs() - t0;
    g_cost_req = false;
  }
  if (++g_frames == 1) Log("particles: first frame: %d specks, %d embers over %d fires, GL error %X", g_specks, g_embers, g_fires, gl.GetError());
  engine::RestoreGlState(gl, saved);
}

}  // namespace pstf::atmosphere
