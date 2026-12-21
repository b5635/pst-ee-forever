// SPDX-License-Identifier: GPL-2.0-or-later
// Turn-based attack die (`[tbc] dice_panel`), pure: when it spins, when it lands, its pose, its colour and
// its text. Display only: the engine rolls and resolves the attack exactly as without it (it is told the
// result afterwards by the roll hook); nothing here waits or holds a creature.
//
// Timeline: the die starts spinning when a combatant's attack animation begins (its sequence turns to an
// attack: walking or running up to the target never spins it), keeps spinning until the engine's roll arrives, then settles on the natural
// face (speed carried on, no jump) and shows "[d20] + mod = total". A roll with no spin before it (an
// attack of opportunity, a reaction) settles at once, as if it had spun kQuickMs. A spin whose swing went away without a roll
// (target died, action cleared) fades out.
// A hit the engine does not roll for (the target is helpless: held, unconscious) leaves the die still, no number up:
// "Guaranteed hit" and why.
//
// Placement: above the bottom bar's left end, right of the BG3 portrait column and its status icons
// (with 8 party members the column runs down to the bar), so the panel never covers a portrait.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

#include "modules/rolls/die3d.h"
#include "core/text_en.h"

namespace pstf::tbc {

namespace ad = rolls::die3d;

using DieColors = ad::Colors;
enum class DieLook { Plain, CritHit, CritMiss };
// Light brown bone die; gold for a critical hit; blood red for a critical miss (natural 1).
inline const DieColors& DieColorsOf(DieLook l) {
  static const DieColors plain{{112, 78, 46}, {255, 232, 196}, {34, 20, 8}, {250, 238, 214}, {226, 204, 164}};
  static const DieColors gold{{150, 112, 24}, {255, 246, 190}, {48, 30, 0}, {255, 250, 226}, {255, 222, 120}};
  static const DieColors red{{120, 18, 14}, {255, 150, 128}, {30, 2, 0}, {255, 226, 214}, {236, 96, 80}};
  return l == DieLook::CritHit ? gold : l == DieLook::CritMiss ? red : plain;
}
// A natural 1 is a critical miss; a natural 20 or a hit the engine made critical is a critical hit.
inline DieLook AttackDieLook(int roll, bool crit) {
  if (roll == 1) return DieLook::CritMiss;
  if (roll == 20 || crit) return DieLook::CritHit;
  return DieLook::Plain;
}

// The text right of the die: "+ 3 = 17" (the die shows the natural roll), "- 2 = 12", "+ 0 = 14".
inline std::string DieEquation(int roll, int total) {
  const int mod = total - roll;
  char b[48];
  std::snprintf(b, sizeof b, "%s %d = %d", mod < 0 ? "-" : "+", mod < 0 ? -mod : mod, total);
  return b;
}
// The verdict under it. outcome: 0 as rolled, 1 blocked, 2 takedown (hit, no damage).
inline std::string DieVerdict(int roll, bool success, bool crit, int outcome, int needs) {
  if (outcome == 1) return Tx(T::die_blocked);
  if (outcome == 2) return roll == 20 ? Tx(T::die_crit_takedown) : Tx(T::die_takedown);
  if (roll == 1) return Tx(T::ct_crit_miss);
  if (success && (roll == 20 || crit)) return Tx(T::ct_crit_hit);
  return Txf(success ? T::die_hit_needs : T::die_miss_needs, {std::to_string(needs)});
}

// A hit without a roll: the big line and the small one.
inline const char* SureText() { return Tx(T::die_sure); }
constexpr double kSurePoseMs = 60;
inline const char* SureReason(bool helpless) { return helpless ? Tx(T::die_helpless) : Tx(T::die_no_roll); }

// --- motion ----------------------------------------------------------------------------------------
constexpr double kSpinW1 = 0.0150, kSpinW2 = 0.0062;  // rad/ms about the throw's two axes

inline ad::M3 Transpose(const ad::M3& m) {
  return {{{m.r[0].x, m.r[1].x, m.r[2].x}, {m.r[0].y, m.r[1].y, m.r[2].y}, {m.r[0].z, m.r[1].z, m.r[2].z}}};
}
// Axis and angle (0..pi) of a rotation.
inline void AxisAngleOf(const ad::M3& q, ad::V3* axis, double* angle) {
  double c = (q.r[0].x + q.r[1].y + q.r[2].z - 1) / 2;
  c = c > 1 ? 1 : (c < -1 ? -1 : c);
  *angle = std::acos(c);
  const ad::V3 v{q.r[2].y - q.r[1].z, q.r[0].z - q.r[2].x, q.r[1].x - q.r[0].y};
  const double n = ad::Len(v);
  if (n > 1e-6) {
    *axis = v * (1.0 / n);
    return;
  }
  if (*angle < 1e-6) {
    *axis = {0, 0, 1};
    return;
  }
  // a half turn: the axis from the diagonal (q = 2aa^T - I), signs from the largest component's row
  const double xx = std::sqrt(std::max(0.0, (q.r[0].x + 1) / 2)), yy = std::sqrt(std::max(0.0, (q.r[1].y + 1) / 2)),
               zz = std::sqrt(std::max(0.0, (q.r[2].z + 1) / 2));
  if (xx >= yy && xx >= zz) *axis = {xx, q.r[0].y / (2 * xx), q.r[0].z / (2 * xx)};
  else if (yy >= zz) *axis = {q.r[0].y / (2 * yy), yy, q.r[1].z / (2 * yy)};
  else *axis = {q.r[0].z / (2 * zz), q.r[1].z / (2 * zz), zz};
  *axis = ad::Norm(*axis);
}
// The spinning die `ms` after its spin began (no result known yet).
inline ad::M3 SpinPose(double ms, const ad::Throw& th) {
  return ad::Mul(ad::Mul(ad::AxisAngle(th.axis1, kSpinW1 * ms), ad::AxisAngle(th.axis2, kSpinW2 * ms)), ad::RestPose(20));
}
// Settling: from the spin pose at the landing to the natural's rest pose, eased out so it leaves at about the
// spin's own speed and stops on the face. Its length grows with the turn left (kSettleMin..kSettleMax ms).
constexpr double kSettleMin = 120, kSettleMax = 240;  // it stops right as the attack resolves
inline double SettleMs(const ad::M3& from, int nat) {
  ad::V3 ax;
  double ang = 0;
  AxisAngleOf(ad::Mul(ad::RestPose(nat), Transpose(from)), &ax, &ang);
  // ease out u' = 1 - (1 - u)^2 starts at 2 * angle / S rad/ms: match the spin's speed
  return std::clamp(2 * ang / (kSpinW1 + kSpinW2), kSettleMin, kSettleMax);
}
inline ad::M3 SettlePose(const ad::M3& from, int nat, double u) {
  u = u <= 0 ? 0 : (u >= 1 ? 1 : u);
  const ad::M3 rest = ad::RestPose(nat);
  if (u >= 1) return rest;
  ad::V3 ax;
  double ang = 0;
  AxisAngleOf(ad::Mul(rest, Transpose(from)), &ax, &ang);
  const double e = 1 - (1 - u) * (1 - u);
  return ad::Mul(ad::AxisAngle(ax, ang * e), from);
}

// --- the die's life --------------------------------------------------------------------------------
struct AttackDie {
  static constexpr uint32_t kQuickMs = 150;     // a roll with no spin before it settles as if it had spun this long
  static constexpr uint32_t kMaxSpinMs = 2500;  // a spin with no roll this long fades (the swing never came)
  static constexpr uint32_t kGiveUpMs = 700;    // a spin with no swing seen this long fades (no roll came)
  static constexpr uint32_t kShowMs = 2400;     // the result stays after it settled ...
  static constexpr uint32_t kFadeMs = 350;      // ... then fades
  static constexpr uint32_t kRespinMs = 500;    // a settled result stays at least this long before a new swing spins

