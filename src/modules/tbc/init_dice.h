// SPDX-License-Identifier: GPL-2.0-or-later
// Initiative dice (`[tbc] initiative_dice`), pure: at a fight's start every combatant's d10 is thrown in from off
// screen, all from one side as a hand would throw them, tumbles through the air, bounces, sometimes knocks into
// another die, rolls and comes to rest on a spot of the screen (scattered, as in the reference clip) showing the
// roll the fight already made. Display only: the order, the rolls and the first turn are the
// Director's, nothing waits for the dice.
//
// How it lands on the right number: the throw is simulated whole first (positions, height, the turn of each
// step), then the starting pose is chosen as turn(end)^T * rest, so the free tumble ends exactly on the roll's
// face. No correction, no snap. Nothing else about the landing is tidy: each die comes to rest turned its own
// way about the vertical (kRestSpin), is thrown a little short or long (kThrowError), and knocks change where it ends.
//
// Timeline (ms from the first drawn frame): banner pop kBannerPopMs, dice fall from kEnterMs (each up to
// kStaggerMs later), the last one stops, kHoldMs later everything fades over kFadeMs, and only then the initiative
// portraits show.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "modules/rolls/d10.h"
#include "modules/tbc/attack_die.h"

namespace pstf::tbc {

namespace d10 = rolls::d10;

// --- looks -----------------------------------------------------------------------------------------
// Materials the die shader knows (engine/die_draw.cpp kFs u_mat).
enum class DieMat { Bone = 0, Ink = 1, Fire = 2, Metal = 3, Gem = 4, Smoke = 5 };
struct InitDieStyle {
  ad::Colors c;  // face, highlight, number outline/fill, edge line (0..255)
  DieMat mat = DieMat::Bone;
  double accent[3] = {0, 0, 0};  // the material's second colour (veins, flame tips, smoke, sparkle)
  const char* name = "";         // for the log
  double speck = 0.35;           // glitter flecks in the resin
};

// One look per companion, from who they are; red for every foe, bone for anyone else on the party's side.
inline const InitDieStyle& InitStyleFor(const std::string& script_name, bool protagonist, bool foe) {
  // Resin dice as in the reference clip: saturated colour, glitter flecks, white numbers with a dark outline, thin
  // light edges. Fields: face, highlight, number outline, number fill, edge line; material; accent; name; glitter.
  // Nameless One: amber resin with dark tattoo ink running through it
  static const InitDieStyle tno{{{198, 100, 34}, {255, 226, 170}, {20, 8, 2}, {252, 248, 240}, {255, 214, 160}}, DieMat::Ink,
                                {52, 20, 30}, "tattooed amber", 0.25};
  // Morte: green, speckled like old bone
  static const InitDieStyle morte{{{44, 128, 60}, {210, 255, 200}, {6, 24, 8}, {250, 255, 246}, {200, 250, 190}}, DieMat::Bone,
                                  {190, 255, 180}, "green", 0.45};
  // Dak'kon: dark teal stone with the karach blade's flecks
  static const InitDieStyle dakkon{{{40, 92, 88}, {200, 255, 240}, {4, 16, 14}, {246, 255, 252}, {170, 230, 214}}, DieMat::Gem,
                                   {150, 255, 220}, "karach", 0.6};
  // Annah: black, with crimson smoke through it (never the foes' red)
  static const InitDieStyle annah{{{38, 30, 36}, {236, 180, 180}, {6, 2, 4}, {255, 244, 240}, {210, 120, 116}}, DieMat::Smoke,
                                  {176, 30, 34}, "crimson smoke", 0.3};
  // Fall-from-Grace: violet galaxy, many stars
  static const InitDieStyle grace{{{84, 44, 150}, {236, 210, 255}, {16, 4, 32}, {252, 248, 255}, {210, 180, 255}}, DieMat::Gem,
                                  {255, 236, 255}, "violet galaxy", 1.0};
  // Nordom: gold, brushed, with machine lines
  static const InitDieStyle nordom{{{186, 138, 44}, {255, 246, 200}, {34, 20, 2}, {255, 252, 236}, {255, 230, 150}}, DieMat::Metal,
                                   {96, 62, 16}, "gold", 0.15};
  // Ignus: ember swirl
  static const InitDieStyle ignus{{{176, 46, 10}, {255, 230, 160}, {30, 4, 0}, {255, 250, 230}, {255, 190, 110}}, DieMat::Fire,
                                  {255, 206, 70}, "ember", 0.2};
  // Vhailor: dark armour grey
  static const InitDieStyle vhailor{{{70, 78, 92}, {230, 238, 250}, {8, 10, 14}, {248, 250, 252}, {196, 206, 222}}, DieMat::Metal,
                                    {26, 28, 36}, "steel", 0.15};
  // every foe: deep red marbled resin
  static const InitDieStyle enemy{{{150, 22, 30}, {255, 170, 160}, {24, 2, 4}, {255, 246, 244}, {255, 150, 150}}, DieMat::Smoke,
                                  {74, 6, 14}, "red", 0.35};
  // anyone else on the party's side: bone
  static const InitDieStyle ally{{{188, 164, 120}, {255, 246, 220}, {30, 20, 8}, {255, 252, 244}, {255, 240, 210}}, DieMat::Bone,
                                 {255, 250, 230}, "bone", 0.25};
  if (foe) return enemy;
  std::string s;
  for (char ch : script_name)
    if (ch != ' ' && ch != '\'' && ch != '-' && ch != '_') s += static_cast<char>(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch);
  if (protagonist || s == "protagonist" || s == "namelessone" || s == "player1") return tno;
  if (s == "morte") return morte;
  if (s == "dakkon") return dakkon;
  if (s == "annah") return annah;
  if (s == "grace" || s == "fallfromgrace") return grace;
  if (s == "nordom") return nordom;
  if (s == "ignus") return ignus;
  if (s == "vhailor") return vhailor;
  return ally;
}

// --- timeline --------------------------------------------------------------------------------------
// From the reference clip at 30 fps: the banner pops, ~0.3 s later the dice come in, one after another over ~0.25 s,
// bounce and roll, and lie still about half a second later; then they all lie there a good second.
constexpr double kBannerPopMs = 180;  // banner: from 115 % size and clear to its place, opaque
constexpr double kEnterMs = 250;      // the first die is thrown
constexpr double kStaggerMs = 250;    // each die starts up to this much later
constexpr double kHoldMs = 1200;      // all dice still: time to read them
constexpr double kFadeMs = 350;       // dice and banner fade; the portraits show after it
constexpr double kLabelDelayMs = 120; // the owner's name under a die after it stops
constexpr double kMaxSimMs = 3200;    // a die still moving then just stops (cannot happen with these numbers)
constexpr int kInitDiceMax = 16;      // dice at once (UI labels PSTF_INIT); more combatants get the floating text

// --- physics (UI px and ms; scaled by the die radius r) -------------------------------------------------
struct InitDieSpec {
  int32_t id = -1;
  int roll = 1;           // the d10 the fight rolled (1..10)
  double tx = 0, ty = 0;  // about where it should come to rest (UI px, y down)
  uint32_t seed = 1;
};

struct InitSample {
  float x = 0, y = 0, z = 0;  // position (UI px) and height over the floor (px)
  ad::M3 turn;                // rotation since the throw (pose = turn * start pose)
};

struct InitSimDie {
  int32_t id = -1;
  int roll = 1;
  double start_ms = 0;  // thrown (off screen)
  ad::M3 rest;          // its pose at rest: the roll on top, turned its own way
  double stop_ms = 0;   // last moved
  ad::M3 start_pose;    // turn(end)^T * rest
  std::vector<InitSample> s;  // every kSampleMs from 0 (before start_ms: up where it starts)
};

// A sound the throw makes: one die landing or a hard knock between two (the landing recording carries its own
// bounces and roll), or several landing together (a handful's recording). strength = impact speed, px/ms at r = 50.
enum class InitSoundKind { Landing = 0, Many = 1 };
struct InitSound {
  double ms = 0;
  InitSoundKind kind = InitSoundKind::Landing;
  double strength = 0;
  int die = 0;
};

struct InitDieAt {
  double x = 0, y = 0, z = 0;
  ad::M3 pose;
  bool stopped = false;
};

class InitThrow {
 public:
  static constexpr double kStepMs = 2, kSampleMs = 8;

