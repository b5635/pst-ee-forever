// SPDX-License-Identifier: GPL-2.0-or-later
#include <cmath>
#include <cstdlib>

#include "mini_test.h"
#include "modules/smooth/key_scroll.h"
#include "modules/smooth/smooth_logic.h"

using namespace pstf::smooth;

namespace {
// Scroll `frames` frames of `ms` each from 1000,1000 with no clamping; the distance moved.
void Run(int dir, double speed, double ms, int frames, int* dx, int* dy) {
  KeyScroller k;
  int x = 1000, y = 1000;
  for (int i = 0; i < frames; ++i) {
    int nx = 0, ny = 0;
    k.Step(x, y, dir, speed, ms, &nx, &ny);
    k.Settle(nx, ny, nx, ny);
    x = nx, y = ny;
  }
  *dx = x - 1000;
  *dy = y - 1000;
}
}  // namespace

TEST_CASE("key scroll: directions follow the engine's key states") {
  double dx = 0, dy = 0;
  CHECK(KeyScrollDir(1, &dx, &dy) && dx == 0 && dy == -1);   // up
  CHECK(KeyScrollDir(3, &dx, &dy) && dx == 1 && dy == 0);    // right
  CHECK(KeyScrollDir(5, &dx, &dy) && dx == 0 && dy == 1);    // down
  CHECK(KeyScrollDir(7, &dx, &dy) && dx == -1 && dy == 0);   // left
  CHECK(KeyScrollDir(8, &dx, &dy) && dx < 0 && dy < 0);      // up-left
  CHECK(std::fabs(dx * dx + dy * dy - 1.0) < 1e-12);
  CHECK(KeyScrollDir(2, &dx, &dy) && dx > 0 && dy < 0);
  CHECK(KeyScrollDir(4, &dx, &dy) && dx > 0 && dy > 0);
  CHECK(KeyScrollDir(6, &dx, &dy) && dx < 0 && dy > 0);
  CHECK(!KeyScrollDir(0, &dx, &dy));
  CHECK(!KeyScrollDir(9, &dx, &dy));
}

TEST_CASE("key scroll: speed = the engine's, untruncated") {
  // Keyboard Scroll Speed 51, MAXZOOM_OUT 1.4, zoom 1.0: 51 / 1.4 = 36.43 (the engine truncates to 36)
  CHECK(std::fabs(KeyScrollSpeed(51, 0, 1.4f, 1.0f) - 36.428571) < 1e-3);
  // slow-down 5 of 15: 51 * 10 / 15 = 34 (integer, as the engine)
  CHECK(std::fabs(KeyScrollSpeed(51, 5, 1.4f, 1.0f) - 34 / 1.4) < 1e-3);
}

TEST_CASE("key scroll: same speed every way, at any frame rate") {
  const double speed = 36.43;  // px per 50 ms: 728.6 px/s
  for (double ms : {6.94, 8.33, 16.67, 33.3}) {
    const int frames = static_cast<int>(std::lround(1000.0 / ms));
    int dx = 0, dy = 0;
    Run(3, speed, ms, frames, &dx, &dy);  // right
    const int right = dx;
    CHECK(dy == 0);
    Run(7, speed, ms, frames, &dx, &dy);  // left: the same distance (the engine ran it a px/frame faster)
    CHECK(std::abs(dx + right) <= 1);
    Run(1, speed, ms, frames, &dx, &dy);  // up: as fast as across (the engine: 0.75)
    CHECK(dx == 0 && std::abs(dy + right) <= 1);
    Run(5, speed, ms, frames, &dx, &dy);
    CHECK(std::abs(dy - right) <= 1);
    Run(8, speed, ms, frames, &dx, &dy);  // up-left: the same speed along the diagonal, equal axes
    CHECK(std::abs(dx - dy) <= 1);
    CHECK(std::fabs(std::sqrt(double(dx) * dx + double(dy) * dy) - right) <= 2.0);
    CHECK(std::abs(right - static_cast<int>(speed * ms * frames / 50.0)) <= 1);
  }
}

TEST_CASE("key scroll: held keys give the direction, the newer of two opposite keys wins") {
  KeyHeld k;
  CHECK(k.Dir() == 0 && !k.Any());
  k.Press(kScrollLeft);
  CHECK(k.Dir() == 7);
  k.Press(kScrollUp);
  CHECK(k.Dir() == 8);
  k.Press(kScrollDown);  // rolled from up to down with left held (the engine drops this press)
  CHECK(k.Dir() == 6);
  k.Release(kScrollUp);
  CHECK(k.Dir() == 6);  // the engine: 7
  k.Release(kScrollDown);
  CHECK(k.Dir() == 7);
  k.Press(kScrollRight);  // opposite: the newer wins
  CHECK(k.Dir() == 3);
  k.Release(kScrollRight);
  CHECK(k.Dir() == 7);
  k.Press(kScrollLeft);  // a key repeat changes nothing
  k.Press(kScrollRight);
  CHECK(k.Dir() == 3);
  k.Release(kScrollLeft);
  k.Release(kScrollRight);
  CHECK(k.Dir() == 0 && !k.Any());
  k.Press(kScrollDown);
  k.Press(kScrollRight);
  CHECK(k.Dir() == 4);
}

TEST_CASE("key scroll: rest dropped when something else moves the view or an edge clamps") {
  KeyScroller k;
  int nx = 0, ny = 0;
  k.Step(100, 100, 3, 1.0, 30.0, &nx, &ny);  // 0.6 px: stays, rest 0.6
  CHECK(nx == 100);
  k.Settle(nx, ny, nx, ny);
  k.Step(100, 100, 3, 1.0, 30.0, &nx, &ny);  // 1.2 px
  CHECK(nx == 101);
  k.Settle(nx, ny, nx, ny);
  k.Step(500, 100, 3, 1.0, 30.0, &nx, &ny);  // the view jumped: no old rest
  CHECK(nx == 500);
  k.Settle(nx, ny, 400, ny);  // clamped at the edge
  CHECK(k.rx == 0);
}

// drawTop (lin 58F2D0): draws at alpha, then state 1 += 75, state 2 -= 75; at 255 it swaps the menus and goes to state 2.
TEST_CASE("smooth: the menu fade steps once per tick") {
  auto draw = [](MenuFade f, int* swaps) {
    if (f.state <= 0) return f;
    if (f.state == 1) f.alpha += 75;
    if (f.state == 2) f.alpha -= 75;
    if (f.alpha >= 255) f = {2, 255}, ++*swaps;
    if (f.alpha <= 0) f = {0, 0};
    return f;
  };
  MenuFade f{1, 0};
  int ticks = 0, swaps = 0;
  for (; f.state > 0 && ticks < 50; ++ticks) {
    f = draw(f, &swaps);
    for (int i = 0; i < 3 && f.state > 0; ++i) {  // three draw-only frames after each tick
      const MenuFade held = HeldMenuFade(f);
      int more = 0;
      const MenuFade after = draw(held, &more);
      CHECK(after.state == held.state && after.alpha == held.alpha && more == 0);
      CHECK(std::abs(held.alpha - f.alpha) <= 1);
    }
  }
  CHECK(ticks == 8 && swaps == 1);
  CHECK(HeldMenuFade({0, 0}).state == 0);
  // A fade that starts on a draw-only frame: alpha 0 would end it and clear its menus (crash at 14045229E a tick later).
  CHECK(HeldMenuFade({1, 0}).state == 3 && HeldMenuFade({1, 0}).alpha == 1);
}
