// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for the turn-based maneuvers (src/modules/tbc/maneuvers.h): GemRB fork rules, the engine's
// melee reach (CGameSprite::Attack lin 4ED490 L304-353) and the directed AI's choices.
#include "mini_test.h"
#include "modules/tbc/block_fx.h"
#include "modules/tbc/ground_fx.h"
#include "modules/tbc/maneuvers.h"

using namespace pstf::tbc;

TEST_CASE("maneuvers: hidden, nobody gets an attack of opportunity") {
  CHECK(Unseen(true, 0) && Unseen(false, 0x10) && !Unseen(false, 0) && !Unseen(false, 0x400000));
}

TEST_CASE("tbc run: action spent, remaining movement plus max (31/31 -> 62, 0/31 -> 31)") {
  Economy e(31.0, 51, true);
  Stance s;
  CHECK(ApplyRun(&e, &s));
  CHECK(e.move_ft == 62.0);
  CHECK(e.max_ft == 31.0);
  CHECK(e.action_used);
  CHECK(s.ran);
  CHECK(!ApplyRun(&e, &s));  // one action
  Economy z(31.0, 51, true);
  z.move_ft = 0.0;
  Stance s2;
  CHECK(ApplyRun(&z, &s2));
  CHECK(z.move_ft == 31.0);
  Economy busy(31.0, 51, true);
  busy.acting = true;
  CHECK(!CanRun(busy));
}

TEST_CASE("tbc withdraw: a third of the movement left, spends the action, refused with no movement") {
  Economy e(31.0, 51, true);
  e.move_ft = 30.0;
  Stance s;
  CHECK(ApplyWithdraw(&e, &s));
  CHECK(e.move_ft == 10.0);
  CHECK(e.action_used);
  CHECK(s.withdrawn);
  Economy none(31.0, 51, true);
  none.move_ft = 0.0;
  CHECK(!CanWithdraw(none));
  Economy used(31.0, 51, true);
  used.action_used = true;
  CHECK(!CanWithdraw(used));
}

TEST_CASE("tbc block: fighters but Morte (the Nameless One while a fighter); attacks become stacks") {
  CHECK(MayBlock(2, 3));    // Vhailor, fighter
  CHECK(MayBlock(7, 7));    // Dak'kon, fighter/mage
  CHECK(!MayBlock(2, 9));   // Morte
  CHECK(!MayBlock(2, 4));   // Nordom, fighter
  CHECK(MayBlock(2, 5));    // Ignus as a fighter could (he is a mage)
  CHECK(!MayOpportunity(4));  // Nordom
  CHECK(!MayOpportunity(5));  // Ignus
  CHECK(MayOpportunity(2) && MayOpportunity(9) && MayOpportunity(1));  // the Nameless One, Morte, anyone
  CHECK(MayBlock(2, 2));    // the Nameless One as a fighter
  CHECK(!MayBlock(1, 2));   // ... as a mage
  CHECK(!MayBlock(4, 2));   // ... as a thief
  CHECK(!MayBlock(4, 8));   // Annah, thief
  CHECK(MayTrip(2, 9));     // Morte trips
  CHECK(MayTrip(2, 2));     // the Nameless One as a fighter
  CHECK(!MayTrip(1, 2));    // ... as a mage
  CHECK(!MayTrip(1, 5));    // Ignus, mage
  Economy e(31.0, 51, true);
  Stance s;
  s.takedown = Takedown::Trip;
  CHECK(!ApplyBlock(&e, &s, true, 0));
  CHECK(ApplyBlock(&e, &s, true, 2));
  CHECK(s.block_stacks == 2);
  CHECK(s.takedown == Takedown::None);
  CHECK(e.action_used);
  CHECK(!ApplyBlock(&e, &s, true, 2));
  Economy f(31.0, 51, true);
  Stance p;
  p.prone = true;
  CHECK(!CanBlock(f, p, true, 1));
}

TEST_CASE("tbc block roll: d20 + AC 4 beats THAC0, 1 fails, 20 succeeds, at least the attack's d20") {
  CHECK(!BlockRollHits(1, 0));
  CHECK(BlockRollHits(20, 40));
  CHECK(BlockRollHits(13, 16));   // 17 > 16
  CHECK(!BlockRollHits(12, 16));  // 16 is not > 16
  CHECK(BlockStops(15, 16, 15));
  CHECK(!BlockStops(15, 16, 16));  // the attack rolled higher
  CHECK(!BlockStops(12, 16, 3));   // the block itself missed
  CHECK(BlockStops(20, 30, 20));
}