  // sw, sh: the UI's size; r: die radius (UI px). Each die is thrown at (about) its spot from off screen.
  void Simulate(const std::vector<InitDieSpec>& specs, double sw, double sh, double r, uint32_t seed) {
    dice_.clear();
    sounds_.clear();
    settle_ms_ = 0, knocks_ = 0;
    r_ = r, sw_ = sw, sh_ = sh;
    uint32_t rs = seed ? seed : 0x9E3779B9u;
    auto rnd = [&rs]() {
      rs ^= rs << 13, rs ^= rs >> 17, rs ^= rs << 5;
      return double(rs) / 4294967296.0;
    };
    const double rc = kContact * r;
    const int side = static_cast<int>(rnd() * 4) % 4;  // left, right, bottom, top: one hand throws them all
    side_ = side;
    std::vector<Body> b;
    for (const auto& sp : specs) {
      Body o;
      o.id = sp.id;
      o.roll = sp.roll < 1 ? 1 : (sp.roll > 10 ? 10 : sp.roll);
      o.start = kEnterMs + rnd() * kStaggerMs;
      // thrown from off screen on the throw's side, from about level with its spot (a hand's spread), in an arc
      double sx = 0, sy = 0;
      const double spread = (rnd() * 2 - 1) * kHandSpread;
      if (side == 0) sx = -kOffScreen * r, sy = sp.ty + spread * sh;
      else if (side == 1) sx = sw + kOffScreen * r, sy = sp.ty + spread * sh;
      else if (side == 2) sx = sp.tx + spread * sw, sy = sh + kOffScreen * r;
      else sx = sp.tx + spread * sw, sy = -kOffScreen * r;
      const double ex = sp.tx - sx, ey = sp.ty - sy, dist = std::sqrt(ex * ex + ey * ey);
      o.z = kThrowZ * r;
      o.vz = kThrowVz * r / 50;
      const double v = SpeedFor(dist * (1 - kThrowError + 2 * kThrowError * rnd()), o.z, o.vz, r);
      o.x = sx, o.y = sy;
      o.vx = ex / dist * v, o.vy = ey / dist * v;
      o.wx = (rnd() * 2 - 1), o.wy = (rnd() * 2 - 1), o.wz = (rnd() * 2 - 1);
      const double wl = std::sqrt(o.wx * o.wx + o.wy * o.wy + o.wz * o.wz) + 1e-9, w = (0.030 + 0.020 * rnd()) * 50 / r;
      o.wx *= w / wl, o.wy *= w / wl, o.wz *= w / wl;
      o.rest = ad::Mul(ad::AxisAngle({0, 0, 1}, (rnd() * 2 - 1) * kRestSpin), d10::RestPose(o.roll));
      o.turn = ad::Identity();
      b.push_back(o);
    }
    const int n = static_cast<int>(b.size());
    for (auto& o : b) {
      InitSimDie d;
      d.id = o.id, d.roll = o.roll, d.start_ms = o.start, d.rest = o.rest;
      dice_.push_back(d);
    }
    double t = 0;
    int k = 0;
    const int every = static_cast<int>(kSampleMs / kStepMs);
    for (; t <= kMaxSimMs; t += kStepMs, ++k) {
      if (k % every == 0)
        for (int i = 0; i < n; ++i) dice_[i].s.push_back({float(b[i].x), float(b[i].y), float(b[i].z), b[i].turn});
      bool all_still = true;
      for (int i = 0; i < n; ++i) {
        Body& o = b[i];
        if (t < o.start) {
          all_still = false;
          continue;
        }
        if (!o.still) {
          Step(&o, kStepMs, r, t, &sounds_, i);
          all_still = false;
          dice_[i].stop_ms = t + kStepMs;
        }
        // once wholly on screen, the screen's edges hold it
        if (!o.inside && o.x > rc && o.x < sw - rc && o.y > rc && o.y < sh - rc) o.inside = true;
        if (o.inside) {
          if (o.x < rc) o.x = rc, o.vx = std::fabs(o.vx) * kWallBounce, o.still = false;
          if (o.x > sw - rc) o.x = sw - rc, o.vx = -std::fabs(o.vx) * kWallBounce, o.still = false;
          if (o.y < rc) o.y = rc, o.vy = std::fabs(o.vy) * kWallBounce, o.still = false;
          if (o.y > sh - rc) o.y = sh - rc, o.vy = -std::fabs(o.vy) * kWallBounce, o.still = false;
        }
      }
      // dice near the floor knock into each other
      for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j) {
          Body &p = b[i], &q = b[j];
          if (t < p.start || t < q.start || p.z > r || q.z > r) continue;
          const double ex = q.x - p.x, ey = q.y - p.y, d = std::sqrt(ex * ex + ey * ey);
          if (d >= 2 * rc || d < 1e-6) continue;
          const double nx = ex / d, ny = ey / d, push = (2 * rc - d) / 2;
          p.x -= nx * push, p.y -= ny * push, q.x += nx * push, q.y += ny * push;
          const double vn = (q.vx - p.vx) * nx + (q.vy - p.vy) * ny;
          if (vn < 0) {
            const double jn = -(1 + kDiceBounce) * vn / 2;
            p.vx -= jn * nx, p.vy -= jn * ny, q.vx += jn * nx, q.vy += jn * ny;
            const double vt = (q.vx - p.vx) * -ny + (q.vy - p.vy) * nx;  // a glancing knock spins them
            p.wz += vt / r * 0.5, q.wz -= vt / r * 0.5;
            ++knocks_;
            const double hit = -vn * 50 / r;  // a hard knock clacks like a die hitting the floor
            if (hit >= kKnockSound) sounds_.push_back({t, InitSoundKind::Landing, hit, i});
          }
          p.still = q.still = false;
        }
      if (all_still && t > kEnterMs + kStaggerMs) break;
    }
    for (int i = 0; i < n; ++i) {
      dice_[i].s.push_back({float(b[i].x), float(b[i].y), float(b[i].z), b[i].turn});
      dice_[i].start_pose = ad::Mul(Transpose(b[i].turn), b[i].rest);
      settle_ms_ = std::max(settle_ms_, dice_[i].stop_ms);
    }
    sim_ms_ = t;
    std::stable_sort(sounds_.begin(), sounds_.end(), [](const InitSound& a, const InitSound& b) { return a.ms < b.ms; });
  }

