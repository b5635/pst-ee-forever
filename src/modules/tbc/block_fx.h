// SPDX-License-Identifier: GPL-2.0-or-later
// The Block maneuver's look (pure, unit-tested): a shell of light round the whole creature, like a faceted bubble
// (ten flat sides, a thin glowing amber rim, a faint warm glow just inside it that fades towards the middle, so the
// creature shows through), drawn as soft additive strips (engine/soft_draw.h DrawSoftSegments, add = true) in the
// bronze and amber of the game's own interface. Area px, y down; a creature's feet at x,y.
//
//   Raise    Block is taken: the shell grows out of the creature's chest to its full size with a bright flash of
//            its rim and a highlight that runs once round it, then settles (kBlockRaiseMs).
//   Ward     while the creature still has block stacks: the shell stays up, breathing faintly; a soft highlight
//            travels slowly round its rim and its corners glint; it fades in after the raise and out when the stacks
//            are gone (kWardFadeMs).
//   Deflect  a blow stopped by the block: the shell pulses, its rim flares on the attacker's side, a star of light
//            at the point of contact and hot sparks that fly out, fall and cool from white to orange (kBlockDeflectMs).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace pstf::tbc {

struct Glow {
  float x1, y1, x2, y2;  // area px
  uint32_t bgr;          // 0x00BBGGRR
  float alpha;           // 0..1 at the strip's centre line
  float half_width;      // area px
};

constexpr double kBlockRaiseMs = 700.0;
constexpr double kBlockDeflectMs = 560.0;
constexpr double kWardFadeMs = 350.0;
constexpr double kShellLift = 44.0;  // the shell's centre over the feet
constexpr double kShellRx = 34.0;    // its half width
constexpr double kShellRy = 47.0;    // its half height (from just under the feet to over the head)
constexpr int kShellSides = 10;
constexpr double kWardAlpha = 0.50;  // the rim's brightness while held (the raise settles on it)

constexpr uint32_t kBlockAmber = 0x3C96E6;  // R 230 G 150 B 60: the glow
constexpr uint32_t kBlockGold = 0x8CD2FF;   // R 255 G 210 B 140: the rim's bright core
constexpr uint32_t kSparkHot = 0xC8F0FF;    // R 255 G 240 B 200
constexpr uint32_t kSparkCool = 0x1E78FF;   // R 255 G 120 B 30

namespace block_detail {
constexpr double kPi = 3.14159265358979;
inline double Hash01(uint32_t seed, int i, int salt) {
  uint32_t h = seed * 0x9E3779B1u ^ static_cast<uint32_t>(i * 0x85EBCA77u) ^ static_cast<uint32_t>(salt * 0xC2B2AE3Du);
  h ^= h >> 15, h *= 0x2C1B3C6Du, h ^= h >> 12, h *= 0x297A2D39u, h ^= h >> 15;
  return (h & 0xFFFFFF) / 16777215.0;
}
inline double Clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
inline double EaseOut(double u) {
  u = Clamp01(u);
  return 1.0 - (1.0 - u) * (1.0 - u) * (1.0 - u);
}
inline uint32_t Mix(uint32_t a, uint32_t b, double k) {
  k = Clamp01(k);
  const auto ch = [&](int s) {
    const double v = ((a >> s) & 0xFF) * (1.0 - k) + ((b >> s) & 0xFF) * k;
    return static_cast<uint32_t>(v + 0.5) << s;
  };
  return ch(0) | ch(8) | ch(16);
}
inline void Add(std::vector<Glow>* out, double x1, double y1, double x2, double y2, uint32_t bgr, double alpha, double hw) {
  if (alpha <= 0.004) return;
  out->push_back({static_cast<float>(x1), static_cast<float>(y1), static_cast<float>(x2), static_cast<float>(y2), bgr,
                  static_cast<float>(std::min(1.0, alpha)), static_cast<float>(hw)});
}
// A strip of a joined line: DrawSoftSegments runs each strip half its width past both ends (no gaps at the joints), which
// in the additive blend would bead the line with bright dots; shortened by that much, the strips just meet.
// `keep` 0..1 of that overhang stays (at a corner the strips meet at an angle and need a little of it).
inline void AddJoined(std::vector<Glow>* out, double x1, double y1, double x2, double y2, uint32_t bgr, double alpha,
                      double hw, double keep = 0.0) {
  const double dx = x2 - x1, dy = y2 - y1, len = std::sqrt(dx * dx + dy * dy);
  const double cut = std::min(0.5 * hw * (1.0 - keep), 0.45 * len);
  if (len > 1e-6) {
    const double ux = dx / len * cut, uy = dy / len * cut;
    x1 += ux, y1 += uy, x2 -= ux, y2 -= uy;
  }
  Add(out, x1, y1, x2, y2, bgr, alpha, hw);
}
// How close angle a is to angle b, 1 at b, 0 from `width` radians away (smooth).
inline double Near(double a, double b, double width) {
  const double d = std::fabs(std::remainder(a - b, 2 * kPi));
  double f = Clamp01(1.0 - d / width);
  return f * f * (3 - 2 * f);
}
// The shell's corner k (flat top and bottom), scaled by `scale` round its centre.
inline void Corner(double cx, double cy, double scale, int k, double* x, double* y) {
  const double a = kPi / kShellSides + 2 * kPi * k / kShellSides;
  *x = cx + kShellRx * scale * std::cos(a);
  *y = cy + kShellRy * scale * std::sin(a);
}
}  // namespace block_detail

