// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for stuck-walk detection and the turn-based re-route (src/modules/tbc/walk_watch.h).
#include <string>
#include <vector>

#include "mini_test.h"
#include "modules/tbc/walk_watch.h"

using namespace pstf::tbc;

namespace {
// A map from rows of text: '#' wall (impassable), 'c' a standing creature (impassable to the walk), '.' ground (5).
struct Map {
  std::vector<std::string> rows;
  int W() const { return static_cast<int>(rows[0].size()); }
  int H() const { return static_cast<int>(rows.size()); }
  CostFn Cost() const {
    return [this](int x, int y) {
      if (x < 0 || y < 0 || x >= W() || y >= H()) return kImpassable;
      const char c = rows[y][x];
      return c == '#' || c == 'c' ? kImpassable : 5;
    };
  }
};
}  // namespace

TEST_CASE("walk watch: a walker that keeps its path but never leaves 24 px is reported once, at tick 30") {
  WalkWatch w;
  WalkStuck r;
  int reports = 0, at = -1;
  for (int t = 0; t < 80; ++t) {
    const int x = 100 + (t % 2 ? 8 : 0);  // steps forward and back: the wiggle
    r = w.Feed(7, x, 200, true);
    if (r.now) ++reports, at = t;
  }
  CHECK(reports == 1);
  CHECK(at == kWalkStuckTicks);  // tick 0 meets the walker, tick 1 starts the span
  CHECK(w.Stuck());
  CHECK(r.wiggle_px == 8 * 78);  // ticks 2..79 each moved 8 px
}

TEST_CASE("walk watch: a free walker, a pathless creature and a new turn are never stuck") {
  WalkWatch w;
  bool any = false;
  for (int t = 0; t < 200; ++t) any = any || w.Feed(7, 100 + t * 2, 200, true).now;  // 2 px a tick: walks on
  CHECK(!any);
  for (int t = 0; t < 100; ++t) any = any || w.Feed(8, 50, 50, false).now;  // stands, no path
  CHECK(!any);
  for (int t = 0; t < 29; ++t) w.Feed(9, 10, 10, true);
  any = w.Feed(10, 10, 10, true).now;  // another creature's turn starts the count again
  CHECK(!any);
  CHECK(w.Ticks() == 0);
}

TEST_CASE("nearest reachable: a goal inside a ring of creatures gives the ring's nearest outside cell") {
  const Map m{{"..........", "....ccc...", "....c.c...", "....ccc...", ".........."}};
  const Pt got = NearestReachable({0, 2}, {5, 2}, m.Cost(), 5000, m.W(), m.H());
  CHECK(got.x == 3);  // one cell left of the ring, same row: 2 cells from the goal
  CHECK(got.y == 2);
  // A reachable goal is the goal itself.
  const Pt free = NearestReachable({0, 0}, {9, 4}, m.Cost(), 5000, m.W(), m.H());
  CHECK(free.x == 9);
  CHECK(free.y == 4);
  // Walled in: nothing nearer than where it stands.
  const Map box{{"###", "#.#", "###", "..."}};
  const Pt stay = NearestReachable({1, 1}, {1, 3}, box.Cost(), 5000, box.W(), box.H());
  CHECK(stay.x == 1);
  CHECK(stay.y == 1);
}

TEST_CASE("re-route: the path round a line of creatures avoids every creature cell") {
  // The engine's path ran straight through the creatures at x=4 (the measured wiggle); ours goes round.
  const Map m{{"..........", "....c.....", "....c.....", "....c.....", ".........."}};
  const auto cells = FindCellPath({1, 2}, {8, 2}, m.Cost(), 5000, m.W(), m.H(), 5);
  CHECK(!cells.empty());
  const CostFn cost = m.Cost();
  for (size_t i = 1; i < cells.size(); ++i) CHECK(LineWalkable(cells[i - 1], cells[i], cost));
  CHECK(cells.back().x == 8);
}

