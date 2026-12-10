// SPDX-License-Identifier: GPL-2.0-or-later
#include <vector>

#include "mini_test.h"
#include "modules/sound/listen_logic.h"

using namespace pstf::sound;

namespace {
// AR0208 at the crash (Nexus 2026-12-10, CRASH at Torment.exe+1A05DF): visibility map 141 x 111 cells, centre column
// 85 (r12), the vertical scan read index 0x3E92 = 85 + 141 * 113 (rcx), row 113 of 111.
ListenView Ar0208() {
  ListenView v;
  v.view_x = 1760;  // centre x 2720: column 85
  v.view_y = 2600;  // rows 81..113 of the vertical scan
  v.rect_w = 1920;
  v.rect_h = 1080;
  v.vis_w = 141;
  v.vis_h = 111;
  return v;
}
}  // namespace

TEST_CASE("listen: the engine's scan reads past the visibility map when nothing is explored") {
  const ListenView v = Ar0208();
  const ListenResult r = ListenScan(v, [](uint16_t) { return false; }, false);
  CHECK(r.last_index == 0x3E92);
  CHECK(r.past_end == 3);  // rows 111, 112, 113
  CHECK(r.x == -1 && r.y == -1);
}

TEST_CASE("listen: bounded never reads past the end, same answer") {
  const ListenView v = Ar0208();
  int64_t worst = -1;
  const ListenResult r = ListenScan(v, [&](uint16_t i) { if (i > worst) worst = i; return false; }, true);
  CHECK(worst < 141 * 111);
  CHECK(r.past_end == 3);  // still counted, never read
  CHECK(r.x == -1 && r.y == -1);
}

TEST_CASE("listen: an explored cell gives the view's centre, as the engine") {
  const ListenView v = Ar0208();
  // centre cell explored: no scan at all
  ListenResult r = ListenScan(v, [](uint16_t i) { return i == 141 * (3140 / 32) + 85; }, true);
  CHECK(r.x == 2720 && r.y == 3140 && r.past_end == 0);
  // only a cell on the centre column (row 90) explored: found on the vertical scan before the end of the map
  r = ListenScan(v, [](uint16_t i) { return i == 141 * 90 + 85; }, true);
  CHECK(r.x == 2720 && r.y == 3140 && r.past_end == 0);
  // a cell on the centre row (column 60)
  r = ListenScan(v, [](uint16_t i) { return i == 141 * 98 + 60; }, false);
  CHECK(r.x == 2720 && r.y == 3140 && r.last_index == 141 * 98 + 85);  // the centre cell came first
}

TEST_CASE("listen: a view inside the map reads nothing past the end") {
  ListenView v = Ar0208();
  v.view_y = 1000;
  const ListenResult r = ListenScan(v, [](uint16_t) { return false; }, false);
  CHECK(r.past_end == 0);
  CHECK(r.last_index == 85 + 141 * ((1000 + 16 + 32 * 32) / 32));
}

TEST_CASE("listen: negative 16-bit indices are skipped as the engine does") {
  ListenView v = Ar0208();
  v.view_x = -2000;
  v.view_y = -2000;
  std::vector<int> seen;
  const ListenResult r = ListenScan(v, [&](uint16_t i) { seen.push_back(i); return false; }, false);
  CHECK(r.x == -1);
  for (int i : seen) CHECK(i < 141 * 111);
}