// The shell round centre cx,cy at `scale` (1 = full size). `alpha` = the rim's brightness. `hl_at` (radians, or < -9
// for none) = a highlight on the rim round that angle, `hl` 0..1 its strength, `hl_width` its reach (radians).
// `glint` 0..1: the corners sparkle (each its own phase, `t` seconds).
inline void Shell(double cx, double cy, double scale, double alpha, double hl_at, double hl, double hl_width, double glint,
                  double t, std::vector<Glow>* out) {
  using namespace block_detail;
  if (alpha <= 0.004 || scale <= 0.02) return;
  for (int k = 0; k < kShellSides; ++k) {
    double x0, y0, x1, y1;
    Corner(cx, cy, scale, k, &x0, &y0);
    Corner(cx, cy, scale, k + 1, &x1, &y1);
    const double am = 2 * kPi * (k + 1) / kShellSides;  // the side's middle
    const double h = hl_at > -9 ? hl * Near(am, hl_at, hl_width) : 0.0;
    // the sides are a little brighter than the top and bottom (a curved shell seen edge-on there)
    const double side = 0.8 + 0.2 * std::fabs(std::cos(am));
    const double k1 = alpha * side;
    AddJoined(out, x0, y0, x1, y1, kBlockAmber, k1 * (0.38 + 0.5 * h), 3.4 + 2.5 * h, 0.5);
    AddJoined(out, x0, y0, x1, y1, kBlockGold, k1 * (0.80 + 0.6 * h), 0.9 + 0.5 * h, 0.5);
    // the warm glow inside the rim, fading towards the middle: wide faint strips nearer the centre
    static const double kIn[3] = {0.10, 0.25, 0.43}, kInAlpha[3] = {0.16, 0.09, 0.05}, kInWidth[3] = {4.5, 7.0, 10.0};
    for (int layer = 0; layer < 3; ++layer) {
      const double s = 1.0 - kIn[layer];
      const double ix0 = cx + (x0 - cx) * s, iy0 = cy + (y0 - cy) * s, ix1 = cx + (x1 - cx) * s, iy1 = cy + (y1 - cy) * s;
      AddJoined(out, ix0, iy0, ix1, iy1, kBlockAmber, k1 * kInAlpha[layer] * (1.0 + h), kInWidth[layer] * scale);
    }
  }
  if (glint <= 0.004) return;
  for (int k = 0; k < kShellSides; ++k) {  // the corners glint: a little cross of light each, now and then
    double x, y;
    Corner(cx, cy, scale, k, &x, &y);
    const double ph = std::sin(t * (1.3 + 0.4 * Hash01(7u, k, 1)) * 2 * kPi + 6.0 * Hash01(7u, k, 2));
    const double g = glint * alpha * Clamp01(ph * 1.6 - 0.6);
    if (g <= 0.004) continue;
    Add(out, x - 2.2, y, x + 2.2, y, kBlockGold, g, 0.8);
    Add(out, x, y - 2.2, x, y + 2.2, kBlockGold, g, 0.8);
  }
}

// Brightness of the held ward `ms` after the raise ended (breathes, period 1.6 s; starts where the raise ends).
inline double WardBreath(double ms) { return kWardAlpha * (0.86 + 0.14 * std::cos(ms / 1600.0 * 2 * block_detail::kPi)); }