TEST_CASE("tbc trip: armed and disarmed, -2 to hit as THAC0 + 2; knockdown for THAC0 15- AI") {
  Economy e(31.0, 51, true);
  Stance s;
  CHECK(ToggleTrip(e, &s, true));
  CHECK(s.takedown == Takedown::Trip);
  CHECK(TakedownThac0(s.takedown) == 2);
  CHECK(ToggleTrip(e, &s, true));
  CHECK(s.takedown == Takedown::None);
  CHECK(!ToggleTrip(e, &s, false));
  e.action_used = true;
  CHECK(!ToggleTrip(e, &s, true));  // attacked already
  CHECK(MayKnockdown(false, 15));
  CHECK(!MayKnockdown(false, 16));
  CHECK(!MayKnockdown(true, 5));
  CHECK(TakedownThac0(Takedown::Knockdown) == 0);
  Economy k(31.0, 51, false);
  Stance ks;
  CHECK(ArmKnockdown(k, &ks, true));
  CHECK(ks.takedown == Takedown::Knockdown);
  CHECK(!ArmKnockdown(k, &ks, true));
}

TEST_CASE("tbc stance: a new turn clears budgets, keeps prone (it stands up then)") {
  Stance s;
  s.ran = s.withdrawn = s.reaction_used = s.prone = true;
  s.block_stacks = 3;
  s.takedown = Takedown::Trip;
  NewTurn(&s);
  CHECK(!s.ran);
  CHECK(!s.withdrawn);
  CHECK(!s.reaction_used);
  CHECK(s.block_stacks == 0);
  CHECK(s.takedown == Takedown::None);
  CHECK(s.prone);
}

TEST_CASE("tbc melee reach: engine Attack range in cells, personal spaces") {
  // melee range field 1 -> 2, both personal space 3: 2 + 1 + 1 - 1 = 3 cells
  CHECK(ReachCells(kMeleeRangeField, 3, 3) == 3);
  CHECK(ReachCells(kMeleeRangeField, 1, 1) == 1);
  CHECK(ReachCells(kMeleeRangeField, 5, 3) == 4);
  // cell deltas: x/16, y/12 -> (100,100) is cell (6,8); (148,100) cell (9,8): 3 cells
  CHECK(CellDist2(100, 100, 148, 100) == 9);
  CHECK(InReach(100, 100, 148, 100, 3));
  CHECK(!InReach(100, 100, 164, 100, 3));  // cell 10: 4 cells
  // CAIUtil::CountSquares: the larger cell delta (Chebyshev), not the Euclidean distance.
  CHECK(CellDist2(100, 100, 148, 136) == 9);
  CHECK(InReach(100, 100, 148, 136, 3));   // 3 across, 3 down: 3 squares
  CHECK(!InReach(100, 100, 164, 136, 3));  // 4 across
  // Morte (personal space 3) swung at a Hive thug 4 cells away, 1 down (tbc_moves2 trace): reach 3 + RANGE_FUDGE.
  CHECK(!InReach(2232, 1806, 2168, 1794, ReachCells(kMeleeRangeField, 3, 3)));
  CHECK(InReach(2232, 1806, 2168, 1794, ReachCells(kMeleeRangeField, 3, 3) + kRangeFudge));
}

TEST_CASE("tbc attack of opportunity: leaving reach, not withdrawn, once, not prone") {
  Stance r;
  CHECK(ProvokesNow(true, false, false, r));
  CHECK(!ProvokesNow(true, true, false, r));    // still in reach
  CHECK(!ProvokesNow(false, false, false, r));  // never was
  CHECK(!ProvokesNow(true, false, true, r));    // withdrew
  r.reaction_used = true;
  CHECK(!ProvokesNow(true, false, false, r));
  Stance p;
  p.prone = true;
  CHECK(!ProvokesNow(true, false, false, p));
  CHECK(CanReact(0));
  CHECK(CanReact(0x10));    // invisible still swings
  CHECK(!CanReact(0x20));   // helpless (op 39 prone)
  CHECK(!CanReact(0x4));    // panic
  CHECK(!CanReact(-1));     // gone
  Reaction a;
  a.reactor = 5;
  CHECK(!a.Feed(1, false));
  CHECK(!a.Feed(1, true));
  CHECK(!a.Feed(9, false));
  CHECK(a.Feed(1, false));  // 10 ticks after the swing
  Reaction b;
  b.reactor = 6;
  CHECK(!b.Feed(89, false));
  CHECK(b.Feed(1, false));  // never swung: 90 ticks cap (a whole attack round at kReactionPace)
}

