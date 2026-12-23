// SPDX-License-Identifier: GPL-2.0-or-later
// engine/walls.h: reads the visible area's wall polygons and draws the ones that hide particles into a bit mask.
#include "engine/walls.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "core/log.h"
#include "core/patch.h"
#include "engine/gl_world.h"
#include "engine/lua.h"
#include "engine/occlusion.h"
#include "engine/render.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"
#include "modules/dev/lua_bridge.h"
#include "modules/lighting/lighting_logic.h"

namespace pstf::engine {
namespace {

template <class T>
T R(uint64_t a) {
  return *reinterpret_cast<const volatile T*>(a);
}

constexpr unsigned kVertexShader = 0x8B31, kFragmentShader = 0x8B30, kLinkStatus = 0x8B82, kTexture0 = 0x84C0,
                   kDrawFramebuffer = 0x8CA9, kReadFramebuffer = 0x8CA8, kReadFboBinding = 0x8CAA, kColorAttach0 = 0x8CE0,
                   kFboComplete = 0x8CD5, kTex2D = 0x0DE1, kRgba8 = 0x8058, kRgba = 0x1908, kUnsignedByte = 0x1401,
                   kMinFilter = 0x2801, kMagFilter = 0x2800, kNearest = 0x2600, kColorBit = 0x4000, kQuads = 7, kOne = 1,
                   kFuncAdd = 0x8006, kBlend = 0x0BE2, kScissor = 0x0C11, kDepth = 0x0B71, kCull = 0x0B44,
                   kStencil = 0x0B90, kAlphaTest = 0x0BC0, kViewport = 0x0BA2, kPackAlign = 0x0D05;

const char* kVs = R"(#version 130
uniform vec2 u_target;
out vec4 v_col;
void main() {
  gl_Position = vec4(gl_Vertex.xy / u_target * 2.0 - 1.0, 0.0, 1.0);
  v_col = gl_Color;
}
)";
const char* kFs = R"(#version 130
in vec4 v_col;
void main() { gl_FragColor = v_col; }
)";

struct Poly {
  uint64_t flags_at;  // its flag byte: a door switches its polygons on and off
  WallPt a, b;
  int x0, y0, x1, y1;
  std::vector<WallPt> outline;
  std::vector<WallStrip> strips;  // made when it first hides something
};
struct AreaWalls {
  uint64_t wed = 0, data = 0;
  std::string name;
  std::vector<Poly> polys;
};
AreaWalls g_walls;

Gl g_gl = {};
bool g_ready = false, g_failed = false;
unsigned g_prog = 0, g_tex = 0, g_fbo = 0;
int g_u_target = -1, g_w = 0, g_h = 0;
uint64_t g_renders = 0;
int g_last_used = 0;
bool g_drawn = false;  // the texture holds the last pass that had bits