TEST_CASE("pixel lines: a walker on a cell edge steps through the cell a centre line misses (Vhailor, 2160,1896)") {
  // Measured: Vhailor at 2160,1896 = cell 135,158 (x on the cell's left edge), engine path first point 2152,1926;
  // the step at 2156,1907 is cell 134,158, held by two standing footprints (byte 0x20).
  auto cost = [](int x, int y) { return x == 134 && y == 158 ? kImpassable : 5; };
  CHECK(!PixelLineFree({2160, 1896}, {2152, 1926}, cost, 16, 12));
  CHECK(LineWalkable({135, 158}, {134, 160}, cost));  // the cell-centre line does not see it
  const Pt b = FirstBlocked({2160, 1896}, {{2152, 1926}, {2136, 1938}}, 16, 12,
                            [&](int x, int y) { return cost(x, y) >= kImpassable; }, [](Pt) { return false; });
  CHECK(b.x / 16 == 134);
  CHECK(b.y / 12 == 158);
  // An attack stops looking in reach of its target.
  const Pt none = FirstBlocked({2160, 1896}, {{2152, 1926}}, 16, 12, [&](int x, int y) { return cost(x, y) >= kImpassable; },
                               [](Pt c) { return c.y >= 158; });
  CHECK(none.x == -1);
}

TEST_CASE("walk legs: every leg's pixel line is free, the last one ends on the goal") {
  const Map m{{"..........", "....c.....", "....c.....", "....c.....", ".........."}};
  const CostFn cost = m.Cost();
  const auto cells = FindCellPath({1, 2}, {8, 2}, cost, 5000, m.W(), m.H(), 5, nullptr, false);
  CHECK(cells.size() >= 8);  // every cell, not smoothed
  const Pt from{1 * 16 + 8, 2 * 12 + 6}, to{8 * 16 + 3, 2 * 12 + 2};
  const auto legs = WalkLegs(from, cells, to, cost, 16, 12);
  CHECK(!legs.empty());
  Pt at = from;
  for (const Pt& l : legs) {
    CHECK(PixelLineFree(at, l, cost, 16, 12));
    at = l;
  }
  CHECK(legs.back().x == to.x);
  CHECK(legs.back().y == to.y);
  CHECK(legs.size() <= 3);  // round the line's end and on: two or three legs, not one per cell
}

TEST_CASE("detour driver: waits for the search, asks for each next leg where the last one ended, then arrives") {
  Detour d;
  d.Start(5, {200, 100});
  d.Ordered({100, 100});
  // The search takes a few ticks: no path yet is no reason for another leg.
  for (int t = 0; t < Detour::kPathWaitTicks - 1; ++t) CHECK(d.Tick(5, {0, 100}, false).kind == DetourKind::None);
  CHECK(d.Tick(5, {40, 100}, true).kind == DetourKind::None);         // walking the first leg
  CHECK(d.Tick(5, {95, 120}, false).kind == DetourKind::NeedLeg);     // it stopped: plan the next from 95,120
  d.Ordered({200, 100});
  CHECK(d.Tick(5, {150, 100}, true).kind == DetourKind::None);
  CHECK(d.Tick(5, {199, 110}, false).kind == DetourKind::Arrived);    // within 24 px of the destination
  CHECK(!d.Any());
}

TEST_CASE("detour driver: a leg that ends short twice aborts, so do too many legs; another turn cancels") {
  Detour d;
  d.Start(5, {300, 300});
  d.Ordered({300, 300});
  CHECK(d.Tick(5, {0, 0}, true).kind == DetourKind::None);
  CHECK(d.Tick(5, {50, 0}, false).kind == DetourKind::NeedLeg);  // ended short: once more
  d.Ordered({300, 300}, true);
  CHECK(d.Tick(5, {60, 0}, true).kind == DetourKind::None);
  CHECK(d.Tick(5, {60, 0}, false).kind == DetourKind::Abort);
  d.Start(5, {900, 900});
  int legs = 0;
  DetourKind k = DetourKind::None;
  for (int i = 0; i < 40 && k != DetourKind::Abort; ++i) {
    d.Ordered({10 * i + 10, 0});
    d.Tick(5, {10 * i, 0}, true);
    k = d.Tick(5, {10 * i + 10, 0}, false).kind;  // each leg reached, never the destination
    ++legs;
  }
  CHECK(k == DetourKind::Abort);
  CHECK(legs == Detour::kMaxLegs);
  d.Start(5, {300, 300});
  CHECK(d.Tick(6, {0, 0}, false).kind == DetourKind::None);
  CHECK(!d.Any());
}