  const std::vector<InitSimDie>& Dice() const { return dice_; }
  const std::vector<InitSound>& Sounds() const { return sounds_; }  // each die's landing, in time order
  double SettleMs() const { return settle_ms_; }  // the last die stops
  double EndMs() const { return settle_ms_ + kHoldMs + kFadeMs; }
  double FadeStartMs() const { return settle_ms_ + kHoldMs; }
  int Knocks() const { return knocks_; }
  double Radius() const { return r_; }
  int Side() const { return side_; }  // where the hand threw from: 0 left, 1 right, 2 bottom, 3 top

  // Die i at `ms`: its sample there (positions linear, the turn interpolated along its axis).
  InitDieAt At(size_t i, double ms) const {
    InitDieAt a;
    const InitSimDie& d = dice_[i];
    if (d.s.empty()) return a;
    const double f = std::max(0.0, ms) / kSampleMs;
    size_t k = static_cast<size_t>(f);
    if (k + 1 >= d.s.size()) {
      const InitSample& e = d.s.back();
      a.x = e.x, a.y = e.y, a.z = e.z;
      a.pose = ad::Mul(e.turn, d.start_pose);
      a.stopped = true;
      return a;
    }
    const double u = f - double(k);
    const InitSample &p = d.s[k], &q = d.s[k + 1];
    a.x = p.x + (q.x - p.x) * u, a.y = p.y + (q.y - p.y) * u, a.z = p.z + (q.z - p.z) * u;
    ad::V3 ax;
    double ang = 0;
    AxisAngleOf(ad::Mul(q.turn, Transpose(p.turn)), &ax, &ang);
    a.pose = ad::Mul(ad::Mul(ad::AxisAngle(ax, ang * u), p.turn), d.start_pose);
    a.stopped = ms >= d.stop_ms;
    return a;
  }
  // Has die i started to fall (before that it is not drawn)?
  bool Started(size_t i, double ms) const { return ms >= dice_[i].start_ms; }