TEST_CASE("tbc directed AI: run to close, withdraw to flee, block when hurt and surrounded, takedowns") {
  AiView v;
  v.melee_intent = true;
  v.gap_cells = 40, v.reach_cells = 3, v.move_ft = 31.0;
  CHECK(ChooseAiMove(v) == AiMove::Run);  // 37 cells > 31
  v.gap_cells = 34;
  CHECK(ChooseAiMove(v) == AiMove::None);  // 31 cells: a walk gets there
  v.gap_cells = 3;
  CHECK(ChooseAiMove(v) == AiMove::None);  // roll 100: no takedown
  v.roll100 = 20, v.may_trip = true;
  CHECK(ChooseAiMove(v) == AiMove::Trip);
  v.may_knockdown = true;
  CHECK(ChooseAiMove(v) == AiMove::Knockdown);
  v.roll100 = 21;
  CHECK(ChooseAiMove(v) == AiMove::None);
  v.may_block = true, v.adjacent_foes = 2, v.hp = 10, v.max_hp = 30;
  CHECK(ChooseAiMove(v) == AiMove::Block);  // 33 % < 35 %
  v.hp = 11;
  CHECK(ChooseAiMove(v) == AiMove::None);  // 36 %
  AiView f;
  f.flee_intent = true, f.adjacent_foes = 1;
  CHECK(ChooseAiMove(f) == AiMove::None);  // enemies never withdraw
  f.may_withdraw = true;                    // an ally (party side) does
  CHECK(ChooseAiMove(f) == AiMove::Withdraw);
  f.adjacent_foes = 0;
  CHECK(ChooseAiMove(f) == AiMove::None);
  f.adjacent_foes = 1, f.action_free = false;
  CHECK(ChooseAiMove(f) == AiMove::None);
  CHECK(IsFleeAction(29) && IsFleeAction(184) && IsFleeAction(355) && !IsFleeAction(23));
  CHECK(IsAttackAction(3) && IsAttackAction(400) && !IsAttackAction(31));
}

TEST_CASE("tbc aoo lookahead: a running step past the reach edge still provokes, staying in reach does not") {
  // Reactor at (160, 120); reach 3 cells (two personal-space-3 creatures). The mover stands 2 cells right.
  const int rx = 160, ry = 120, reach = ReachCells(kMeleeRangeField, 3, 3);
  CHECK(reach == 3);
  // Its path: one 16 px cell further (still in reach: dx 3), then two more (dx 4, 5: out).
  const std::vector<std::pair<int, int>> run{{216, 126}, {232, 126}, {248, 126}};
  CHECK(StepLeavesReach(rx, ry, 200, 126, run, reach, kAooLookAheadPx));
  // Looking at the next cell alone (the old check) misses it: that cell is still in reach.
  CHECK(InReach(rx, ry, 216, 126, reach));
  // A path that circles inside the reach does not provoke; one already out of reach does not either.
  const std::vector<std::pair<int, int>> stay{{184, 126}, {168, 138}, {152, 138}};
  CHECK(!StepLeavesReach(rx, ry, 200, 126, stay, reach, kAooLookAheadPx));
  CHECK(!StepLeavesReach(rx, ry, 300, 126, run, reach, kAooLookAheadPx));
  // A waypoint far away (the engine keeps one point per straight stretch): the walk there leaves the reach.
  const std::vector<std::pair<int, int>> far{{488, 126}};
  CHECK(StepLeavesReach(rx, ry, 200, 126, far, reach, kAooLookAheadPx));
  // Far ahead (beyond 48 px of walking) does not count yet.
  const std::vector<std::pair<int, int>> later{{184, 126}, {168, 126}, {184, 126}, {200, 126}, {280, 126}};
  CHECK(!StepLeavesReach(rx, ry, 200, 126, later, reach, kAooLookAheadPx));
}

