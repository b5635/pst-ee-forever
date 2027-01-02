// SPDX-License-Identifier: GPL-2.0-or-later
// What a weapon action's hit looks like (pure, unit-tested), after Baldur's Gate 3's weapon attacks: a short burst of light at the
// chest (engine/burst_shader.h) and sparks that fly out of it, fall and cool. Every action has its own shape, number of sparks
// and size (the user's wish). The colour says what it does: blue = it leaves a THAC0 or armour penalty, gold = plain force.
// Lacerate and Rend are sprays of the mod's own blood, Flare and Fire Blast its own fire (core/hit_fx.h: the gore and statusfx
// modules; the user's wish). Their rows here are for when those show nothing: a body without blood, or the module switched off.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "modules/tbc/block_fx.h"
#include "modules/tbc/maneuvers.h"

namespace pstf::tbc {

struct StrikeTone {
  float hot[3], glow[3], deep[3];     // the burst: its white-hot part, its colour, its darkest edge
  uint32_t spark_hot, spark_cool;     // 0x00BBGGRR
};
inline constexpr StrikeTone kToneGold = {{1.0f, 0.93f, 0.74f}, {1.0f, 0.60f, 0.20f}, {0.62f, 0.25f, 0.07f}, 0xC8F0FF, 0x1E78FF};
inline constexpr StrikeTone kTonePale = {{1.0f, 0.98f, 0.90f}, {1.0f, 0.80f, 0.42f}, {0.70f, 0.42f, 0.14f}, 0xE6FAFF, 0x46AAFF};
inline constexpr StrikeTone kToneFire = {{1.0f, 0.86f, 0.52f}, {1.0f, 0.40f, 0.08f}, {0.50f, 0.10f, 0.02f}, 0x96DCFF, 0x0A46F0};
inline constexpr StrikeTone kToneBlue = {{0.92f, 0.97f, 1.0f}, {0.32f, 0.58f, 1.0f}, {0.14f, 0.16f, 0.72f}, 0xFFF5DC, 0xFF6E28};
inline constexpr StrikeTone kToneSteel = {{0.95f, 0.98f, 1.0f}, {0.48f, 0.72f, 1.0f}, {0.16f, 0.26f, 0.62f}, 0xFFFFF0, 0xE6A064};
inline constexpr StrikeTone kToneFlame = {{0.86f, 0.93f, 1.0f}, {0.24f, 0.42f, 1.0f}, {0.20f, 0.10f, 0.78f}, 0xFFEBDC, 0xFF5A32};

enum class StrikeBy : uint8_t { Burst, Blood, Fire };  // who draws it first
struct StrikeLook {
  WeaponAct act;
  const StrikeTone* tone;
  float ms;      // how long the burst lasts
  float radius;  // area px, for a creature of a person's height
  float flash, rays, ring, star, slash, lance, cracks;  // the burst's parts, 0 = not there
  float ray_count, star_points, slash_form, flame;      // burst_shader.h u_c
  float slash_turn;  // how far the slash is tilted, radians
  StrikeBy by;
  int sparks;
  float speed, spread, fall, length;  // sparks: px/s, radians to each side of the blow, px/s^2 down, how long the streaks are
  float bite = 0;  // ms its sparks take to snap shut as two jaws, before the burst (BiteSparks); 0 = they fly out at once
};
inline constexpr float kAllRound = 3.1416f;
// clang-format off
inline constexpr StrikeLook kStrikeLooks[] = {
    // act                       tone          ms    r    flash rays  ring  star  slash lance crack  rays pts form flame turn   shown first by   n   speed spread    fall  len
    {WeaponAct::Cleave,         &kToneGold,   520,  74,  0.55f, 0.35f, 0,    0,    1.0f, 0,    0,     11,  0,  1,  0,    0.18f, StrikeBy::Burst, 18, 250, 0.75f,     260,  0.055f},
    {WeaponAct::Lacerate,       &kToneGold,   620,  56,  0,     0,     0,    0,    1.0f, 0,    0,     0,   0,  1,  0,   -0.80f, StrikeBy::Blood, 12, 190, 0.9f,      320,  0.045f},
    {WeaponAct::MightyStrike,   &kToneGold,   620,  86,  1.0f,  1.0f,  0.9f, 0,    0,    0,    0,     13,  0,  0,  0,    0,     StrikeBy::Burst, 34, 300, kAllRound, 240,  0.060f},
    {WeaponAct::ConcussiveBlow, &kToneBlue,   640,  76,  0.8f,  0.25f, 1.0f, 0.9f, 0,    0,    0,     7,   2,  0,  0,    0,     StrikeBy::Burst, 9,  210, kAllRound, 60,   0.050f},
    {WeaponAct::SunderArmor,    &kToneSteel,  600,  64,  0.9f,  0,     0,    0.35f, 0,   0,    1.0f,  0,   3,  0,  0,    0,     StrikeBy::Burst, 24, 230, 1.5f,      620,  0.040f},
    {WeaponAct::Flare,          &kToneFlame,  700,  80,  0.8f,  1.8f,  0,    0,    0,    0,    0,     5,   0,  0,  0.8f, 0,     StrikeBy::Fire,  14, 120, kAllRound, -170, 0.050f},
    {WeaponAct::FireBlast,      &kToneFire,   760,  88,  1.0f,  0.9f,  1.0f, 0,    0,    0,    0,     8,   0,  0,  0.4f, 0,     StrikeBy::Fire,  28, 190, kAllRound, -110, 0.055f},
    {WeaponAct::Chomp,          &kTonePale,   360,  46,  0.8f,  0.45f, 0,    0,    0,    0,    0,     21,  0,  0,  0,    0,     StrikeBy::Burst, 22, 200, kAllRound, 520,  0.045f, 130},
    {WeaponAct::Rend,           &kToneGold,   640,  54,  0,     0,     0,    0,    1.0f, 0,    0,     0,   0,  3,  0,    0.95f, StrikeBy::Blood, 9,  170, kAllRound, 380,  0.040f},
    {WeaponAct::PreciseStrike,  &kTonePale,   420,  58,  0.7f,  0,     0,    1.0f, 0,    0.7f, 0,     0,   2,  0,  0,    0,     StrikeBy::Burst, 7,  330, 0.22f,     120,  0.060f},
    {WeaponAct::Flurry,         &kToneGold,   340,  42,  0.9f,  0.9f,  0,    0,    0,    0,    0,     9,   0,  0,  0,    0,     StrikeBy::Burst, 10, 200, 1.2f,      280,  0.040f},
    {WeaponAct::SteadyShot,     &kTonePale,   420,  48,  0.8f,  0.2f,  0.4f, 0.8f, 0,    0,    0,     15,  4,  0,  0,    0,     StrikeBy::Burst, 12, 260, 0.9f,      300,  0.045f},
    {WeaponAct::PiercingShot,   &kToneGold,   380,  46,  0.7f,  0.5f,  0,    0,    0,    0,    0,     9,   3,  0,  0,    0,     StrikeBy::Burst, 16, 420, 0.30f,     160,  0.065f},
};
// clang-format on
inline const StrikeLook* StrikeLookOf(WeaponAct a) {
  for (const StrikeLook& l : kStrikeLooks)
    if (l.act == a) return &l;
  return nullptr;
}
inline constexpr double kStrikeSparkMs = 620.0;
// How many cuts a wound's spray comes from (g_spray_blood).
inline int StrikeCuts(const StrikeLook& l) { return static_cast<int>(l.slash_form); }
inline double StrikeMs(const StrikeLook& l) { return l.bite + (l.sparks ? std::max<double>(l.ms, kStrikeSparkMs) : l.ms); }
// The burst's own time: below 0 = not yet, l.ms = over.
inline double BurstMs(const StrikeLook& l, double ms) { return ms - l.bite; }

// The burst's numbers for the shader (burst_shader.h u_a, u_b, u_c, u_t), `ms` after the hit. The star and the lance lie along the
// blow; a slash stays upright and only comes from the attacker's side, a little steeper for a blow from above or below.
struct StrikeBurst {
  float a[4], b[4], c[4], t[4];
};
inline StrikeBurst BurstOf(const StrikeLook& l, double ms, uint32_t seed, float angle) {
  const bool mirrored = std::cos(angle) < -0.01f;
  const float steep = 0.35f * std::sin(angle);
  return {{l.flash, l.rays, l.ring, l.star},
          {l.slash, l.lance, l.cracks, 0.0f},
          {l.ray_count, l.star_points, mirrored ? -l.slash_form : l.slash_form, l.flame},
          {static_cast<float>(ms / l.ms), static_cast<float>(seed % 997) / 997.0f, angle, l.slash_turn + steep}};
}

// Where on the creature and how big, by its height on screen (px): a rat's burst is small, a giant's large.
inline float StrikeScale(int height) { return std::clamp(static_cast<float>(height) / 70.0f, 0.65f, 1.7f); }
inline float StrikeLift(int height) { return std::clamp(static_cast<float>(height) * 0.60f, 14.0f, 110.0f); }

// A hit whose save holds (the lasting effect was not applied): the same look at half size with half the sparks, so the
// throw's success still reads in the picture (the user's wish).
inline constexpr float kStrikeSavedScale = 0.5f;
inline StrikeLook SavedStrikeLook(const StrikeLook& l) {
  StrikeLook s = l;
  s.radius *= kStrikeSavedScale;
  s.sparks = std::max(1, (l.sparks + 1) / 2);
  return s;
}

// The blow's angle on the screen (y down) from its attacker's feet; nobody known: from the left.
inline float StrikeAngle(double x, double y, double ax, double ay) {
  return ax == 0 && ay == 0 ? 0.0f : static_cast<float>(std::atan2(y - ay, x - ax));
}
// A flurry's blows land all over the body, each in its own spot.
inline void StrikeOffset(WeaponAct a, uint32_t seed, float scale, float* dx, float* dy) {
  *dx = *dy = 0;
  if (a != WeaponAct::Flurry) return;
  *dx = static_cast<float>(block_detail::Hash01(seed, 1, 5) - 0.5) * 22.0f * scale;
  *dy = static_cast<float>(block_detail::Hash01(seed, 2, 5) - 0.5) * 34.0f * scale;
}

// Chomp's sparks: two curved rows of short upright streaks, the upper and the lower jaw, the longest where the fangs are. They snap shut on
// the creature, then burst out sideways from the bite and drop. Light only, nothing painted (the user's call).
inline void BiteSparks(const StrikeLook& l, const StrikeTone& tone, uint32_t seed, double ms, double cx, double cy, float scale, std::vector<Glow>* out) {
  using namespace block_detail;
  const int row = l.sparks / 2;
  for (int i = 0; i < row * 2; ++i) {
    const double jaw = i < row ? -1 : 1;                                          // upper, lower
    const double s = (2.0 * (i % row) + (jaw > 0 ? 1.0 : 0.5)) / row - 1 + 0.25 / row;  // across, the lower row in the upper one's gaps
    const double fang = std::exp(-40 * (std::fabs(s) - 0.5) * (std::fabs(s) - 0.5));
    const double len = (7 + 9 * fang + 2 * Hash01(seed, i, 1)) * scale, x0 = 27 * s * scale;
    if (ms < l.bite) {
      const double u = std::max(0.0, ms) / l.bite, open = 1 - u * u * u;  // slow, then it snaps
      const double tip = cy + jaw * (2 + 27 * open * (1 - 0.55 * s * s)) * scale;  // the rows are curved: closest together at the corners
      const double root = tip + jaw * len, lean = -0.12 * s * len, a = std::min(1.0, 0.25 + ms / 45);
      Add(out, cx + x0 - lean, root, cx + x0, tip, tone.spark_cool, 0.34 * a, 2.8 * std::sqrt(scale));
      Add(out, cx + x0 - lean, root, cx + x0 - lean / 2, (root + tip) / 2, tone.spark_cool, 0.6 * a, 1.2);
      Add(out, cx + x0 - lean / 2, (root + tip) / 2, cx + x0, tip, tone.spark_hot, a, 0.9);
      continue;
    }
    const double t = (ms - l.bite) / 1000.0, life = (0.45 + 0.5 * Hash01(seed, i, 2)) * kStrikeSparkMs / 1000.0;
    if (t >= life) continue;
    const double u = t / life, drag = 3.4, run = (1 - std::exp(-drag * t)) / drag, now = std::exp(-drag * t);
    const double vx = l.speed * scale * (0.9 * s + 0.35 * (Hash01(seed, i, 3) - 0.5)), vy = jaw * l.speed * scale * (0.22 + 0.3 * Hash01(seed, i, 4));
    const double x = cx + x0 + vx * run, y = cy + jaw * 2 * scale + vy * run + 0.5 * l.fall * scale * t * t;
    const double wx = vx * now, wy = vy * now + l.fall * scale * t, sp = std::max(1e-3, std::sqrt(wx * wx + wy * wy));
    const double tail = std::clamp(sp * l.length, 2.0, 16.0 * scale), fade = std::min(1.0, (1 - u) * 2.2);
    const double bx = x - wx / sp * tail, by = y - wy / sp * tail;
    Add(out, bx, by, x, y, tone.spark_cool, 0.30 * fade, 2.3 * std::sqrt(scale));
    Add(out, bx, by, x, y, Mix(tone.spark_hot, tone.spark_cool, u * 1.3), fade, 0.85);
  }
}

// The sparks `ms` after the hit at cx,cy: streaks along their path, white-hot at first, gone one by one.
inline void StrikeSparks(const StrikeLook& l, const StrikeTone& tone, uint32_t seed, double ms, double cx, double cy, float angle, float scale,
                         std::vector<Glow>* out) {
  using namespace block_detail;
  const double t = ms / 1000.0;
  if (t <= 0) return;
  if (l.bite > 0) return BiteSparks(l, tone, seed, ms, cx, cy, scale, out);
  for (int i = 0; i < l.sparks; ++i) {
    const double life = (0.45 + 0.55 * Hash01(seed, i, 1)) * kStrikeSparkMs / 1000.0;
    if (t >= life) continue;
    const double u = t / life;
    const double side = 2 * Hash01(seed, i, 2) - 1;
    // all round: spread evenly; else most fly near the blow's own line
    const double a = l.spread >= kAllRound ? 2 * kPi * (i + 0.8 * Hash01(seed, i, 2)) / l.sparks : angle + l.spread * side * std::fabs(side);
    const double v = l.speed * scale * (0.35 + 0.75 * Hash01(seed, i, 3)), drag = 3.2;
    const double run = v * (1 - std::exp(-drag * t)) / drag, now = v * std::exp(-drag * t);
    const double fall = 0.5 * l.fall * scale * t * t;
    const double x = cx + run * std::cos(a), y = cy + run * std::sin(a) * 0.9 + fall;
    const double vx = now * std::cos(a), vy = now * std::sin(a) * 0.9 + l.fall * scale * t;
    const double sp = std::max(1e-3, std::sqrt(vx * vx + vy * vy));
    const double len = std::clamp(sp * l.length * (0.6 + 1.1 * Hash01(seed, i, 4)), 2.0, 26.0 * scale);
    const double fade = std::min(1.0, (1 - u) * 2.2) * std::min(1.0, t / 0.02);
    const uint32_t col = Mix(tone.spark_hot, tone.spark_cool, u * 1.3);
    // the streak thins out behind: its last part is fainter
    const double bx = x - vx / sp * len, by = y - vy / sp * len, mx = x - vx / sp * len * 0.45, my = y - vy / sp * len * 0.45;
    Add(out, bx, by, x, y, tone.spark_cool, 0.30 * fade, 2.3 * std::sqrt(scale));
    Add(out, bx, by, mx, my, col, 0.45 * fade, 0.6);
    Add(out, mx, my, x, y, col, fade, 0.85);
  }
}

// --- Nordom's shots: a bolt of light that flies from him to his target (the user's wish), as the shot leaves; the small burst above comes as
// it lands. Steady Shot: thin, pale and dead straight, it ends in the target. Piercing Shot: heavy and gold with a trail that twists round
// the bolt's way, and it goes on out behind the target.
struct BoltLook {
  WeaponAct act;
  const StrikeTone* tone;
  double width, tail, beyond, wake, twist;  // half width, the streak's length, how far past the target (px); trail's strength; how far it winds (px)
};
inline constexpr BoltLook kBoltLooks[] = {
    {WeaponAct::SteadyShot, &kTonePale, 1.0, 46, 0, 0.35, 0},
    {WeaponAct::PiercingShot, &kToneGold, 1.9, 74, 110, 0.65, 5},
};
inline const BoltLook* BoltLookOf(WeaponAct a) {
  for (const BoltLook& l : kBoltLooks)
    if (l.act == a) return &l;
  return nullptr;
}
inline constexpr double kBoltWakeMs = 380.0;
// ms from the bow to a target `len` px away: about as fast as the game's own bolt.
inline double BoltFlightMs(double len) { return std::clamp(len / 0.9, 90.0, 320.0); }
inline void BoltFlight(const BoltLook& l, double ms, double x0, double y0, double x1, double y1, std::vector<Glow>* out) {
  using namespace block_detail;
  const double dx = x1 - x0, dy = y1 - y0, len = std::sqrt(dx * dx + dy * dy);
  if (ms <= 0 || len < 1) return;
  const double ux = dx / len, uy = dy / len, speed = len / BoltFlightMs(len), whole = len + l.beyond, at = speed * ms, head = std::min(at, whole);
  const StrikeTone& c = *l.tone;
  // what it leaves in the air along its way: each stretch fades from when the bolt was there
  const int n = std::max(4, static_cast<int>(whole / 9));
  for (int k = 0; k < n; ++k) {
    const double a = whole * k / n, b = std::min(head, whole * (k + 1) / n);
    if (a >= head) break;
    const double left = 1 - (ms - b / speed) / kBoltWakeMs, far = b > len ? 1 - (b - len) / (l.beyond * 1.15) : 1.0;
    if (left <= 0) continue;
    const double glow = l.wake * left * left * far;
    Add(out, x0 + ux * a, y0 + uy * a, x0 + ux * b, y0 + uy * b, c.spark_cool, 0.5 * glow, l.width * 1.6);
    if (l.twist > 0)
      for (int s = 0; s < 2; ++s) {  // two strands round it, wider as they fade
        const double r = l.twist * (1.5 - 0.5 * left), oa = r * std::sin(a / 13 + s * kPi), ob = r * std::sin(b / 13 + s * kPi);
        Add(out, x0 + ux * a - uy * oa, y0 + uy * a + ux * oa, x0 + ux * b - uy * ob, y0 + uy * b + ux * ob, Mix(c.spark_hot, c.spark_cool, 1.4 * (1 - left)), glow, 0.8);
      }
  }
  // the bolt: brightest at its head
  const double back = std::max(0.0, at - l.tail);
  constexpr int kParts = 6;
  for (int k = 0; k < kParts && back < head; ++k) {
    const double a = back + (head - back) * k / kParts, b = back + (head - back) * (k + 1) / kParts, bright = double(k + 1) / kParts;
    Add(out, x0 + ux * a, y0 + uy * a, x0 + ux * b, y0 + uy * b, c.spark_cool, 0.6 * bright * bright, l.width * 2.6);
    Add(out, x0 + ux * a, y0 + uy * a, x0 + ux * b, y0 + uy * b, c.spark_hot, bright * bright, l.width * (0.4 + 0.6 * bright));
  }
}

}  // namespace pstf::tbc