const sym::Symbol* Find(uint32_t rva) {
  for (const sym::Symbol& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

// Pointers into the loaded WED file: at any byte, so PlausiblePtr's alignment test is not for them.
bool InFile(uint64_t p) { return p > 0x10000 && p < 0x7FFFFFFF0000ull; }

bool SitesOk() {
  static const bool ok = [] {
    const sym::Symbol* s = Find(sym::kRvaWallClip);
    const bool good = s && CheckSymbol(*s);
    if (!good) Log("walls: FXRenderClippingPolys changed: particles are not hidden behind walls");
    return good;
  }();
  return ok;
}

// The area's polygons through the WED's wall groups, as the engine walks them (one group per 640x480 px of the area).
void Load(uint64_t inf, uint64_t wed, const std::string& name) {
  g_walls.polys.clear();
  const uint64_t base = R<uint64_t>(wed + sym::kOffWedData), hdr = R<uint64_t>(wed + sym::kOffWedPolyHdr),
                 groups = R<uint64_t>(wed + sym::kOffWedGroups), polys = R<uint64_t>(wed + sym::kOffWedPolys),
                 verts = R<uint64_t>(wed + sym::kOffWedVerts);
  const int w = R<int32_t>(inf + sym::kOffInfAreaW), h = R<int32_t>(inf + sym::kOffInfAreaH);
  if (!InFile(hdr) || !InFile(groups) || !InFile(polys) || !InFile(verts) || w <= 0 || h <= 0 ||
      w > 32768 || h > 32768)
    return;
  const uint64_t lookup = base + R<uint32_t>(hdr + sym::kOffWedLookup);
  const int cells = ((w + 639) / 640) * ((h + 479) / 480);
  std::vector<int> ids;
  for (int c = 0; c < cells; ++c) {
    const int first = R<uint16_t>(groups + 4ull * c), n = R<uint16_t>(groups + 4ull * c + 2);
    for (int i = 0; i < n; ++i) ids.push_back(R<uint16_t>(lookup + 2ull * (first + i)));
  }
  std::sort(ids.begin(), ids.end());
  ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
  for (int id : ids) {
    const uint64_t p = polys + uint64_t(sym::kWedPolySize) * id;
    const uint32_t first = R<uint32_t>(p), n = R<uint32_t>(p + 4);
    if (n < 3 || n > 4096) continue;
    auto at = [&](uint32_t i) {
      const uint64_t v = verts + 4ull * (first + i);
      return WallPt{R<uint16_t>(v), R<uint16_t>(v + 2)};
    };
    Poly q;
    q.flags_at = p + 8;
    q.a = at(0);
    q.b = at(1);
    q.x0 = q.y0 = 1 << 30;
    q.x1 = q.y1 = -1;
    for (uint32_t i = (R<uint8_t>(q.flags_at) & kWallHover) ? 2 : 0; i < n; ++i) {
      const WallPt v = at(i);
      q.outline.push_back(v);
      q.x0 = std::min(q.x0, v.x), q.x1 = std::max(q.x1, v.x);
      q.y0 = std::min(q.y0, v.y), q.y1 = std::max(q.y1, v.y);
    }
    if (q.outline.size() >= 3) g_walls.polys.push_back(std::move(q));
  }
  Log("walls: %s: %zu wall polygons hide particles behind them", name.c_str(), g_walls.polys.size());
}

// The visible area's polygons, read again when the engine loaded another WED (travel, the night version).
bool Update(uint64_t area) {
  if (!SitesOk() || !PlausiblePtr(area)) return false;
  const uint64_t inf = area + sym::kOffAreaInfinity, wed = R<uint64_t>(inf + sym::kOffInfWed);
  const bool loaded = PlausiblePtr(wed) && R<uint8_t>(wed + sym::kOffWedLoaded);
  const uint64_t data = loaded ? R<uint64_t>(wed + sym::kOffWedData) : 0;
  if (!InFile(data)) {
    static int logged = 0;
    if (logged++ < 5)
      Log("walls: no WED to read (area %llX, WED %llX, loaded %d, data %llX)", static_cast<unsigned long long>(area),
          static_cast<unsigned long long>(wed), loaded ? 1 : 0, static_cast<unsigned long long>(data));
    return false;
  }
  const std::string name = AreaWed(area);
  if (wed != g_walls.wed || data != g_walls.data || name != g_walls.name) {
    g_walls.wed = wed;
    g_walls.data = data;
    g_walls.name = name;
    Load(inf, wed, name);
  }
  return !g_walls.polys.empty();
}

bool SetUp() {
  if (g_ready || g_failed) return g_ready;
  g_failed = true;
  const std::string err = LoadGl(&g_gl);
  if (!err.empty()) {
    Log("walls: particles are not hidden behind walls, GL %s", err.c_str());
    return false;
  }
  const unsigned p = g_gl.CreateProgram();
  for (const auto& s : {std::pair<unsigned, const char*>{kVertexShader, kVs}, {kFragmentShader, kFs}}) {
    const unsigned id = g_gl.CreateShader(s.first);
    g_gl.ShaderSource(id, 1, &s.second, nullptr);
    g_gl.CompileShader(id);
    g_gl.AttachShader(p, id);
    g_gl.DeleteShader(id);
  }
  g_gl.LinkProgram(p);
  int ok = 0;
  g_gl.GetProgramiv(p, kLinkStatus, &ok);
  if (!ok) {
    Log("walls: particles are not hidden behind walls, the shader does not build");
    return false;
  }
  g_prog = p;
  g_u_target = g_gl.GetUniformLocation(p, "u_target");
  g_failed = false;
  return g_ready = true;
}

// Unit kWallTexUnit is active and the draw framebuffer is ours to change (the caller puts both back).
bool EnsureTarget(int w, int h) {
  if (g_tex && g_w == w && g_h == h) return true;
  auto& gl = g_gl;
  if (!g_tex) gl.GenTextures(1, &g_tex);
  if (!g_fbo) gl.GenFramebuffers(1, &g_fbo);
  gl.BindTexture(kTex2D, g_tex);
  gl.TexImage2D(kTex2D, 0, kRgba8, w, h, 0, kRgba, kUnsignedByte, nullptr);
  gl.TexParameteri(kTex2D, kMinFilter, kNearest);
  gl.TexParameteri(kTex2D, kMagFilter, kNearest);
  gl.BindFramebuffer(kDrawFramebuffer, g_fbo);
  gl.FramebufferTexture2D(kDrawFramebuffer, kColorAttach0, kTex2D, g_tex, 0);
  g_w = w;
  g_h = h;
  if (gl.CheckFramebufferStatus(kDrawFramebuffer) == kFboComplete) return true;
  Log("walls: no %dx%d mask buffer: particles are not hidden behind walls", w, h);
  g_ready = false;
  g_failed = true;
  return false;
}

}  // namespace

bool WallMask::Begin(uint64_t area, const lighting::ViewMap& vm, int vw, int vh) {
  view_.clear();
  used_.clear();
  g_last_used = 0;
  if (!OcclusionEnabled() || !SetUp() || !Update(area)) return false;
  float x0, y0, x1, y1;
  lighting::ToArea(vm, 0, 0, &x0, &y0);
  lighting::ToArea(vm, float(vw), float(vh), &x1, &y1);
  if (x0 > x1) std::swap(x0, x1);
  if (y0 > y1) std::swap(y0, y1);
  for (size_t i = 0; i < g_walls.polys.size(); ++i) {
    const Poly& p = g_walls.polys[i];
    if (p.x1 < x0 || p.x0 > x1 || p.y1 < y0 || p.y0 > y1 || (R<uint8_t>(p.flags_at) & kWallOff)) continue;
    view_.push_back(int(i));
  }
  return !view_.empty();
}

uint32_t WallMask::Bits(float feet_x, float feet_y, float x0, float y0, float x1, float y1) {
  uint32_t bits = 0;
  const int fx = int(std::floor(feet_x + 0.5f)), fy = int(std::floor(feet_y + 0.5f));
  for (int i : view_) {
    const Poly& p = g_walls.polys[i];
    if (p.x1 < x0 || p.x0 > x1 || p.y1 < y0 || p.y0 > y1) continue;
    if (!WallCovers(R<uint8_t>(p.flags_at), p.a, p.b, fx, fy)) continue;
    const int b = BitOf(i);
    if (b >= 0) bits |= 1u << b;
  }
  return bits;
}

int WallMask::BitOf(int polygon) {
  const size_t b = std::find(used_.begin(), used_.end(), polygon) - used_.begin();
  if (b < used_.size()) return int(b);
  if (b >= 32) {
    static bool logged = false;
    if (!logged) Log("walls: over 32 polygons hide particles or block light at once: the rest do not");
    logged = true;
    return -1;
  }
  used_.push_back(polygon);
  return int(b);
}

uint32_t WallMask::LightBits(float feet_x, float feet_y, float x0, float y0, float x1, float y1, float weight[32]) {
  uint32_t bits = 0;
  for (int i : view_) {
    const Poly& p = g_walls.polys[i];
    if (p.x1 < x0 || p.x0 > x1 || p.y1 < y0 || p.y0 > y1) continue;
    const float k = WallShade(R<uint8_t>(p.flags_at), p.a, p.b, p.y1, feet_x, feet_y);
    if (k <= 0.0f) continue;
    const int b = BitOf(i);
    if (b < 0) continue;
    bits |= 1u << b;
    weight[b] = k;
  }
  return bits;
}

unsigned WallMask::Texture() { return g_drawn ? g_tex : 0; }

void WallMask::Render(const GlState& saved, const lighting::ViewMap& vm) {
  if (used_.empty()) return;
  auto& gl = g_gl;
  // gl_FragCoord counts from the framebuffer's corner, so the mask has the framebuffer's pixels up to the viewport's end.
  const int w = saved.viewport[0] + saved.viewport[2], h = saved.viewport[1] + saved.viewport[3];
  gl.ActiveTexture(kTexture0 + kWallTexUnit);
  if (EnsureTarget(w, h)) {
    gl.BindTexture(kTex2D, 0);
    gl.BindFramebuffer(kDrawFramebuffer, g_fbo);
    for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);
    gl.ColorMask(1, 1, 1, 1);
    gl.ClearColor(0, 0, 0, 0);
    gl.Clear(kColorBit);
    gl.UseProgram(g_prog);
    gl.Uniform2f(g_u_target, float(saved.viewport[2]), float(saved.viewport[3]));
    gl.Enable(kBlend);  // each bit is added once per pixel (strips never overlap), so the sum is the set of bits
    gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
    gl.BlendFuncSeparate(kOne, kOne, kOne, kOne);
    gl.Begin(kQuads);
    for (size_t b = 0; b < used_.size(); ++b) {
      Poly& p = g_walls.polys[used_[b]];
      if (p.strips.empty()) p.strips = WallStrips(p.outline.data(), int(p.outline.size()));
      float c[4];
      WallBitsVec(1u << b, c);
      gl.Color4f(c[0] / 255.0f, c[1] / 255.0f, c[2] / 255.0f, c[3] / 255.0f);
      for (const WallStrip& s : p.strips) {
        const float xy[4][2] = {{s.l0, s.y0}, {s.r0, s.y0}, {s.r1, s.y1}, {s.l1, s.y1}};
        for (const auto& v : xy) {
          float px, py;
          lighting::ToPhys(vm, v[0], v[1], &px, &py);
          gl.Vertex2f(px, py);
        }
      }
    }
    gl.End();
    gl.Color4f(1, 1, 1, 1);
    ++g_renders;
    g_last_used = int(used_.size());
    g_drawn = true;
  }
  gl.BindFramebuffer(kDrawFramebuffer, unsigned(saved.draw_fbo));
  gl.ClearColor(saved.clear[0], saved.clear[1], saved.clear[2], saved.clear[3]);
  gl.BindTexture(kTex2D, g_tex);
  gl.ActiveTexture(kTexture0);
}