TEST_CASE("tbc armed swing pace: half-speed wind-up, 2x follow-through, ends with the attack sequence") {
  SwingPace p;
  CHECK(p.Updates(true) == 1);  // inactive: one update a tick
  p.Start(0x180018);
  int sum = 0;
  for (int i = 0; i < 10; ++i) sum += p.Updates(true);
  CHECK(sum == 5);  // half speed
  p.Resolved();
  sum = 0;
  for (int i = 0; i < 10; ++i) sum += p.Updates(true);
  CHECK(sum == 20);  // 2x
  CHECK(p.Active());
  CHECK(p.Updates(false) == 1);  // the attack sequence ended: normal pace
  CHECK(!p.Active());
  p.Start(1);
  for (uint32_t i = 0; i <= SwingPace::kCapTicks; ++i) p.Updates(true);
  CHECK(!p.Active());  // capped
}

TEST_CASE("tbc prone pose: die cycle forwards, held on the last frame, backwards to stand up") {
  PronePose p;
  CHECK(p.Back() == -1);
  p.Fall();
  p.len = 4;
  CHECK(p.Back() == 3);  // first frame of the fall
  p.Tick(4);
  CHECK(p.Back() == 2);
  p.Tick(4);
  p.Tick(4);
  CHECK(p.Back() == 0);
  p.Tick(4);
  CHECK(p.phase == PronePose::Phase::Down);
  CHECK(p.Back() == 0);
  p.Tick(4);
  CHECK(p.Back() == 0);  // held
  p.Rise();
  CHECK(p.Back() == 0);  // the last frame first: the fall played backwards
  p.Tick(4);
  CHECK(p.Back() == 1);
  p.Tick(4);
  p.Tick(4);
  CHECK(p.Back() == 3);  // first die frame = standing
  p.Tick(4);
  CHECK(p.Back() == -1);  // done: back to its ready stance
  CHECK(kProneAcPenalty == 4);
}

TEST_CASE("tbc AI runs before it sets off, never at the end of a walk") {
  AiView v;
  v.melee_intent = true;
  v.gap_cells = 40, v.reach_cells = 3, v.path_ft = 45.0, v.move_ft = 31.0;
  CHECK(ChooseAiMove(v) == AiMove::Run);
  v.walked_ft = 1.0;  // the step until its path was known
  CHECK(ChooseAiMove(v) == AiMove::Run);
  // The logs of 2026-12-30: a rat out of feet 8 cells short ran and stood still, a vargouille ran with 9.5 ft left.
  v.gap_cells = 8, v.path_ft = 0, v.move_ft = 0, v.walked_ft = 31.0;
  CHECK(ChooseAiMove(v) == AiMove::None);
  v.gap_cells = 20, v.move_ft = 9.5, v.walked_ft = 21.5;
  CHECK(ChooseAiMove(v) == AiMove::None);
}

TEST_CASE("tbc AI run round a crowd: when it gets there, or the crowd itself is too far to walk to") {
  CHECK(!RunsRoundCrowd(30.0, 31.0, 31.0, 10.0));  // walks there
  CHECK(RunsRoundCrowd(40.0, 31.0, 31.0, 10.0));
  CHECK(!RunsRoundCrowd(70.0, 31.0, 31.0, 10.0));  // not even a run gets round: walks up to it
  CHECK(RunsRoundCrowd(90.0, 31.0, 31.0, 50.0));   // the crowd is far off: runs up to it
}

TEST_CASE("tbc aoo late catch: a floating mover one cell past the reach still provokes") {
  CHECK(LeftReachLate(true, false, true));
  CHECK(!LeftReachLate(false, false, true));  // never was in reach
  CHECK(!LeftReachLate(true, true, true));    // still in reach
  CHECK(!LeftReachLate(true, false, false));  // jumped further than the fudge cell: too far to swing
  CHECK(kRangeFudge == 1);
}

TEST_CASE("tbc direction: the engine's 16 directions (0 south, 4 west, 8 north, 12 east)") {
  CHECK(Direction16(0, 10) == 0);
  CHECK(Direction16(-10, 0) == 4);
  CHECK(Direction16(0, -10) == 8);
  CHECK(Direction16(10, 0) == 12);
  CHECK(Direction16(-10, 10) == 2);
  CHECK(Direction16(10, -10) == 10);
}

TEST_CASE("tbc attack of opportunity: only a walk that starts in reach and leaves it anywhere on the path") {
  // reactor at 100,100, reach 2 cells (32 px x, 24 px y): mover at 110,100 (in reach)
  const std::vector<std::pair<int, int>> away = {{120, 100}, {400, 100}};  // far point beyond the look-ahead
  CHECK(PathLeavesReach(100, 100, 110, 100, away, 2));
  CHECK(!StepLeavesReach(100, 100, 110, 100, {{400, 100}}, 6, kAooLookAheadPx) ||
        PathLeavesReach(100, 100, 110, 100, {{400, 100}}, 6));
  const std::vector<std::pair<int, int>> around = {{100, 110}, {90, 100}};  // stays in reach
  CHECK(!PathLeavesReach(100, 100, 110, 100, around, 2));
  // starts out of reach: never provokes, even passing by
  CHECK(!PathLeavesReach(100, 100, 300, 100, {{100, 100}, {0, 100}}, 2));
}