  enum Phase : uint8_t { Idle, Spin, Result } phase = Idle;
  uint32_t spin_t0 = 0;    // spin start (GetTickCount)
  uint32_t land_t = 0;     // Result: when the settle begins
  uint32_t seen_t = 0;     // Spin: last time the swing was seen
  double settle_ms = kSettleMin;
  ad::Throw th = ad::MakeThrow(1);
  int32_t actor = -1, target = -1;
  int roll = 0, total = 0, needs = 0, outcome = 0;
  bool success = false, crit = false;
  bool sure = false;       // Result: no roll; the die lies still and the text says why
  bool sure_helpless = false;
  uint32_t fade_t = 0;     // Spin given up: fading since (0 = not)
  int32_t stalled = -1;    // gave up on this creature's swing (it never rolled): no new spin for it until it rolls
  int32_t armed = -1;      // its attack animation began: spins as soon as the die is free (while it still swings)

  // ms from t to now, signed: land_t lies ahead while a quick spin runs (unsigned it would wrap to ~49 days)
  static double Since(uint32_t now, uint32_t t) { return double(int32_t(now - t)); }
  bool Expired(uint32_t now) const { return phase == Result && Since(now, land_t) >= settle_ms + kShowMs + kFadeMs; }

  // Every tick: `who` (-1 none) is in its attack animation at `at` right now; `starting` = that animation began
  // this tick (its sequence turned to an attack). Only a beginning arms a spin: a creature that merely holds an
  // attack order (walking, running up, waiting between swings) never spins the die. A swing that begins while
  // the last result is still on show spins once the result has stood kRespinMs, if it is still swinging.
  void Swinging(uint32_t now, int32_t who, int32_t at, bool starting) {
    if (phase == Spin && fade_t && Since(now, fade_t) >= kFadeMs) phase = Idle;  // a faded spin is gone
    if (Expired(now)) phase = Idle;
    if (who != armed) armed = -1;
    if (who == -1) {
      if (phase == Spin && !fade_t && Since(now, seen_t) >= kGiveUpMs) fade_t = now;
      if (phase == Spin && !fade_t && Since(now, spin_t0) >= kMaxSpinMs) fade_t = now, stalled = actor;
      return;
    }
    if (who != stalled) stalled = -1;  // another creature swings: the stalled one may spin again later
    if (starting && who != stalled) armed = who;
    const bool free = phase == Idle || (phase == Result && Since(now, land_t) >= settle_ms + kRespinMs) ||
                      (phase == Spin && fade_t);
    if (armed == who && free) {
      armed = -1;
      phase = Spin;
      spin_t0 = now;
      seen_t = now;
      fade_t = 0;
      actor = who, target = at;
      th = ad::MakeThrow(now * 2654435761u + 0x7A11u);
    } else if (phase == Spin && !fade_t && who == actor) {
      seen_t = now;
      target = at;
      if (Since(now, spin_t0) >= kMaxSpinMs) fade_t = now, stalled = actor;
    }
  }
  // The engine rolled: settle on it at once (never later than the attack's own resolution).
  void Rolled(uint32_t now, int32_t who, int32_t at, int nat, int tot, int need, bool ok, bool is_crit, int out) {
    if (phase != Spin || fade_t) {
      spin_t0 = now - kQuickMs;
      th = ad::MakeThrow(now * 2654435761u + 0x51EDu);
    }
    land_t = now;
    phase = Result;
    fade_t = 0;
    stalled = -1;
    armed = -1;
    sure = false;
    actor = who, target = at;
    roll = nat < 1 ? 1 : (nat > 20 ? 20 : nat), total = tot, needs = need;
    success = ok, crit = is_crit, outcome = out;
    settle_ms = std::ceil(SettleMs(SpinPose(double(land_t - spin_t0), th), roll));  // whole ms: Settled and FrameAt agree
  }