  // Whole fade (1 = shown) at `ms`.
  double Alpha(double ms) const {
    if (ms <= FadeStartMs()) return 1;
    return std::max(0.0, 1 - (ms - FadeStartMs()) / kFadeMs);
  }

 private:
  static constexpr double kGravity = 0.016;      // px/ms^2 at r = 50
  static constexpr double kThrowZ = 2.5;         // height it leaves the hand at, radii
  static constexpr double kThrowVz = 0.35;       // px/ms upward at r = 50: a short arc
  static constexpr double kOffScreen = 1.6;      // starts this many radii past the edge
  static constexpr double kHandSpread = 0.12;    // starts within this share of the screen of level with its spot
  static constexpr double kThrowError = 0.10;    // thrown up to this share short of or past its spot
  static constexpr double kFloorBounce = 0.32;   // vertical speed kept per bounce
  static constexpr double kBounceKeep = 0.80;    // horizontal speed kept per bounce
  static constexpr double kRollDecel = 0.010;    // px/ms^2 at r = 50
  static constexpr double kStopV = 0.03;         // px/ms: it lies still
  static constexpr double kRestVz = 0.12;        // px/ms at r = 50: no more bounces
  static constexpr double kContact = 0.88;       // collision radius, radii
  static constexpr double kDiceBounce = 0.55;
  static constexpr double kWallBounce = 0.45;
  static constexpr double kKnockSound = 0.8;     // px/ms at r = 50: slower knocks make no sound
  static constexpr double kRestSpin = 2.6;       // rad: how far a die at rest may be turned either way