TEST_CASE("tbc directed AI: runs by the walk path's length, not the straight gap") {
  AiView v;
  v.melee_intent = true;
  v.gap_cells = 19, v.reach_cells = 3, v.move_ft = 31.0;
  v.roll100 = 100;
  CHECK(ChooseAiMove(v) == AiMove::None);  // straight: 16 cells to walk, 31 ft
  v.path_ft = 40.0;                         // around the walls (the Hive log: 31 ft walked, not there)
  CHECK(ChooseAiMove(v) == AiMove::Run);
  v.path_ft = 30.0;
  CHECK(ChooseAiMove(v) == AiMove::None);
  CHECK(PathFeet(0, 0, {{160, 0}, {160, 120}}) == 20.0);  // 10 cells x, then 10 cells y
}

TEST_CASE("tbc run: an AI runner's attack walks between path parts, stops once it arrives (no swing)") {
  Economy e(31.0, 75, false);
  Stance s;
  CHECK(ApplyRun(&e, &s));
  CHECK(e.walk_only);
  // walking (path), then one tick without a path between parts: no stop, the walk is not held
  EconomyStep st = e.Feed(1, 1.0, true, 3);
  CHECK(st.stop == Stop::None);
  CHECK(!st.hold_walk);
  st = e.Feed(1, 0.0, false, 3);
  CHECK(st.stop == Stop::None);
  CHECK(!st.end_turn);
  st = e.Feed(1, 1.0, true, 3);
  CHECK(st.stop == Stop::None);
  CHECK(e.walked_ft == 2.0);
  // arrived (no path for kWalkOnlyTicks): the action is gone, it stops
  for (uint32_t i = 0; i < Economy::kWalkOnlyTicks; ++i) CHECK(e.Feed(1, 0.0, false, 3).stop == Stop::None);
  CHECK(e.Feed(1, 0.0, false, 3).stop == Stop::NoAction);
}

TEST_CASE("tbc ground fx: puffs are filled blobs that drift out, rise, grow and fade within their life") {
  const PuffFx kinds[] = {PuffFx::RunBurst, PuffFx::RunTrail, PuffFx::Smoke, PuffFx::SmokeTrail, PuffFx::KnockDust};
  for (PuffFx k : kinds) {
    std::vector<Puff> none;
    PuffsFor(k, 1234u, -1.0, 100, 200, &none);
    PuffsFor(k, 1234u, PuffFxLifeMs(k), 100, 200, &none);
    CHECK(none.empty());  // nothing before the start or after the life
    const double life = PuffFxLifeMs(k);
    std::vector<Puff> early, mid, late;
    PuffsFor(k, 1234u, life * 0.15 + (k == PuffFx::KnockDust ? 280.0 * 0.85 : 0.0), 100, 200, &early);
    PuffsFor(k, 1234u, life * 0.55, 100, 200, &mid);
    PuffsFor(k, 1234u, life * 0.97, 100, 200, &late);
    CHECK(!early.empty() && !mid.empty());
    double ar = 0, mr = 0, ay = 0, my = 0, aa = 0, la = 0;
    for (const auto& p : early) ar += p.rx, ay += p.y, aa += p.alpha;
    for (const auto& p : mid) mr += p.rx, my += p.y;
    for (const auto& p : late) la += p.alpha;
    CHECK(mr / mid.size() > ar / early.size());  // grows
    CHECK(my / mid.size() < ay / early.size());  // rises (y up the screen)
    CHECK(la < aa);                              // fades out
    for (const auto& p : mid) CHECK(p.ry <= p.rx && p.ry > 0.5f * p.rx && p.alpha <= 0.8f);
  }
  // Deterministic per seed, different shapes for another seed.
  std::vector<Puff> a, b, c;
  PuffsFor(PuffFx::Smoke, 7u, 300.0, 0, 0, &a);
  PuffsFor(PuffFx::Smoke, 7u, 300.0, 0, 0, &b);
  PuffsFor(PuffFx::Smoke, 8u, 300.0, 0, 0, &c);
  CHECK(a.size() == 17 && b.size() == a.size());  // 12 burst + 5 column
  CHECK(a[0].x == b[0].x && a[0].seed == b[0].seed);
  CHECK(a[0].x != c[0].x);
  // The knock-down dust waits for the body to land.
  std::vector<Puff> d;
  PuffsFor(PuffFx::KnockDust, 7u, 250.0, 0, 0, &d);
  CHECK(d.empty());
}