  // The engine will hit, or just did, without a roll: the text shows at once.
  void Sure(uint32_t now, int32_t who, int32_t at, bool helpless) {
    phase = Result;
    land_t = now;
    settle_ms = 0;
    fade_t = 0;
    stalled = armed = -1;
    actor = who, target = at;
    roll = total = needs = outcome = 0;
    success = sure = true, crit = false;
    sure_helpless = helpless;
  }

  bool Visible() const { return phase != Idle; }
  // Settled: the face is up and the text shows.
  bool Settled(uint32_t now) const { return phase == Result && Since(now, land_t) >= settle_ms; }
  double Alpha(uint32_t now) const {
    if (phase == Spin && fade_t) return std::max(0.0, 1.0 - Since(now, fade_t) / kFadeMs);
    if (phase != Result || Since(now, land_t) < 0) return phase == Idle ? 0.0 : 1.0;
    const double t = Since(now, land_t) - settle_ms - kShowMs;
    return t <= 0 ? 1.0 : std::max(0.0, 1.0 - t / kFadeMs);
  }
  DieLook Look(uint32_t now) const { return Settled(now) && !sure ? AttackDieLook(roll, crit) : DieLook::Plain; }

  ad::Frame FrameAt(uint32_t now) const {
    ad::Frame fr;
    fr.front_face = -1;  // spinning: every face its own small number
    if (sure) {  // always the same pose, on an edge: it shows no result
      fr.pose = SpinPose(kSurePoseMs, ad::MakeThrow(1));
      return fr;
    }
    if (phase == Spin || (phase == Result && Since(now, land_t) < 0)) {
      fr.pose = SpinPose(Since(now, spin_t0), th);
      return fr;
    }
    const ad::M3 from = SpinPose(double(land_t - spin_t0), th);
    const double ms = Since(now, land_t);
    fr.pose = SettlePose(from, roll, ms / settle_ms);
    if (ms >= settle_ms) {
      fr.front_face = ad::FaceOf(roll);
      fr.front_text = roll;
      fr.scale = 1 + 0.14 * ad::Bump(ms, settle_ms - 30, 240);  // a small pop as it lands
    }
    return fr;
  }
};

// --- placement -------------------------------------------------------------------------------------
struct DieRect {
  int x = 0, y = 0, w = 0, h = 0;
};
// The die is drawn big enough that its face number is as tall as the 26 pt equation beside it (die_draw.cpp: radius
// = 52/150 of the box. Measured in game: box 88 gave
// a 7 px number next to 13 px digits, so box 168). Its centre is on the equation row's centre; the verdict sits under.
constexpr int kDieBox = 126;  // 3/4 of the 168 that matched 26 pt digits: the equation is 20 pt
constexpr int kDieRadius = 52 * kDieBox / 150;              // 43 UI px
constexpr int kDieReach = kDieRadius * 114 / 100 + 1;       // with the landing pop (scale 1.14)
constexpr int kDieTitleH = 22;                              // the "X attacks Y" line at the top
constexpr int kDieCx = 6 + kDieReach, kDieCy = kDieTitleH + 2 + kDieReach;  // from the panel's top left
constexpr int kDieTextX = kDieCx + kDieReach + 12;          // the equation and verdict start here
constexpr int kDieSumH = 30;                                // equation row (20 pt), centred on kDieCy
constexpr int kDiePanelW = kDieTextX + 150, kDiePanelH = kDieCy + kDieReach + 4, kDieBarH = 85;
// The BG3 portrait column (ui_layout.h pstfPortRect) with its status icons (hud.cpp pstfStatusLayout:
// `per` icons of `icon_px` + 3 px gap right of the portrait): its right edge in UI px.
inline int PortraitColumnRight(int icon_px, int per) { return 4 + kDieBarH + 4 + per * (icon_px + 3) - 3; }
// The panel above the bottom bar's left end (bar 1024 wide, centred), right of the portrait column with BG3.
// bar_top: the UI y of the bar's top (BG3 sh - 85; the classic layout's hotbar rows sit higher).
inline DieRect DiePanelRect(int sw, int sh, bool bg3, int icon_px, int per, int bar_top) {
  (void)sh;
  DieRect r;
  r.w = kDiePanelW, r.h = kDiePanelH;
  const int bar_left = std::max(0, (sw - 1024) / 2);
  r.x = bar_left + 8;
  if (bg3) r.x = std::max(r.x, PortraitColumnRight(icon_px, per) + 12);
  r.y = bar_top - 8 - r.h;
  return r;
}

}  // namespace pstf::tbc
