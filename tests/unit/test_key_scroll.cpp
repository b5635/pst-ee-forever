// SPDX-License-Identifier: GPL-2.0-or-later
#include <cmath>
#include <cstdlib>

#include "mini_test.h"
#include "modules/smooth/key_scroll.h"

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