  struct Body {
    int32_t id = -1;
    int roll = 1;
    double start = 0, x = 0, y = 0, z = 0, vx = 0, vy = 0, vz = 0, wx = 0, wy = 0, wz = 0;
    bool still = false, floor = false, landed = false, inside = false;
    ad::M3 turn, rest;
  };

  static void Step(Body* o, double dt, double r, double t = 0, std::vector<InitSound>* ev = nullptr, int die = 0) {
    const double g = kGravity * r / 50, decel = kRollDecel * r / 50;
    if (!o->floor) {
      o->vz -= g * dt;
      o->z += o->vz * dt;
      if (o->z <= 0) {  // a bounce
        const double hit = -o->vz * 50 / r;
        if (ev && !o->landed) ev->push_back({t, InitSoundKind::Landing, hit, die});
        o->landed = true;
        o->z = 0;
        o->vz = -o->vz * kFloorBounce;
        o->vx *= kBounceKeep, o->vy *= kBounceKeep;
        // the floor grabs the tumble: most of the way to rolling
        const double rx = o->vy / (0.8 * r), ry = o->vx / (0.8 * r);
        o->wx = 0.35 * o->wx + 0.65 * rx, o->wy = 0.35 * o->wy + 0.65 * ry, o->wz *= 0.5;
        if (o->vz < kRestVz * r / 50) o->vz = 0, o->floor = true;
      }
    } else {
      const double v = std::sqrt(o->vx * o->vx + o->vy * o->vy);
      if (v <= decel * dt || v < kStopV) {
        o->vx = o->vy = 0;
        o->wx = o->wy = o->wz = 0;
        o->still = true;
        return;
      }
      const double k = (v - decel * dt) / v;
      o->vx *= k, o->vy *= k;
      // rolling: UI y is down, the die's y up: omega = z x v_die / rho = (vy, vx, 0) / rho
      o->wx = o->vy / (0.8 * r), o->wy = o->vx / (0.8 * r);
      o->wz *= 0.95;
    }
    o->x += o->vx * dt, o->y += o->vy * dt;
    const double w = std::sqrt(o->wx * o->wx + o->wy * o->wy + o->wz * o->wz);
    if (w > 1e-9) o->turn = ad::Mul(ad::AxisAngle({o->wx / w, o->wy / w, o->wz / w}, w * dt), o->turn);
  }