// --- dev probes ------------------------------------------------------------------------------------------
// PSTF_Walls() -> polygons of the area, passes that drew a mask, polygons in the last pass (0 = it needed none).
int __cdecl LuaWalls(LuaState* L) {
  Log("lua: PSTF_Walls -> %s polygons %zu masks %llu last %d", g_walls.name.c_str(), g_walls.polys.size(),
      static_cast<unsigned long long>(g_renders), g_last_used);
  LuaPushNumber(L, double(g_walls.polys.size()));
  LuaPushNumber(L, double(g_renders));
  LuaPushNumber(L, g_last_used);
  return 3;
}

// PSTF_WallAt(feet_x, feet_y, x, y) -> 1 when a wall hides the point (x, y) of something standing at the feet point (by the
// polygons), then the last mask's bits at that point as the GPU drew them (-1 = no mask, or outside the view). Area px.
int __cdecl LuaWallAt(LuaState* L) {
  const int fx = int(LuaNumberArg(L, 1, 0)), fy = int(LuaNumberArg(L, 2, 0));
  const float x = float(LuaNumberArg(L, 3, 0)), y = float(LuaNumberArg(L, 4, 0));
  int hidden = 0;
  for (Poly& p : g_walls.polys) {
    if (x < p.x0 || x > p.x1 || y < p.y0 || y > p.y1) continue;
    if (!WallCovers(R<uint8_t>(p.flags_at), p.a, p.b, fx, fy)) continue;
    if (InStrips(WallStrips(p.outline.data(), int(p.outline.size())), x + 0.5f, y + 0.5f)) hidden = 1;
  }
  double bits = -1;
  if (g_drawn && g_fbo) {
    auto& gl = g_gl;
    int vp[4], prev = 0;
    gl.GetIntegerv(kViewport, vp);
    float st[4], ox = 0, oy = 0, px, py;
    WorldTransformSnapshot(st, &ox, &oy);
    lighting::ToPhys(lighting::MakeViewMap(vp[2], vp[3], st, ox, oy), x + 0.5f, y + 0.5f, &px, &py);
    if (px >= 0 && py >= 0 && px < float(g_w) && py < float(g_h)) {
      unsigned char c[4] = {};
      gl.GetIntegerv(kReadFboBinding, &prev);
      gl.BindFramebuffer(kReadFramebuffer, g_fbo);
      gl.PixelStorei(kPackAlign, 1);
      gl.ReadPixels(int(px), int(py), 1, 1, kRgba, kUnsignedByte, c);
      gl.BindFramebuffer(kReadFramebuffer, unsigned(prev));
      bits = double(c[0] | (c[1] << 8) | (c[2] << 16) | (uint32_t(c[3]) << 24));
    }
  }
  Log("lua: PSTF_WallAt(feet %d,%d at %.0f,%.0f) -> %d, mask %.0f", fx, fy, x, y, hidden, bits);
  LuaPushNumber(L, hidden);
  LuaPushNumber(L, bits);
  return 2;
}

void RegisterWallProbes() {
  dev::AddLuaFunction("PSTF_Walls", &LuaWalls);
  dev::AddLuaFunction("PSTF_WallAt", &LuaWallAt);
}

}  // namespace pstf::engine
