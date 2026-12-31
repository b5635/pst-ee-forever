// SPDX-License-Identifier: GPL-2.0-or-later
#include <vector>

#include "mini_test.h"
#include "modules/tbc/order_watch.h"
#include "modules/tbc/walk_log.h"

using namespace pstf::tbc;

namespace {
// The player clicks creature 7, 20 ft to the east (320 px), and the line runs straight up to 3 ft from it.
ClickedOrder AttackEast() {
  ClickedOrder o;
  o.kind = OrderKind::Attack, o.target = 7;
  o.from = {1000, 1000}, o.at = {1320, 1000};
  o.line = {{1272, 1000}};
  o.shown = true, o.feet = 17;
  return o;
}
OrderWatch::In Tick(Pt at, double moved, OrderKind k, int32_t target, bool path) {
  OrderWatch::In in;
  in.at = at, in.moved = moved, in.kind = k, in.target = target, in.path = path;
  return in;
}
// Walks n ticks by dx, dy px, attacking `target` with a path.
void Walk(OrderWatch* w, Pt* p, int n, int dx, int dy, int32_t target, std::vector<OddNote>* odd) {
  for (int i = 0; i < n; ++i) {
    const Pt was = *p;
    p->x += dx, p->y += dy;
    w->Step(Tick(*p, FeetBetween(was.x, was.y, p->x, p->y), OrderKind::Attack, target, true), odd);
  }
}
bool Idle(OrderWatch* w, Pt p, int n, std::vector<OddNote>* odd) {
  bool over = false;
  for (int i = 0; i < n && !over; ++i) over = w->Step(Tick(p, 0, OrderKind::None, -1, false), odd);
  return over;
}
}  // namespace

TEST_CASE("order watch: an attack that goes as shown says nothing") {
  OrderWatch w;
  std::vector<OddNote> odd;
  Pt p{1000, 1000};
  w.Clicked(AttackEast());
  const std::vector<Pt> way{{1160, 1006}, {1320, 1000}};  // the engine's path ends at the target's feet
  OrderWatch::In first = Tick(p, 0, OrderKind::Attack, 9, true);  // the target field still has the last order's
  first.way = &way;
  w.Step(first, &odd);
  Walk(&w, &p, 34, 8, 0, 7, &odd);
  CHECK(!w.Swing(7, p, &odd));
  CHECK(Idle(&w, p, 20, &odd));
  CHECK(odd.empty());
  CHECK(!w.On());
  CHECK(w.Walked() > 16.9 && w.Walked() < 17.1);
  CHECK(w.Farthest() < 0.01);
}

TEST_CASE("order watch: walks straight up instead") {
  OrderWatch w;
  std::vector<OddNote> odd;
  Pt p{1000, 1000};
  w.Clicked(AttackEast());
  Walk(&w, &p, 6, 0, -6, 7, &odd);  // 36 px = 3 ft: still within what the line may cut
  CHECK(odd.empty());
  Walk(&w, &p, 3, 0, -6, 7, &odd);
  CHECK(odd.size() == 1);
  CHECK(odd[0].what == Odd::WalkOff);
  Walk(&w, &p, 56, 0, -6, 7, &odd);  // 32.5 ft walked, more than 17 * 1.4 + 5
  CHECK(odd.size() == 2);
  CHECK(odd[1].what == Odd::Longer);
  CHECK(Idle(&w, p, 20, &odd));
  CHECK(odd.size() == 3);
  CHECK(odd[2].what == Odd::NoAttack);
}

TEST_CASE("order watch: the engine's path is judged before a step is made, a line too far counts too") {
  for (const bool far : {false, true}) {
    OrderWatch w;
    std::vector<OddNote> odd;
    ClickedOrder o = AttackEast();
    o.far = far;
    w.Clicked(o);
    const std::vector<Pt> way{{1000, 880}, {1320, 880}, {1320, 1000}};
    OrderWatch::In in = Tick({1000, 1000}, 0, OrderKind::Attack, 7, true);
    in.way = &way;
    w.Step(in, &odd);
    CHECK(odd.size() == 1);
    CHECK(odd[0].what == Odd::PathOff);
    CHECK(odd[0].feet > 9.9 && odd[0].feet < 10.1);
  }
}

