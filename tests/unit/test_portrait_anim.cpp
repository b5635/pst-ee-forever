// SPDX-License-Identifier: GPL-2.0-or-later
#include "mini_test.h"
#include "modules/smooth/portrait_anim.h"

using namespace pstf::smooth;

TEST_CASE("faces: from the idle picture through the animation and back, every in-between frame once, in order") {
  FaceAnim a;
  double now = 1000;
  FacePos p = a.Step(0, 0, 3, now);  // first sight: the idle picture, nothing to glide from
  CHECK(p.cycle == 10);
  CHECK(p.frame == 0);
  int want = 0;
  for (int f = 0; f < 16; ++f, now += 66.666) {
    for (int k = 0; k < 4; ++k, ++want) {
      p = a.Step(1, f, 16, now + k * 66.666 / 4 + 0.5);
      CHECK(p.cycle == 11);
      CHECK(p.frame == want);
    }
  }
  for (int k = 0; k < 4; ++k, ++want) {  // the engine is in the idle cycle again: the last stretch of the animation's
    p = a.Step(0, 0, 3, now + k * 66.666 / 4 + 0.5);
    CHECK(p.cycle == 11);
    CHECK(p.frame == want);
  }
  p = a.Step(0, 0, 3, now + 500);
  CHECK(p.frame == 68);  // = the idle picture (dense cycle: 17 steps of 4, plus one), and it stays there
}

TEST_CASE("faces: the blink, a change of mood, the single pictures") {
  FaceAnim a;
  a.Step(0, 0, 3, 0);
  CHECK(a.Step(0, 1, 3, 2000).frame == 0);  // a long wait is not the speed of the animation
  CHECK(a.Step(0, 1, 3, 2034).frame == 2);
  CHECK(a.Step(0, 2, 3, 2066).frame == 4);
  CHECK(a.Step(0, 2, 3, 2500).frame == 8);
  FacePos p = a.Step(4, 0, 3, 3000);  // badly hurt: another picture at once
  CHECK(p.cycle == 14);
  CHECK(p.frame == 0);
  CHECK(a.Step(7, 0, 1, 3100).cycle == -1);  // dead, stunned...: the engine's own
  p = a.Step(3, 5, 16, 3200);
  CHECK(p.cycle == 13);
  CHECK(p.frame == 24);
}

TEST_CASE("faces: the pace follows the engine's (another tick rate, a missed frame)") {
  FaceAnim a;
  double now = 0;
  for (int f = 0; f < 13; ++f) a.Step(1, f, 16, now = 33.0 * f);
  CHECK(a.step_ms() > 33);
  CHECK(a.step_ms() < 34);
  CHECK(a.Step(1, 12, 16, now + 17).frame == 50);
  CHECK(a.Step(1, 14, 16, now + 66).frame == 52);  // two engine frames since the last draw
  CHECK(a.step_ms() < 34);
  CHECK(a.Step(1, 14, 16, now + 140).frame == 60);
}