  // How far a lone die thrown from height z (upward speed vz) with sideways speed v gets before it stops.
  static double Travel(double v, double z, double vz, double r) {
    Body o;
    o.z = z, o.vz = vz, o.vx = v;
    for (double t = 0; t < kMaxSimMs && !o.still; t += kStepMs) Step(&o, kStepMs, r);
    return o.x;
  }
  static double SpeedFor(double dist, double z, double vz, double r) {  // bisection: travel grows with speed
    double lo = 0.0, hi = 14.0;
    for (int i = 0; i < 30; ++i) {
      const double mid = (lo + hi) / 2;
      (Travel(mid, z, vz, r) < dist ? lo : hi) = mid;
    }
    return (lo + hi) / 2;
  }

  std::vector<InitSimDie> dice_;
  std::vector<InitSound> sounds_;
  double r_ = 50, sw_ = 0, sh_ = 0, settle_ms_ = 0, sim_ms_ = 0;
  int knocks_ = 0, side_ = 0;
};

// Which landings to play: three or more within kManyMs are one handful's recording plus the two loudest singles over
// it, the rest each its own; at most kSoundBurst start within kSoundWindowMs (the mixer has 12 voices in vanilla).
// Returns {index into all, kind to play}.
constexpr double kManyMs = 90, kSoundWindowMs = 120;
constexpr int kSoundBurst = 5;
struct InitSoundPick {
  size_t i;
  InitSoundKind kind;
};
inline std::vector<InitSoundPick> PickSounds(const std::vector<InitSound>& all) {
  std::vector<InitSoundPick> out;
  for (size_t i = 0; i < all.size();) {
    size_t j = i;
    while (j < all.size() && all[j].ms - all[i].ms < kManyMs) ++j;
    std::vector<InitSoundPick> group;
    if (j - i >= 3) {
      std::vector<size_t> byLoud;
      for (size_t k = i; k < j; ++k) byLoud.push_back(k);
      std::stable_sort(byLoud.begin(), byLoud.end(), [&](size_t a, size_t b) { return all[a].strength > all[b].strength; });
      byLoud.resize(2);
      std::sort(byLoud.begin(), byLoud.end());
      group.push_back({i, InitSoundKind::Many});
      for (size_t k : byLoud) group.push_back({k, InitSoundKind::Landing});
    } else {
      for (size_t k = i; k < j; ++k) group.push_back({k, InitSoundKind::Landing});
    }
    for (const auto& g : group) {
      int recent = 0;
      for (const auto& o : out) recent += all[g.i].ms - all[o.i].ms < kSoundWindowMs;
      if (recent < kSoundBurst) out.push_back(g);
    }
    i = j;
  }
  return out;
}
// The override WAV for a sound (tools/make_dice_sounds.py, Kenney's CC0 Casino Audio): variant by `pick`.
inline std::string InitSoundRes(InitSoundKind k, uint32_t pick) {
  if (k == InitSoundKind::Many) return "PFDMNY" + std::to_string(1 + pick % 3);
  return "PFDTHR" + std::to_string(1 + pick % 4);
}

