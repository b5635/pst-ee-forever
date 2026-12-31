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
    {WeaponAct::Chomp,          &kTonePale,   430,  60,  1.0f,  1.3f,  0,    0.55f, 0,   0,    0,     21,  3,  0,  0,    0,     StrikeBy::Burst, 20, 200, kAllRound, 520,  0.045f},
    {WeaponAct::Rend,           &kToneGold,   640,  54,  0,     0,     0,    0,    1.0f, 0,    0,     0,   0,  3,  0,    0.95f, StrikeBy::Blood, 9,  170, kAllRound, 380,  0.040f},
    {WeaponAct::PreciseStrike,  &kTonePale,   420,  58,  0.7f,  0,     0,    1.0f, 0,    0.7f, 0,     0,   2,  0,  0,    0,     StrikeBy::Burst, 7,  330, 0.22f,     120,  0.060f},
    {WeaponAct::Flurry,         &kToneGold,   340,  42,  0.9f,  0.9f,  0,    0,    0,    0,    0,     9,   0,  0,  0,    0,     StrikeBy::Burst, 10, 200, 1.2f,      280,  0.040f},
    {WeaponAct::SteadyShot,     &kTonePale,   500,  62,  0.9f,  0.35f, 0.5f, 1.0f, 0,    0,    0,     15,  4,  0,  0,    0,     StrikeBy::Burst, 16, 260, 0.9f,      300,  0.045f},
    {WeaponAct::PiercingShot,   &kToneGold,   480,  84,  0.7f,  0,     0,    0.3f, 0,    1.2f, 0,     0,   3,  0,  0,    0,     StrikeBy::Burst, 22, 420, 0.30f,     160,  0.065f},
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
inline double StrikeMs(const StrikeLook& l) { return l.sparks ? std::max<double>(l.ms, kStrikeSparkMs) : l.ms; }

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

// The sparks `ms` after the hit at cx,cy: streaks along their path, white-hot at first, gone one by one.
inline void StrikeSparks(const StrikeLook& l, const StrikeTone& tone, uint32_t seed, double ms, double cx, double cy, float angle, float scale,
                         std::vector<Glow>* out) {
  using namespace block_detail;
  const double t = ms / 1000.0;
  if (t <= 0) return;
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

}  // namespace pstf::tbc
