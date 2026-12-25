// SPDX-License-Identifier: GPL-2.0-or-later
// The Block maneuver's look (pure, unit-tested): soft additive strips of light (engine/soft_draw.h
// DrawSoftSegments, add = true) in the bronze and amber of the game's own interface, not thin lines.
// Area px, y down; a creature's feet at x,y. The creature's facing is not known here, so the ward is a ring
// round the body at chest height (seen at the isometric angle: the front half bright, the back half faint),
// and a deflected blow flares on the side its attacker stands.
//
//   Raise    Block is taken: a ring of light rises from the feet to the chest, flares and settles; a ripple on
//            the floor; a few motes drift up (kBlockRaiseMs).
//   Ward     while the creature still has block stacks: the ring breathes faintly, four glints travel slowly
//            round it; it fades in after the raise and out when the stacks are gone (kWardFadeMs).
//   Deflect  a blow stopped by the block: the ring flares on the attacker's side, a star of light at the point
//            of contact and hot sparks that fly out, fall and cool from white to orange (kBlockDeflectMs).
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

constexpr double kBlockRaiseMs = 750.0;
constexpr double kBlockDeflectMs = 560.0;
constexpr double kWardFadeMs = 350.0;
constexpr double kWardLift = 40.0;    // the ring's height over the feet (chest)
constexpr double kWardRx = 18.0;      // its half width
constexpr double kWardFlat = 0.42;    // ry = rx * this (a horizontal ring seen from above)
constexpr double kWardAlpha = 0.42;   // the ward's brightness while held (the raise settles on it)

constexpr uint32_t kBlockAmber = 0x3C96E6;  // R 230 G 150 B 60: the glow
constexpr uint32_t kBlockIvory = 0xC4ECFF;  // R 255 G 236 B 196: the bright core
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
inline void AddJoined(std::vector<Glow>* out, double x1, double y1, double x2, double y2, uint32_t bgr, double alpha,
                      double hw) {
  const double dx = x2 - x1, dy = y2 - y1, len = std::sqrt(dx * dx + dy * dy);
  const double cut = std::min(0.5 * hw, 0.45 * len);
  if (len > 1e-6) {
    const double ux = dx / len * cut, uy = dy / len * cut;
    x1 += ux, y1 += uy, x2 -= ux, y2 -= uy;
  }
  Add(out, x1, y1, x2, y2, bgr, alpha, hw);
}
// How much of the ring at angle a (screen angle, y down) faces the viewer: 1 in front (below the centre), ~0.3 behind.
inline double FrontLight(double a) { return 0.30 + 0.70 * (0.5 + 0.5 * std::sin(a)); }
}  // namespace block_detail

// The ring: a soft amber glow under a thin ivory core, its front half brighter. `flare_at` (radians, or < -9 for
// none) brightens and widens the arc round that angle by `flare` (0..1). `spin` turns the four glints.
inline void WardRing(double cx, double cy, double rx, double alpha, double spin, double flare_at, double flare,
                     std::vector<Glow>* out, int n = 40) {
  using namespace block_detail;
  if (alpha <= 0.004 || rx <= 0.5) return;
  const double ry = rx * kWardFlat;
  for (int i = 0; i < n; ++i) {
    const double a0 = 2 * kPi * i / n, a1 = 2 * kPi * (i + 1) / n, am = 0.5 * (a0 + a1);
    double f = 0;
    if (flare_at > -9) {
      double d = std::fabs(std::remainder(am - flare_at, 2 * kPi));
      f = flare * Clamp01(1.0 - d / 1.1);
      f *= f * (3 - 2 * f);
    }
    const double k = alpha * FrontLight(am);
    const double x0 = cx + rx * std::cos(a0), y0 = cy + ry * std::sin(a0);
    const double x1 = cx + rx * std::cos(a1), y1 = cy + ry * std::sin(a1);
    AddJoined(out, x0, y0, x1, y1, kBlockAmber, k * (0.34 + 0.5 * f), 4.5 + 3.5 * f);
    AddJoined(out, x0, y0, x1, y1, kBlockIvory, k * (0.85 + 0.6 * f), 1.1 + 0.6 * f);
  }
  for (int q = 0; q < 4; ++q) {  // four glints that travel round the ring: short bright dashes along it
    const double a = spin + q * kPi / 2, h = 0.16;
    const double k = alpha * FrontLight(a);
    const double xa = cx + rx * std::cos(a - h), ya = cy + ry * std::sin(a - h);
    const double xb = cx + rx * std::cos(a + h), yb = cy + ry * std::sin(a + h);
    Add(out, xa, ya, xb, yb, kBlockAmber, k * 0.45, 3.2);
    Add(out, xa, ya, xb, yb, kBlockIvory, k * 0.75, 1.7);
  }
}

// Brightness of the held ward `ms` after the raise ended (breathes, period 1.6 s; starts where the raise ends).
inline double WardBreath(double ms) { return kWardAlpha * (0.86 + 0.14 * std::cos(ms / 1600.0 * 2 * block_detail::kPi)); }