// Raise: x,y = the feet.
inline void BlockRaiseFx(uint32_t /*seed*/, double ms, double x, double y, std::vector<Glow>* out) {
  using namespace block_detail;
  const double u = ms / kBlockRaiseMs;
  if (u <= 0 || u >= 1) return;
  // grows out of the chest in the first 35 %, a little past full size, and back
  const double g = EaseOut(u / 0.35);
  const double scale = 0.25 + 0.75 * g + 0.06 * std::sin(kPi * Clamp01((u - 0.2) / 0.4));
  const double flash = std::exp(-std::pow((u - 0.30) / 0.11, 2.0));
  const double in = Clamp01(u / 0.06);
  const double alpha = in * (kWardAlpha + (1.0 - kWardAlpha) * flash);
  // a highlight runs once round the rim (from the top, clockwise), gone by the end
  const double hl = 0.9 * Clamp01(1.0 - u / 0.85);
  Shell(x, y - kShellLift, scale, alpha, -kPi / 2 + 2 * kPi * EaseOut(u / 0.85), hl, 1.2, 0.0, 0.0, out);
}

// The held ward: `ms` since the raise ended, `fade` 0..1 (in and out).
inline void BlockWardFx(double ms, double fade, double x, double y, std::vector<Glow>* out) {
  using namespace block_detail;
  const double t = ms / 1000.0;
  Shell(x, y - kShellLift, 1.0, WardBreath(ms) * Clamp01(fade), -kPi / 2 + t * 1.1, 0.35, 1.3, 0.55, t, out);
}

// The rim angle that faces a point (an attacker at ax,ay; the feet at x,y): the near side of the shell, at chest height.
inline double WardAngleTowards(double x, double y, double ax, double ay) {
  const double dx = ax - x, dy = (ay - y) / 0.75;  // the floor is seen at 3/4: undo it for the direction
  if (std::fabs(dx) < 1e-6 && std::fabs(dy) < 1e-6) return block_detail::kPi / 2;  // nobody known: the front
  const double a = std::atan2(dy, dx);
  return std::atan2(0.45 * std::sin(a) - 0.25, std::cos(a));
}

// Deflect: x,y = the feet, `towards` = WardAngleTowards(attacker).
inline void BlockDeflectFx(uint32_t seed, double ms, double x, double y, double towards, std::vector<Glow>* out) {
  using namespace block_detail;
  const double u = ms / kBlockDeflectMs;
  if (u <= 0 || u >= 1) return;
  const double cy = y - kShellLift;
  const double px = x + kShellRx * std::cos(towards), py = cy + kShellRy * std::sin(towards);
  // the shell pulses (over the held ward, which goes on under it), brightest on that side
  const double flare = std::exp(-u * 5.0);
  Shell(x, cy, 1.0 + 0.05 * flare, 0.45 * flare, towards, 1.0, 1.0, 0.0, 0.0, out);
  // a star of light where the blow met the shell
  const double star = Clamp01(1.0 - u / 0.35);
  if (star > 0) {
    const double len = 4.0 + 11.0 * star;
    for (int k = 0; k < 4; ++k) {
      const double a = k * kPi / 4 + 0.3;
      const double c = std::cos(a) * len, s = std::sin(a) * len;
      Add(out, px - c, py - s, px + c, py + s, kBlockAmber, star * 0.6, 3.0);
      Add(out, px - c, py - s, px + c, py + s, kSparkHot, star, 1.0);
    }
  }
  // sparks: out from the shell on that side, spread ±70 degrees, thrown a little upward, falling and cooling
  const double base = std::atan2(std::sin(towards) - 0.35, std::cos(towards));
  for (int i = 0; i < 12; ++i) {
    const double life = 0.55 + 0.45 * Hash01(seed, i, 1);
    const double v = u / life;
    if (v >= 1) continue;
    const double a = base + (Hash01(seed, i, 2) - 0.5) * 2.4;
    const double sp = 70.0 + 90.0 * Hash01(seed, i, 3);  // px/s
    const auto pos = [&](double tt, double* sx, double* sy) {
      const double s = tt * kBlockDeflectMs / 1000.0;  // seconds
      *sx = px + std::cos(a) * sp * s;
      *sy = py + std::sin(a) * sp * s + 0.5 * 260.0 * s * s;  // gravity
    };
    double hx, hy, tx, ty;
    pos(u, &hx, &hy);
    pos(std::max(0.0, u - 0.06), &tx, &ty);
    const double k = 1.0 - v;
    const uint32_t col = Mix(kSparkHot, kSparkCool, v * 1.2);
    Add(out, tx, ty, hx, hy, kSparkCool, k * 0.35, 2.2);
    Add(out, tx, ty, hx, hy, col, k, 0.75);
  }
}

// For the tests: every strip of these effects is a warm colour (red >= blue), as the game's own light.
inline bool WarmColour(uint32_t bgr) { return (bgr & 0xFF) >= ((bgr >> 16) & 0xFF); }

}  // namespace pstf::tbc
