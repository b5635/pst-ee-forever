// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/perf_logic.h"
#include "mini_test.h"

using pstf::perf::Costs;
using pstf::perf::Frames;

TEST_CASE("perf: a hitch is judged against the typical iteration") {
  Frames f;
  for (int i = 0; i < 64; ++i) CHECK(!f.Add(6.0));  // [smooth] interpolation: ~6 ms draw-only iterations
  CHECK(f.Median() == 6.0);
  CHECK(!f.Add(19.0));  // under the 20 ms floor
  CHECK(f.Add(21.0));   // over 20 ms and 3 x 6 ms
  CHECK(f.hitches() == 1);
  Frames slow;
  for (int i = 0; i < 64; ++i) slow.Add(33.3);  // a plain 30 fps loop
  CHECK(!slow.Add(90.0));                       // under 3 x 33.3
  CHECK(slow.Add(101.0));
  CHECK(slow.worst() == 101.0);
}

TEST_CASE("perf: the first iterations are never hitches") {
  Frames f;
  for (int i = 0; i < 7; ++i) CHECK(!f.Add(500.0));  // loading the game
}

TEST_CASE("perf: quantiles from the 1 ms histogram") {
  Frames f;
  for (int i = 0; i < 990; ++i) f.Add(6.4);
  for (int i = 0; i < 10; ++i) f.Add(45.0);
  CHECK(f.Quantile(0.5) == 7);
  CHECK(f.Quantile(0.99) == 7);
  CHECK(f.Quantile(0.999) == 46);
}

TEST_CASE("perf: costs add up by name, waits and spans are not work") {
  Costs c;
  c.Add("hires frame upload", 2.0);
  c.Add("hires frame upload", 3.0);
  c.Add("lighting depth file read", 9.0);
  c.Add("(smooth pacing wait)", 4.0);
  CHECK(c.Total() == 14.0);
  Costs::Row rows[4];
  CHECK(c.Sorted(rows, 4) == 3);
  CHECK(rows[0].ms == 9.0);
  CHECK(rows[1].ms == 5.0 && rows[1].count == 2);
  c.Clear();
  CHECK(c.size() == 0);
}
