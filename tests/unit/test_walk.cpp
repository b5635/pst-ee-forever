// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for stuck-walk detection and the turn-based re-route (src/modules/tbc/walk_watch.h).
#include <string>
#include <vector>

#include "mini_test.h"
#include "modules/tbc/attack_spot.h"
#include "modules/tbc/economy.h"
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

TEST_CASE("swarm mates: a spot one of them walks to is crossed but not chosen, and the next one beside it is") {
  const Map m{{"..........", "....ccc...", "....c.c...", "....ccc...", ".........."}};
  // Alone it stops at 3,2 (above). A mate of one cell is on its way there: the cell next to the ring above or below.
  const std::vector<Spot> one{{{3, 2}, 1}};
  const Pt got = NearestReachable({0, 2}, {5, 2}, m.Cost(), 5000, m.W(), m.H(), [&](int x, int y) { return SpotTaken(one, {x, y}, 1); });
  CHECK(!(got.x == 3 && got.y == 2));
  CHECK(CellDist(got, {5, 2}) == 20);  // another side of the ring, as near
  // A taken goal is not the end either, and a corridor through a taken cell stays open.
  const Map hall{{"#########", ".........", "#########"}};
  const std::vector<Spot> mid{{{4, 1}, 1}};
  const Pt past = NearestReachable({0, 1}, {8, 1}, hall.Cost(), 5000, hall.W(), hall.H(), [&](int x, int y) { return SpotTaken(mid, {x, y}, 1); });
  CHECK(past.x == 8);
  // Footprints: two of 3 cells overlap up to 2 cells apart.
  const std::vector<Spot> big{{{10, 10}, 3}};
  CHECK(SpotTaken(big, {12, 10}, 3));
  CHECK(!SpotTaken(big, {13, 10}, 3));
  CHECK(!SpotTaken({}, {10, 10}, 3));
}

TEST_CASE("strict paths: no diagonal step past a creature (Cranium Rat at 1256,2476 turned round before it)") {
  // The only way on is the diagonal between the two creatures: a pixel walk clips one of them.
  const Map gap{{".....", "..c..", ".c...", "....."}};
  CHECK(CornerCut({1, 1}, 1, 1, gap.Cost()));
  CHECK(!CornerCut({3, 1}, 1, 1, gap.Cost()));
  CHECK(!CornerCut({1, 1}, 1, 0, gap.Cost()));
  const auto cells = FindCellPath({0, 1}, {4, 2}, gap.Cost(), 5000, gap.W(), gap.H(), 5, nullptr, false, true);
  CHECK(!cells.empty());
  for (size_t i = 2; i < cells.size(); ++i)
    CHECK(!CornerCut(cells[i - 1], cells[i].x - cells[i - 1].x, cells[i].y - cells[i - 1].y, gap.Cost()));
  // Closed but for the diagonal: not strict gets through, strict does not.
  const Map shut{{"..c..", "..c..", ".c...", ".c..."}};
  CHECK(!FindCellPath({0, 0}, {4, 3}, shut.Cost(), 5000, shut.W(), shut.H(), 5, nullptr, false, false).empty());
  CHECK(FindCellPath({0, 0}, {4, 3}, shut.Cost(), 5000, shut.W(), shut.H(), 5, nullptr, false, true).empty());
  CHECK(NearestReachable({0, 0}, {4, 3}, shut.Cost(), 5000, shut.W(), shut.H(), nullptr, true).x <= 1);
}

TEST_CASE("up to the crowd or round it: by the feet left") {
  CHECK(CrowdWalkFor(20, 31, 31, 12) == CrowdWalk::Round);  // fits this turn
  CHECK(CrowdWalkFor(45, 31, 31, 12) == CrowdWalk::Up);     // does not: nearer first
  CHECK(CrowdWalkFor(45, 31, 31, 0) == CrowdWalk::Round);   // at the crowd: two turns are fine
  CHECK(CrowdWalkFor(80, 31, 31, 0) == CrowdWalk::Wait);
  // How far the straight way goes: three cells, the fourth is a creature's; a mate's spot before it is not for us.
  auto wall = [](int x, int) { return x >= 4; };
  const Pt up = LastFree({8, 6}, {{200, 6}}, 16, 12, wall, [](int, int) { return false; });
  CHECK(up.x == 3 * 16 + 8);
  CHECK(LastFree({8, 6}, {{200, 6}}, 16, 12, wall, [](int x, int) { return x == 3; }).x == 2 * 16 + 8);
  CHECK(LastFree({8, 6}, {{200, 6}}, 16, 12, [](int x, int) { return x >= 1; }, [](int, int) { return false; }).x == -1);
}