TEST_CASE("order watch: another creature") {
  OrderWatch w;
  std::vector<OddNote> odd;
  Pt p{1000, 1000};
  w.Clicked(AttackEast());
  Walk(&w, &p, 2, 8, 0, 9, &odd);
  CHECK(odd.empty());
  Walk(&w, &p, 5, 8, 0, 9, &odd);
  CHECK(odd.size() == 1);
  CHECK(odd[0].what == Odd::OtherTarget);
  CHECK(odd[0].target == 9);
  CHECK(!w.Swing(9, p, &odd));  // said already
  CHECK(w.Swing(11, p, &odd));
  CHECK(odd.size() == 2);
}

TEST_CASE("order watch: the clicked creature died, or the player was told why") {
  OrderWatch w;
  std::vector<OddNote> odd;
  w.Clicked(AttackEast());
  OrderWatch::In in = Tick({1000, 1000}, 0, OrderKind::Attack, 9, false);
  in.target_alive = false;
  for (int i = 0; i < 5; ++i) w.Step(in, &odd);
  CHECK(odd.empty());
  w.Clicked(AttackEast());
  w.Excuse();
  CHECK(Idle(&w, {1000, 1000}, 60, &odd));
  CHECK(odd.empty());
}

TEST_CASE("order watch: a click that starts nothing, and a walk that turns into an attack") {
  OrderWatch w;
  std::vector<OddNote> odd;
  w.Clicked(AttackEast());
  CHECK(!Idle(&w, {1000, 1000}, kNothingTicks - 1, &odd));
  CHECK(Idle(&w, {1000, 1000}, 1, &odd));
  CHECK(odd.size() == 1);
  CHECK(odd[0].what == Odd::Nothing);

  odd.clear();
  ClickedOrder o = AttackEast();
  o.kind = OrderKind::Move, o.target = -1;
  w.Clicked(o);
  for (int i = 0; i < 3; ++i) w.Step(Tick({1000, 1000}, 0, OrderKind::Attack, 7, true), &odd);
  CHECK(odd.size() == 1);
  CHECK(odd[0].what == Odd::OtherOrder);
}

TEST_CASE("order watch: our way round the crowd is a walk, not another order") {
  OrderWatch w;
  std::vector<OddNote> odd;
  w.Clicked(AttackEast());
  OrderWatch::In in = Tick({1000, 1000}, 0, OrderKind::Move, -1, true);
  in.detour = true;
  for (int i = 0; i < 6; ++i) w.Step(in, &odd);
  CHECK(odd.empty());
  in.detour = false;
  for (int i = 0; i < 3; ++i) w.Step(in, &odd);
  CHECK(odd.size() == 1);
  CHECK(odd[0].what == Odd::OtherOrder);
}

TEST_CASE("order watch: End closes it once") {
  OrderWatch w;
  CHECK(!w.End());
  w.Clicked(AttackEast());
  CHECK(w.End());
  CHECK(!w.End());
}

namespace {
struct Walker {
  WalkLog log;
  WalkLog::Report r;
  Pt at{1000, 1000};
  std::vector<Pt> way;
  bool over = false;
  void Tick(int dx, int dy, bool path = true, bool detour = false, bool held = false) {
    at.x += dx, at.y += dy;
    WalkLog::In in;
    in.at = at, in.moved = FeetBetween(at.x - dx, at.y - dy, at.x, at.y);
    in.path = path, in.detour = detour, in.held = held, in.way = &way;
    over = log.Step(in, &r) || over;
  }
  void Walk(int steps, int dx, int dy) {
    for (int i = 0; i < steps; ++i) Tick(dx, dy), Tick(0, 0);  // a step lands every other tick
  }
  void Stop() {
    way.clear();
    for (int i = 0; i < 14; ++i) Tick(0, 0, false);
  }
};
}  // namespace