// Raise: x,y = the feet.
inline void BlockRaiseFx(uint32_t seed, double ms, double x, double y, std::vector<Glow>* out) {
  using namespace block_detail;
  const double u = ms / kBlockRaiseMs;
  if (u <= 0 || u >= 1) return;
  // The ring rises from the feet to the chest in the first 40 %, widening; a flare at its top, then it settles
  // on the ward's own brightness (the ward takes over at the end with no jump).
  const double up = EaseOut(u / 0.4);
  const double rx = kWardRx * (0.55 + 0.45 * up);
  const double flash = std::exp(-std::pow((u - 0.38) / 0.12, 2.0));
  const double in = Clamp01(u / 0.08);
  const double alpha = in * (kWardAlpha + (1.0 - kWardAlpha) * flash);
  WardRing(x, y - kWardLift * up, rx, alpha, u * 1.4, -kPi / 2 + 2 * kPi * u, 0.6 * flash, out);
  // a ripple on the floor: only its front half (the back half would cross the legs)
  const double fr = 10.0 + 22.0 * EaseOut(u), fa = 0.55 * (1.0 - u) * in;
  for (int i = 0; i < 16; ++i) {
    const double a0 = kPi * i / 16, a1 = kPi * (i + 1) / 16;
    const double x0 = x + fr * std::cos(a0), y0 = y + fr * 0.75 * std::sin(a0);
    const double x1 = x + fr * std::cos(a1), y1 = y + fr * 0.75 * std::sin(a1);
    AddJoined(out, x0, y0, x1, y1, kBlockAmber, fa * 0.6, 3.5);
    AddJoined(out, x0, y0, x1, y1, kBlockIvory, fa * 0.7, 0.9);
  }
  // motes: short streaks drifting up from the ring
  for (int i = 0; i < 7; ++i) {
    const double t0 = 0.25 + 0.3 * Hash01(seed, i, 1), v = (u - t0) / (1.0 - t0);
    if (v <= 0 || v >= 1) continue;
    const double a = 2 * kPi * Hash01(seed, i, 2);
    const double mx = x + kWardRx * std::cos(a) * (0.9 + 0.2 * Hash01(seed, i, 3));
    const double my = y - kWardLift + kWardRx * kWardFlat * std::sin(a) - (14.0 + 16.0 * Hash01(seed, i, 4)) * v;
    const double k = std::sin(kPi * v) * FrontLight(a);
    Add(out, mx, my, mx, my - 3.5, kBlockAmber, k * 0.5, 2.6);
    Add(out, mx, my, mx, my - 3.5, kBlockIvory, k * 0.9, 0.8);
  }
}

// The held ward: `ms` since the raise ended (the breath; the glints go on from where the raise left them),
// `fade` 0..1 (in and out).
inline void BlockWardFx(double ms, double fade, double x, double y, std::vector<Glow>* out) {
  WardRing(x, y - kWardLift, kWardRx, WardBreath(ms) * block_detail::Clamp01(fade), 1.4 + ms / 1000.0 * 0.9, -10, 0, out);
}

// The ring angle that faces a point (an attacker at ax,ay; the feet at x,y): the near side of the ring.
inline double WardAngleTowards(double x, double y, double ax, double ay) {
  const double dx = ax - x, dy = (ay - y) / 0.75;  // the floor is seen at 3/4: undo it for the direction
  if (std::fabs(dx) < 1e-6 && std::fabs(dy) < 1e-6) return block_detail::kPi / 2;  // nobody known: the front
  return std::atan2(dy, dx);
}

// Deflect: x,y = the feet, `towards` = WardAngleTowards(attacker).
inline void BlockDeflectFx(uint32_t seed, double ms, double x, double y, double towards, std::vector<Glow>* out) {
  using namespace block_detail;
  const double u = ms / kBlockDeflectMs;
  if (u <= 0 || u >= 1) return;
  const double cy = y - kWardLift, ry = kWardRx * kWardFlat;
  const double px = x + kWardRx * std::cos(towards), py = cy + ry * std::sin(towards);
  // the ring flares on that side (over the held ward, which goes on under it)
  const double flare = std::exp(-u * 5.0);
  WardRing(x, cy, kWardRx, 0.55 * flare, 0, towards, 1.0, out);
  // a star of light where the blow met the ward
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
  // sparks: out from the body on that side, spread ±70 degrees, falling, cooling, each a short streak
  const double ox = std::cos(towards), oy = std::sin(towards) * 0.75;
  const double base = std::atan2(oy - 0.35, ox);  // thrown a little upward
  for (int i = 0; i < 12; ++i) {
    const double life = 0.55 + 0.45 * Hash01(seed, i, 1);
    const double v = u / life;
    if (v >= 1) continue;
    const double a = base + (Hash01(seed, i, 2) - 0.5) * 2.4;
    const double sp = 70.0 + 90.0 * Hash01(seed, i, 3);  // px/s
    const auto pos = [&](double t, double* sx, double* sy) {
      const double s = t * kBlockDeflectMs / 1000.0;  // seconds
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