// --- Block: the guard pose (maneuvers.h GuardPose) ---
namespace {
GuardSeen Seen(bool blocking, bool attacked, bool idle = true) {
  GuardSeen v;
  v.blocking = blocking, v.attacked = attacked, v.idle = idle;
  return v;
}
}  // namespace

TEST_CASE("tbc guard pose: swung at while blocking, the swing rises to half way, holds and comes down after the attack") {
  GuardPose p;
  CHECK(p.Step(Seen(true, false)) == GuardDo::None);  // blocking, nobody swings: stands as it is
  CHECK(!p.On());
  CHECK(p.Step(Seen(true, true)) == GuardDo::Start);
  CHECK(p.Frame() == 0);
  p.Tick(10);  // a 10-frame attack cycle: held at frame 5
  CHECK(p.Mid() == 5);
  int last = 0;
  for (int i = 0; i < 20; ++i) {
    CHECK(p.Step(Seen(true, true)) == GuardDo::Hold);  // held as long as the attacker's swing goes on
    const int f = p.Frame();
    CHECK(f >= last && f <= 5);
    last = f;
    p.Tick(10);
  }
  CHECK(last == 5);
  CHECK(p.phase == GuardPose::Phase::Held);
  // the swing at it is over, its block is not: down to frame 0 and back to standing (it stood frozen until its next turn)
  int ticks = 0;
  for (; ticks < 60 && p.Step(Seen(true, false)) == GuardDo::Hold; ++ticks) {
    CHECK(p.Frame() <= last);
    last = p.Frame();
    p.Tick(10);
  }
  CHECK(last == 0);
  CHECK(!p.On());
  CHECK(ticks <= static_cast<int>(GuardPose::kCalmTicks) + 6);
  // the next swing raises it again; the block is over (no stacks, or its own turn): back to standing
  CHECK(p.Step(Seen(true, true)) == GuardDo::Start);
  p.Tick(10);
  CHECK(p.Step(Seen(false, false)) == GuardDo::End);
  CHECK(!p.On());
  GuardPose q;
  CHECK(q.Step(Seen(true, true)) == GuardDo::Start);
  GuardSeen own = Seen(true, false);
  own.own_turn = true;
  CHECK(q.Step(own) == GuardDo::End);
}

TEST_CASE("tbc guard pose: a hit through the guard drops it (the engine's pain), the next swing raises it again") {
  GuardPose p;
  CHECK(p.Step(Seen(true, true)) == GuardDo::Start);
  p.Tick(12);
  GuardSeen hit = Seen(true, true);
  hit.hurt = true;
  CHECK(p.Step(hit) == GuardDo::Drop);
  CHECK(!p.On());
  // the same swing, and the pain (not a standing sequence): no new guard
  CHECK(p.Step(Seen(true, true, false)) == GuardDo::None);
  CHECK(p.Step(Seen(true, true, true)) == GuardDo::None);
  // that swing ends; the next one raises the guard again
  CHECK(p.Step(Seen(true, false)) == GuardDo::None);
  CHECK(p.Step(Seen(true, true)) == GuardDo::Start);
  // knocked down or dead: dropped, the engine's pose
  GuardSeen down = Seen(true, true);
  down.lying = true;
  CHECK(p.Step(down) == GuardDo::Drop);
  CHECK(p.Step(down) == GuardDo::None);
  // a new order of its own (walks, swings, casts): dropped
  GuardPose o;
  CHECK(o.Step(Seen(true, true)) == GuardDo::Start);
  CHECK(o.Step(Seen(true, true, false)) == GuardDo::Drop);
  // not blocking, or its own turn, or already hurting: no guard at all
  GuardPose n;
  CHECK(n.Step(Seen(false, true)) == GuardDo::None);
  GuardSeen own = Seen(true, true);
  own.own_turn = true;
  CHECK(n.Step(own) == GuardDo::None);
  CHECK(StandingSequence(7) && StandingSequence(9) && !StandingSequence(4) && !StandingSequence(0) && !StandingSequence(10));
}

