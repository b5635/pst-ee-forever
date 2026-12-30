// SPDX-License-Identifier: GPL-2.0-or-later
// Pure camera-follow math for [tbc] camera_follow (tbc_module.cpp CameraStep). No engine access, so it
// is testable without the game (tests/unit/test_logic.cpp).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace pstf::tbc {

// The view centre following a creature, in world points. While the camera is off the creature it eases
// toward it with a real-time constant (f = 1 - exp(-dt/tau), GemRB's SmoothCamera): the same gap closes
// in the same wall-clock time at any frame rate. The position is kept in floating point: truncating each
// step to whole pixels stalls the camera on short steps (a 1.3 px gap times f = 0.2 is 0 px) and makes it
// lurch on the next frame. Once within lock_px of the creature it locks on: from then on the view centre
// IS the creature's shown position, so the creature stands still on screen while it walks and the world
// glides under it (any lag at all shows as the creature wobbling against the view).
struct CameraEase {
  double x = 0.0, y = 0.0;  // current view centre
  bool locked = false;

  void Reset(int cx, int cy) {
    x = cx;
    y = cy;
    locked = false;
  }

  // Move dt_ms of real time toward (tx, ty).
  void Step(int tx, int ty, double dt_ms, double tau_ms, double lock_px) {
    if (!locked) {
      if (dt_ms <= 0.0) return;
      const double f = tau_ms > 0.0 ? 1.0 - std::exp(-dt_ms / tau_ms) : 1.0;
      x += (tx - x) * f;
      y += (ty - y) * f;
      if (std::fabs(tx - x) > lock_px || std::fabs(ty - y) > lock_px) return;
      locked = true;
    }
    x = tx;
    y = ty;
  }

  int X() const { return static_cast<int>(std::floor(x + 0.5)); }
  int Y() const { return static_cast<int>(std::floor(y + 0.5)); }

  // A target this far off the centre is shown at once: no easing across half an area.
  bool Distant(int tx, int ty, int reach) const {
    const double dx = tx - x, dy = ty - y;
    return dx * dx + dy * dy > static_cast<double>(reach) * static_cast<double>(reach);
  }
};

// --- [tbc] camera_action: an attack, a spell or an item use shows who does it and whom it is aimed at ---
struct ViewRect {
  double l = 0.0, t = 0.0, r = 0.0, b = 0.0;
  bool Holds(const ViewRect& o) const { return o.l >= l && o.t >= t && o.r <= r && o.b <= b; }
  bool Empty() const { return r <= l || b <= t; }
  bool Meets(const ViewRect& o) const { return l < o.r && o.l < r && t < o.b && o.t < b; }
};

// What has to be seen of a creature with its feet at x, y (world px): head room for the text over it, a little ground
// under it. A bare point on the ground (height 0) gets a small patch.
inline ViewRect BodyRect(double x, double y, double height) {
  if (height <= 0.0) return {x - 30.0, y - 24.0, x + 30.0, y + 24.0};
  return {x - 30.0, y - height - 16.0, x + 30.0, y + 12.0};
}

// In plain sight: the body itself (BodyRect without the room round it) is on the screen and behind none of the HUD's pieces.
// The view never moves for a creature that is.
template <class Rects>
bool InSight(const ViewRect& body, const ViewRect& view, const Rects& hud) {
  const ViewRect core{body.l + 16.0, body.t + 16.0, body.r - 16.0, body.b - 12.0};
  if (!view.Holds(core)) return false;
  for (const ViewRect& h : hud)
    if (h.Meets(core)) return false;
  return true;
}

// How far the view moves along one axis so that [lo, hi] sits in the middle of the free stretch. Longer than that: the
// target's end is the one that stays in view.
inline double FrameShift(double actor_lo, double actor_hi, double target_lo, double target_hi, double free_lo, double free_hi) {
  const double lo = std::min(actor_lo, target_lo), hi = std::max(actor_hi, target_hi);
  if (hi - lo <= free_hi - free_lo) return (lo + hi - free_lo - free_hi) / 2.0;
  return target_lo + target_hi > actor_lo + actor_hi ? target_hi - free_hi : target_lo - free_lo;
}

// free: the part of the world shown now that no HUD covers. False: both are in it already, the view stays. Else how far
// the view has to move.
inline bool FrameBoth(const ViewRect& actor, const ViewRect& target, const ViewRect& free, double* dx, double* dy) {
  *dx = *dy = 0.0;
  if (free.Empty() || (free.Holds(actor) && free.Holds(target))) return false;
  *dx = FrameShift(actor.l, actor.r, target.l, target.r, free.l, free.r);
  *dy = FrameShift(actor.t, actor.b, target.t, target.b, free.t, free.b);
  return true;
}

// Once per action and target of a turn, so the player can scroll away from it. The engine writes the action a tick before
// its target: the first tick may still show the target of the order before.
struct ActionShot {
  uint16_t action = 0;
  int32_t target = -1;
  int x = -1, y = -1;
  uint32_t ticks = 0;
  bool done = false;
  bool Due(uint16_t a, int32_t to, int px, int py) {
    if (a != action || to != target || px != x || py != y) action = a, target = to, x = px, y = py, ticks = 0, done = false;
    return ++ticks >= 2 && !done;
  }
};

}  // namespace pstf::tbc