// Rest spots scattered over the whole screen, as in the clip (not by their owners): dart throwing with a minimum
// gap, kept clear of `avoid` (the banner, the bars). Deterministic for a seed.
struct InitSpot {
  double x = 0, y = 0;
};
struct InitRect {
  double x0, y0, x1, y1;
};
inline std::vector<InitSpot> InitScatterSpots(size_t n, double sw, double sh, double r, uint32_t seed,
                                              const std::vector<InitRect>& avoid) {
  uint32_t rs = seed ? seed : 0x9E3779B9u;
  auto rnd = [&rs]() {
    rs ^= rs << 13, rs ^= rs >> 17, rs ^= rs << 5;
    return double(rs) / 4294967296.0;
  };
  const double m = 1.15 * r;
  std::vector<InitSpot> s;
  auto clear = [&](double x, double y) {  // distance to the nearest die or avoided rect
    double best = 1e9;
    for (const auto& p : s) best = std::min(best, std::hypot(x - p.x, y - p.y) / 2.0);
    for (const auto& a : avoid) {
      const double dx = std::max({a.x0 - x, 0.0, x - a.x1}), dy = std::max({a.y0 - y, 0.0, y - a.y1});
      best = std::min(best, std::hypot(dx, dy));
    }
    return best;
  };
  for (size_t i = 0; i < n; ++i) {
    InitSpot pick{sw / 2, sh / 2};
    double best = -1;
    for (int k = 0; k < 60; ++k) {  // the candidate furthest from everything (blue noise), never in a row
      const double x = m + rnd() * std::max(1.0, sw - 2 * m), y = m + rnd() * std::max(1.0, sh - 2 * m);
      const double c = clear(x, y);
      if (c > best) best = c, pick = {x, y};
      if (c > 1.6 * r && k >= 12) break;
    }
    s.push_back(pick);
  }
  return s;
}

// The die's radius for a UI of height sh (the clip's dice are ~13 % of the screen's height across).
inline double InitDieRadius(double sh) { return std::clamp(sh * 0.063, 30.0, 72.0); }

// Drawn size and drop shadow for a die `z` px above the floor: nearer the camera = bigger, the shadow further off,
// wider and fainter.
struct InitLift {
  double scale, shadow_dx, shadow_dy, shadow_alpha, shadow_size;
};
inline InitLift LiftAt(double z, double r) {
  const double h = std::max(0.0, z) / r;
  return {1 + 0.07 * std::min(h, 8.0), r * 0.12 + z * 0.22, r * 0.22 + z * 0.32, 0.55 * (1 - 0.65 * std::min(h / 6, 1.0)),
          1.0 + 0.08 * std::min(h, 8.0)};
}

// The banner: size factor (1.15 -> 1 over the pop) and alpha.
inline double BannerScale(double ms) {
  if (ms >= kBannerPopMs) return 1;
  const double u = std::max(0.0, ms) / kBannerPopMs;
  return 1 + 0.15 * (1 - u) * (1 - u);
}
inline double BannerAlpha(double ms, double fade_start) {
  if (ms < 0) return 0;
  if (ms < kBannerPopMs * 0.6) return ms / (kBannerPopMs * 0.6);
  if (ms <= fade_start) return 1;
  return std::max(0.0, 1 - (ms - fade_start) / kFadeMs);
}

}  // namespace pstf::tbc