TEST_CASE("tbc guard pose: Block taken in its own turn swings to half way and straight back") {
  GuardPose p;
  p.StartFlourish();
  GuardSeen own = Seen(true, false);
  own.own_turn = true;  // its own turn and its stacks do not end the flourish
  CHECK(p.Step(own) == GuardDo::Start);
  p.Tick(10);
  std::vector<int> frames;
  int steps = 0;
  for (;;) {
    const GuardDo d = p.Step(own);
    if (d == GuardDo::End) break;
    CHECK(d == GuardDo::Hold);
    frames.push_back(p.Frame());
    p.Tick(10);
    if (++steps > 40) break;
  }
  CHECK(!p.On());
  // up to frame 5 (half of 10), once, and back down to 0
  CHECK(!frames.empty() && frames.back() == 0);
  int peak = 0, at = -1;
  for (int k = 0; k < static_cast<int>(frames.size()); ++k)
    if (frames[k] > peak) peak = frames[k], at = k;
  CHECK(peak == 5);
  for (int k = 1; k < static_cast<int>(frames.size()); ++k) {
    if (k <= at) CHECK(frames[k] >= frames[k - 1]);
    else CHECK(frames[k] <= frames[k - 1]);
  }
  CHECK(steps < 14);  // quick: about 10 ticks
  // still stopping its walk: it waits a little, then gives up
  GuardPose w;
  w.StartFlourish();
  GuardSeen walking = own;
  walking.idle = false;
  CHECK(w.Step(walking) == GuardDo::None);
  CHECK(w.On());
  CHECK(w.Step(own) == GuardDo::Start);
  GuardPose never;
  never.StartFlourish();
  for (int k = 0; k < 20; ++k) never.Step(walking);
  CHECK(!never.On());
  // hit during the flourish: the engine's pain
  GuardPose h;
  h.StartFlourish();
  CHECK(h.Step(own) == GuardDo::Start);
  h.Tick(10);
  GuardSeen hurt = own;
  hurt.hurt = true;
  CHECK(h.Step(hurt) == GuardDo::Drop);
  CHECK(!h.On());
}

// --- Block: the look (block_fx.h) ---
namespace {
float RimBright(const std::vector<Glow>& v) {  // the rim's bright core, at its brightest
  float a = 0;
  for (const Glow& q : v)
    if (q.bgr == kBlockGold && q.half_width < 1.5f && q.half_width > 0.85f) a = std::max(a, q.alpha);
  return a;
}
}  // namespace

TEST_CASE("tbc block fx: Block taken = one short warm shell round the whole creature (1-2 s), nothing before or after") {
  CHECK(kBlockRaiseMs >= 1000.0 && kBlockRaiseMs <= 2000.0);
  std::vector<Glow> none;
  BlockRaiseFx(5u, -1.0, 100, 200, &none);
  BlockRaiseFx(5u, kBlockRaiseMs, 100, 200, &none);
  BlockDeflectFx(5u, -1.0, 100, 200, 0.0, &none);
  BlockDeflectFx(5u, kBlockDeflectMs, 100, 200, 0.0, &none);
  CHECK(none.empty());
  for (double ms : {30.0, 250.0, 700.0, 1300.0}) {
    std::vector<Glow> v;
    BlockRaiseFx(5u, ms, 100, 200, &v);
    CHECK(!v.empty());
    for (const Glow& q : v) {
      CHECK(WarmColour(q.bgr));
      CHECK(q.alpha > 0 && q.alpha <= 1.0f);
      CHECK(q.half_width >= 0.7f && q.half_width <= 11.0f);
      CHECK(q.x1 > 55 && q.x1 < 145 && q.y1 > 100 && q.y1 < 210);
    }
  }
  std::vector<Glow> full;
  BlockRaiseFx(5u, kBlockRaiseMs * 0.45, 100, 200, &full);
  float top = 1e9f, bottom = -1e9f, left = 1e9f, right = -1e9f;
  for (const Glow& q : full)
    top = std::min(top, q.y1), bottom = std::max(bottom, q.y1), left = std::min(left, q.x1), right = std::max(right, q.x1);
  CHECK(top < 200 - 85 && bottom > 200 - 6);  // from the feet to over the head
  CHECK(left < 100 - 28 && right > 100 + 28);
  CHECK(bottom - top > (right - left) * 1.15f);  // taller than wide
}

