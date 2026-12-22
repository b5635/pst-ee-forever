// SPDX-License-Identifier: GPL-2.0-or-later
// Wall polygons for our own particles. The engine cuts every creature and effect sprite against the area's WED wall
// polygons while it draws it (CInfinity::FXRenderClippingPolys, symbols.h kRvaWallClip): which polygons cover a sprite
// depends on its feet, so a creature behind a wall is hidden and one in front of the same wall is not. Our particles are
// not engine sprites, so blood and venom of a creature behind a wall showed on top of it. WallMask applies the same rule:
// each polygon that hides something this pass gets one bit of an RGBA8 texture (32 at most), and a particle's shader
// drops the pixels that carry a bit of a polygon in front of its feet.
#pragma once
#include <cstdint>
#include <vector>

namespace pstf::lighting { struct ViewMap; }
namespace pstf::engine {
struct GlState;

// --- pure rules (unit test) ----------------------------------------------------------------------------
struct WallPt {
  int x, y;
};
constexpr uint8_t kWallBaseline = 1;  // the first two vertices are the line on the floor it stands on
constexpr uint8_t kWallOff = 2;       // switched off (the polygons of a door in its other position)
constexpr uint8_t kWallHover = 4;     // the first two vertices are only that line, not part of the outline
// FXRenderClippingPolys' test: does the polygon cover a sprite whose feet are at (x, y)? Without a baseline always, with
// one when the feet are behind it (further up the screen). a, b = its first two vertices.
bool WallCovers(uint8_t flags, WallPt a, WallPt b, int x, int y);
// The outline as strips between two rows, none overlapping (even-odd, as CVidPoly::FillPoly fills it): x from l0 to r0 at
// y0, from l1 to r1 at y1.
struct WallStrip {
  float y0, y1, l0, r0, l1, r1;
};
std::vector<WallStrip> WallStrips(const WallPt* v, int n);
bool InStrips(const std::vector<WallStrip>& s, float x, float y);

// --- engine side: game thread, inside the world pass ----------------------------------------------------
class WallMask {
 public:
  // A new pass: no polygon has a bit. False = no walls to test (none in view, or the probe turned occlusion off).
  bool Begin(uint64_t area, const lighting::ViewMap& vm, int vw, int vh);
  // The bits of the polygons that hide something standing at (feet_x, feet_y) and drawn inside the rect (area px).
  uint32_t Bits(float feet_x, float feet_y, float x0, float y0, float x1, float y1);
  // Draws the polygons that got a bit and leaves the texture on unit 2. Call before the pass sets its own GL state:
  // the framebuffer, viewport and clear colour are put back from `saved`; program, blend and colour mask are the caller's.
  void Render(const GlState& saved, const lighting::ViewMap& vm);
  bool Used() const { return !used_.empty(); }

 private:
  std::vector<int> view_;  // the polygons in view that are switched on
  std::vector<int> used_;  // bit -> polygon
};
constexpr int kWallTexUnit = 2;
// u_wall_bits from Bits(): one byte per channel.
inline void WallBitsVec(uint32_t bits, float out[4]) {
  for (int i = 0; i < 4; ++i) out[i] = float((bits >> (8 * i)) & 0xFF);
}
void RegisterWallProbes();  // PSTF_Walls, PSTF_WallAt

}  // namespace pstf::engine

// For the particle shaders, right after their #version line: discard when WallHides().
#define PSTF_WALL_GLSL                                                                             \
  "uniform sampler2D u_walls;\n"                                                                   \
  "uniform vec4 u_wall_bits;\n"                                                                    \
  "bool WallHides() {\n"                                                                           \
  "  if (u_wall_bits == vec4(0.0)) return false;\n"                                                \
  "  ivec4 t = ivec4(texelFetch(u_walls, ivec2(gl_FragCoord.xy), 0) * 255.0 + 0.5);\n"             \
  "  return (t & ivec4(u_wall_bits + 0.5)) != ivec4(0);\n"                                         \
  "}\n"
