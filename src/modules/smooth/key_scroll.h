// SPDX-License-Identifier: GPL-2.0-or-later
// Keyboard camera scrolling, pure rules (engine adapter: engine/key_scroll.cpp; evidence: symbols.h
// "Keyboard scrolling"). The engine moves the view by speed*ms/50 px across but only 0.75 of that up/down,
// diagonals 0.75 across / 0.5 up-down, and drops the sub-pixel rest every frame (so left/up also run a
// pixel a frame faster than right/down). Here: one speed in every direction (the engine's across speed),
// diagonals the same speed (1/sqrt 2 per axis), and the fraction carried to the next frame.
#pragma once
#include <cmath>

namespace pstf::smooth {

// Engine key-scroll direction (1 up, then clockwise to 8 up-left) -> unit step, screen axes (y down).
// false for 0 (none), 9 and anything else.
inline bool KeyScrollDir(int dir, double* dx, double* dy) {
  constexpr double d = 0.70710678118654752;
  static const double kX[9] = {0, 0, d, 1, d, 0, -d, -1, -d};
  static const double kY[9] = {0, -1, -d, 0, d, 1, d, 0, -d};
  if (dir < 1 || dir > 8) return false;
  *dx = kX[dir];
  *dy = kY[dir];
  return true;
}

// The engine's speed value with its slow-down (inf+0x2CC, 0..15) and zoom factor, NOT truncated to int:
// px per 50 ms.
inline double KeyScrollSpeed(unsigned speed, unsigned slow, float max_zoom_out, float zoom) {
  const unsigned s = slow ? speed * (15u - slow) / 15u : speed;
  const float f = (max_zoom_out / (max_zoom_out + 1.0f - zoom)) / max_zoom_out;
  return static_cast<double>(static_cast<float>(s) * f);
}

// The scroll keys held right now. The engine keeps one combined direction and ignores a press that does not
// fit it (lin CScreenWorld::OnKeyDown L3125..3214, keymap actions 189..192): with left held, up then down
// pressed while up is still down drops the down press, so letting go of up leaves left only; opposite keys
// do nothing. Here each of the four keys is held or not, and of two opposite keys the newer one wins.
enum KeyScrollKey { kScrollUp = 0, kScrollRight = 1, kScrollDown = 2, kScrollLeft = 3 };
struct KeyHeld {
  unsigned stamp[4] = {0, 0, 0, 0};  // press order, 0 = not held
  unsigned counter = 0;
  void Press(int k) {
    if (k >= 0 && k < 4 && !stamp[k]) stamp[k] = ++counter;
  }
  void Release(int k) {
    if (k >= 0 && k < 4) stamp[k] = 0;
  }
  bool Any() const { return stamp[0] || stamp[1] || stamp[2] || stamp[3]; }
  void Clear() { stamp[0] = stamp[1] = stamp[2] = stamp[3] = 0; }
  // Engine direction 0..8 (1 up, clockwise to 8 up-left).
  int Dir() const {
    const int v = stamp[kScrollUp] > stamp[kScrollDown] ? -1 : stamp[kScrollDown] ? 1 : 0;
    const int h = stamp[kScrollRight] > stamp[kScrollLeft] ? 1 : stamp[kScrollLeft] ? -1 : 0;
    static const int kDir[3][3] = {{8, 1, 2}, {7, 0, 3}, {6, 5, 4}};  // [v+1][h+1]
    return kDir[v + 1][h + 1];
  }
};

// Sub-pixel rest across frames. The rest is kept only while the view stays where we put it: anything else
// that moves the view (a click on the map, the lock camera, the follow camera, a load) starts it again.
struct KeyScroller {
  double rx = 0, ry = 0;
  int last_x = 0, last_y = 0;
  bool have = false;

  // Wanted integer view for this frame. ms = time since the previous frame.
  void Step(int view_x, int view_y, int dir, double speed, double ms, int* nx, int* ny) {
    if (!have || view_x != last_x || view_y != last_y) rx = ry = 0;
    double dx = 0, dy = 0;
    KeyScrollDir(dir, &dx, &dy);
    const double px = speed * ms / 50.0;
    const double fx = view_x + rx + dx * px, fy = view_y + ry + dy * px;
    *nx = static_cast<int>(std::floor(fx));
    *ny = static_cast<int>(std::floor(fy));
    rx = fx - *nx;
    ry = fy - *ny;
  }
  // The view the engine's FitViewPosition left (clamped at an area edge: that axis starts its rest again).
  void Settle(int want_x, int want_y, int got_x, int got_y) {
    if (got_x != want_x) rx = 0;
    if (got_y != want_y) ry = 0;
    last_x = got_x;
    last_y = got_y;
    have = true;
  }
  void Reset() { have = false; rx = ry = 0; }
};

}  // namespace pstf::smooth