TEST_CASE("tbc block fx: the shell grows, flashes, stays a moment and fades out") {
  const auto at = [](double ms) {
    std::vector<Glow> v;
    BlockRaiseFx(9u, ms, 0, 0, &v);
    return v;
  };
  const float flash = RimBright(at(kBlockRaiseMs * 0.15)), held = RimBright(at(kBlockRaiseMs * 0.45));
  const float late = RimBright(at(kBlockRaiseMs * 0.9)), end = RimBright(at(kBlockRaiseMs - 5.0));
  CHECK(flash > held * 1.5f);
  CHECK(late < held * 0.3f);
  CHECK(end < 0.01f);
  float wide = 0;
  for (const Glow& q : at(20.0)) wide = std::max(wide, std::fabs(q.x1));
  CHECK(wide < kShellRx * 0.6);  // it grows: early it is small
}

TEST_CASE("tbc block fx: a deflected blow is sparks only, on the attacker's side") {
  const double east = WardAngleTowards(100, 200, 160, 200);  // the attacker stands to the right
  CHECK(std::cos(east) > 0.9);
  CHECK(std::sin(east) < 0);  // a little above the middle (chest height)
  CHECK(std::sin(WardAngleTowards(0, 0, 0, 0)) > 0.99);  // nobody known: the front
  std::vector<Glow> v;
  BlockDeflectFx(3u, 150.0, 100, 200, east, &v);
  CHECK(!v.empty());
  double sx = 0;
  int n = 0;
  CHECK(RimBright(v) == 0.0f);  // no shell
  for (const Glow& q : v) {
    CHECK(WarmColour(q.bgr));
    if (q.half_width < 0.8f) sx += q.x2, ++n;  // the sparks' heads
  }
  CHECK(n > 6 && sx / n > 100 + kShellRx);  // out past the shell on the right
  std::vector<Glow> early, late;
  BlockDeflectFx(3u, 80.0, 100, 200, east, &early);
  BlockDeflectFx(3u, 280.0, 100, 200, east, &late);
  const auto low = [](const std::vector<Glow>& g) {
    float y = -1e9f;
    for (const Glow& q : g)
      if (q.half_width < 0.8f) y = std::max(y, q.y2);
    return y;
  };
  CHECK(low(late) > low(early));  // they fall
  std::vector<Glow> a, b;  // deterministic
  BlockDeflectFx(3u, 200.0, 0, 0, 1.0, &a);
  BlockDeflectFx(3u, 200.0, 0, 0, 1.0, &b);
  CHECK(a.size() == b.size() && a.back().x2 == b.back().x2);
}

TEST_CASE("tbc run: a runner that got round others keeps its action spent; an attack that only walked gives it back") {
  Economy ran(31.0, 75, false);
  Stance s;
  CHECK(ApplyRun(&ran, &s));
  CHECK(!ran.GiveBackWalk());  // Cranium Rat C300C4 ran 35.9 ft, got round Morte's crowd and attacked him
  CHECK(ran.action_used);
  CHECK(ran.AttackSpent());
  // walked at its foe with an attack order, no swing yet: the action comes back
  Economy walked(31.0, 75, false);
  walked.Feed(1, 0.0, false, 3);
  CHECK(walked.action_used && walked.acting);
  CHECK(!walked.AttackSpent());
  CHECK(walked.GiveBackWalk());
  CHECK(!walked.action_used && !walked.acting);
  CHECK(walked.GiveBackWalk());  // nothing used: still free
  // it ran after that walk: spent for good
  Stance s2;
  CHECK(ApplyRun(&walked, &s2));
  CHECK(!walked.GiveBackWalk());
  // it swung, or blocks
  Economy swung(31.0, 75, false);
  swung.Feed(1, 0.0, false, 3);
  swung.Swing();
  CHECK(!swung.GiveBackWalk());
  Economy block(31.0, 75, true);
  Stance s3;
  CHECK(ApplyBlock(&block, &s3, true, 1));
  CHECK(!block.GiveBackWalk());
}

TEST_CASE("tbc run: a runner in reach of its foe is stopped on that tick, before the engine winds up a swing") {
  Economy e(31.0, 75, false);
  Stance s;
  CHECK(ApplyRun(&e, &s));
  CHECK(e.Feed(1, 1.0, true, 3).stop == Stop::None);
  e.pathless = Economy::kWalkOnlyTicks;  // tbc_module.cpp: HitsFromHere
  CHECK(e.Feed(1, 0.0, false, 3).stop == Stop::NoAction);
}