TEST_CASE("detour driver: a new spot keeps the leg count, and arriving means the new spot") {
  Detour d;
  d.Start(5, {200, 100});
  d.Ordered({100, 100});
  d.Retarget({300, 100});
  CHECK(d.Legs() == 1);
  CHECK(d.Tick(5, {100, 100}, true).kind == DetourKind::None);
  CHECK(d.Tick(5, {200, 100}, false).kind != DetourKind::Arrived);
  CHECK(d.Tick(5, {300, 100}, false).kind == DetourKind::Arrived);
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

// The Trelon of 2027-01-01: its leg led through somebody, so every leg was one cell from there on, and after 16 of them
// (19.6 of its 31 ft) the walk was given up.
TEST_CASE("walk: legs of one cell do not use up the legs of a way round, and end once it is past") {
  Detour d;
  d.Start(5, {2000, 0});
  int x = 0;
  for (int i = 0; i < 30; ++i) {
    x += 16;
    d.Ordered({x, 0}, false, true);
    CHECK(d.Tick(5, {x, 0}, true).kind == DetourKind::None);
    CHECK(d.Tick(5, {x, 0}, false).kind == DetourKind::NeedLeg);
  }
  CHECK(d.Legs() == 30);
  // It walks west past somebody at 3504,924.
  CHECK(!PastBlock({3596, 896}, {3576, 906}, {3504, 924}));
  CHECK(!PastBlock({3528, 906}, {3512, 906}, {3504, 924}));
  CHECK(PastBlock({3496, 906}, {3480, 906}, {3504, 924}));
  CHECK(!PastBlock({3496, 906}, {3496, 906}, {3504, 924}));  // it did not move: still beside it
}

// --- attack spots and cranium rats (attack_spot.h) ------------------------------------------------------------------
namespace {
CellFn Within(Pt t, int reach) {  // a melee weapon's reach: the larger cell delta
  return [=](int x, int y) { return std::max(std::abs(x - t.x), std::abs(y - t.y)) <= reach; };
}
SpotQuery Query(const Map& m, Pt start, CellFn can) {
  SpotQuery q;
  q.start = start, q.cost = m.Cost(), q.min_cost = 5, q.width = m.W(), q.height = m.H(), q.can = std::move(can);
  return q;
}
}  // namespace

TEST_CASE("attack spot: an archer stops at the first cell in range, not beside the target") {
  const Map m{{"....................", "....................", "...................."}};
  const AttackSpot a = ChooseAttackSpot(Query(m, {0, 1}, Within({19, 1}, 10)));
  CHECK(a.ok);
  CHECK(a.cell.x == 9);  // 10 cells from the target; the nearest free cell to it would be 18
  CHECK(a.cells.size() == 10u);
}

TEST_CASE("attack spot: the walk decides, not the distance to the target's middle") {
  // A wall of bodies with its way round at the bottom: the cells right of it beside the target (T at 8,2) are nearer to
  // T, the one in reach below is the shorter walk.
  const Map m{{"......c.....", "......c.....", "......c.T...", "......c.....", "............", "............"}};
  const AttackSpot a = ChooseAttackSpot(Query(m, {2, 2}, Within({8, 2}, 2)));
  CHECK(a.ok);
  CHECK(a.cell.y == 4);
  CHECK(a.cell.x == 6);
  for (const Pt& c : a.cells) CHECK(m.Cost()(c.x, c.y) < kImpassable);
}

TEST_CASE("attack spot: no cell in reach, none that is free to stop on") {
  const Map sealed{{"......ccc", "......c.c", "......ccc"}};
  CHECK(!ChooseAttackSpot(Query(sealed, {0, 1}, Within({7, 1}, 0))).ok);
  const Map open{{"........"}};
  SpotQuery q = Query(open, {0, 0}, Within({7, 0}, 2));
  q.taken = [](int x, int) { return x == 5; };  // a swarm mate will stop there
  const AttackSpot a = ChooseAttackSpot(q);
  CHECK(a.ok);
  CHECK(a.cell.x == 6);
}

TEST_CASE("attack spot: a gap nobody fits into costs, side by side and a whole body apart do not") {
  const std::vector<Spot> ally{{{10, 10}, 3}};
  CHECK(GapCost(ally, {12, 10}, 3) == 0);
  CHECK(GapCost(ally, {13, 10}, 3) == kGapCost);
  CHECK(GapCost(ally, {14, 10}, 3) == 0);
  CHECK(GapCost(ally, {13, 13}, 3) == kGapCost);
}

TEST_CASE("attack spot: it walks a little farther to stay in a foe's reach it stands in") {
  // The near way leaves the foe's reach (x <= 3) at once; the target can be hit from inside it, two cells farther.
  const Map m{{"..........", "..........", "..........", "..........", "..........", ".........."}};
  SpotQuery q = Query(m, {3, 0}, [](int x, int y) { return (x == 5 && y == 0) || (x == 2 && y == 5); });
  CHECK(ChooseAttackSpot(q).cell.x == 5);
  q.leaves = [](Pt a, Pt b) { return a.x <= 3 && b.x > 3 ? 1 : 0; };
  CHECK(ChooseAttackSpot(q).cell.x == 2);
}

TEST_CASE("cranium rats: a footprint covers 3 x 3 cells, and a walk is never cut on one") {
  const std::vector<Spot> rats{{{4, 0}, 3}};
  CHECK(!Covered(rats, {2, 0}));
  CHECK(Covered(rats, {3, 0}));
  CHECK(Covered(rats, {5, 1}));
  CHECK(!Covered(rats, {6, 0}));
  std::vector<Pt> way;
  for (int x = 0; x <= 9; ++x) way.push_back({x, 0});
  const CellFn free = [&](int x, int y) { return !Covered(rats, {x, y}); };
  const double cell = FeetBetween(0, 0, 16, 0);
  CHECK(CutAtFeet(way, 20 * cell, free, 16, 12).size() == 10u);          // the feet last
  CHECK(CutAtFeet(way, 6.5 * cell, free, 16, 12).back().x == 6);         // past the rat
  CHECK(CutAtFeet(way, 5.5 * cell, free, 16, 12).back().x == 2);         // they would end on it: before it
  CHECK(CutAtFeet({{3, 0}, {4, 0}}, 9 * cell, free, 16, 12).size() == 1u);  // nowhere to stop
}

TEST_CASE("detour driver: exact, the end of the last leg but one is not the end even when it is near") {
  Detour d;
  d.Start(1, {110, 100});
  d.Ordered({100, 100});
  CHECK(d.Tick(1, {100, 100}, true, true).kind == DetourKind::None);
  CHECK(d.Tick(1, {100, 100}, false, true).kind == DetourKind::NeedLeg);
  d.Ordered({110, 100});
  CHECK(d.Tick(1, {100, 100}, false, true).kind == DetourKind::None);  // ordered, not begun: still a cell short
  d.Tick(1, {104, 100}, true, true);
  CHECK(d.Tick(1, {110, 100}, false, true).kind == DetourKind::Arrived);
}

// The Starved Dogs of the Tenement of Thugs (2027-01-01): "MoveToObject(Protagonist); Attack(..)", and
// ReturnToSavedPlace in every pass in which they see nobody.
TEST_CASE("walk: an attack queued behind the walk up is that walk's purpose; no going home with a foe in sight") {
  const uint16_t with_attack[] = {22, 0, 3}, alone[] = {22}, with_wait[] = {22, 63, 3};
  CHECK(WalksToAttack(with_attack, 3));
  CHECK(WalksToAttack(alone, 1));
  CHECK(!WalksToAttack(with_wait, 3));
  CHECK(IsGoHomeAction(449));
  CHECK(IsGoHomeAction(460));
  CHECK(!IsGoHomeAction(22));
  //                  party  engine sees   did    used   nudged
  CHECK(GoHomeInFight(false, false, true, true, false, false) == GoHome::Attack);  // it walked up and has its action
  CHECK(GoHomeInFight(false, false, true, false, false, false) == GoHome::Drop);   // its script first: it may cast
  CHECK(GoHomeInFight(false, false, true, true, true, false) == GoHome::Drop);
  CHECK(GoHomeInFight(false, false, true, true, false, true) == GoHome::Drop);
  CHECK(GoHomeInFight(false, false, false, true, false, false) == GoHome::Let);  // nobody in sight: as in real time
  CHECK(GoHomeInFight(true, false, true, true, false, false) == GoHome::Let);
  CHECK(GoHomeInFight(false, true, true, true, false, false) == GoHome::Let);  // panic, confusion
}