TEST_CASE("walk log: a straight walk in two parts is smooth") {
  Walker w;
  w.way = {{1160, 1000}};
  w.Tick(0, 0);
  w.Walk(18, 8, 0);
  w.way = {{1160, 1000}, {1160, 1120}};  // the engine plans the rest: no other way
  w.Walk(2, 8, 0);
  w.Walk(10, 0, 8);
  CHECK(!w.over);
  w.Stop();
  CHECK(w.over);
  CHECK(w.r.Smooth());
  CHECK(w.r.ways == 0);
  CHECK(w.r.feet > 16.0);
}

TEST_CASE("walk log: a stop between two legs, held for an attack of opportunity is none") {
  Walker w;
  w.way = {{1400, 1000}};
  w.Tick(0, 0);
  w.Walk(5, 8, 0);
  for (int i = 0; i < 9; ++i) w.Tick(0, 0, true, false, true);
  w.Walk(5, 8, 0);
  for (int i = 0; i < 5; ++i) w.Tick(0, 0, false, true);
  w.Walk(5, 8, 0);
  w.Stop();
  CHECK(w.r.pauses.size() == 1u);
  CHECK(w.r.pauses[0].at.x == 1080);
  CHECK(w.r.pauses[0].ticks >= 5);
  CHECK(!w.r.Smooth());
}

TEST_CASE("walk log: turned round and off its way") {
  Walker w;
  w.way = {{1400, 1000}};
  w.Tick(0, 0);
  w.Walk(6, 8, 0);
  w.way = {{1000, 1060}, {900, 1100}};
  w.Walk(10, -8, 8);
  w.Stop();
  CHECK(w.r.turned_back == 1);
  CHECK(w.r.off_ft > 5.0);
  CHECK(w.r.ways == 1);
}

TEST_CASE("walk log: a jump is no walk") {
  CHECK(IsJump(11.2, 1));
  CHECK(!IsJump(2.0, 1));
  CHECK(!IsJump(6.0, 3));
}

TEST_CASE("walk log: a way planned anew as it sets off is its way") {
  for (const bool told : {true, false}) {
    WalkLog w;
    WalkLog::Report r;
    const std::vector<Pt> first{{1000, 1200}}, then{{1200, 1000}};
    WalkLog::In in;
    in.path = true;
    in.at = {1000, 1000}, in.way = &first;
    w.Step(in, &r);
    in.at = {1000, 1006}, in.moved = 0.5;
    w.Step(in, &r);
    if (told) w.Replanned(in.at);
    in.way = &then;
    for (int x = 1016; x <= 1200; x += 16) in.at = {x, 1000}, in.moved = 1, w.Step(in, &r);
    CHECK(w.End(&r));
    CHECK((r.off_ft <= kOffWayFt) == told);
  }
}

TEST_CASE("walk log: many short stops are no smooth walk, held on purpose is no stop") {
  for (const int stand : {1, 2, 5}) {  // ticks per step: 1 = a plain walk, 2 = it hesitates at each, 5 = held for four
    WalkLog w;
    WalkLog::Report r;
    const std::vector<Pt> way{{1400, 1000}};
    WalkLog::In in;
    in.path = true, in.way = &way, in.at = {1000, 1000};
    w.Step(in, &r);
    for (int x = 1016; x <= 1400; x += 16) {
      in.at = {x, 1000}, in.moved = 1, in.held = false, in.ticks = 0;  // the step comes between two ticks
      w.Step(in, &r);
      in.moved = 0, in.ticks = 1;
      for (int i = 0; i < stand; ++i) in.held = stand == 5 && i > 0, w.Step(in, &r);
    }
    CHECK(w.End(&r));
    CHECK(r.Slow() == (stand == 2));
    CHECK(r.held == (stand == 5 ? 100 : 0));
  }
}
