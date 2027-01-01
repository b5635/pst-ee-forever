// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for the turn-based combat core. Exact values come from the 3.2.2 evidence cited in
// src/modules/tbc/tbc_rules.h and docs/TBC_RESEARCH.md.
#include <algorithm>

#include "mini_test.h"
#include "modules/tbc/turn_control.h"
#include "modules/tbc/director.h"
#include "modules/tbc/tbc_rules.h"
#include "modules/tbc/tbc_sim.h"
#include "economy_table.h"
#include "modules/tbc/region_rules.h"
#include "modules/tbc/swarm.h"

using namespace pstf::tbc;

namespace {
bool Has(const std::vector<Event>& ev, EvType t, int32_t id = -2) {
  return std::any_of(ev.begin(), ev.end(),
                     [&](const Event& e) { return e.type == t && (id == -2 || e.id == id); });
}
// Dex bonus so large that the d10 cannot change the order: lower initiative acts first.
Recruit P(int32_t id, int dex, int apr2 = 2) { return {id, Side::Party, dex, apr2, 100, 0, true}; }
Recruit A(int32_t id, int dex, int apr2 = 2, int32_t kind = 0) { return {id, Side::Party, dex, apr2, 100, kind, false}; }
Recruit H(int32_t id, int dex, int apr2 = 2) { return {id, Side::Hostile, dex, apr2, 100, 0, false}; }
}  // namespace

TEST_CASE("tbc time: PST round is 51 ticks, 15 ticks per second, day 108000") {
  CHECK(kRoundTicksPst == 51);
  CHECK(kTicksPerDay == 24u * 300u * kTicksPerSecond);
  // 15 s effect = 225 ticks = 4.41 rounds -> active during 5 rounds.
  CHECK(RoundsForSeconds(15, kRoundTicksPst) == 5);
  CHECK(RoundsForTicks(51, 51) == 1);
  CHECK(RoundsForTicks(52, 51) == 2);
  CHECK(RoundsForTicks(0, 51) == 0);
  CHECK(RoundsForSeconds(6, kRoundTicksOtherEE) == 1);  // BG:EE: 90 ticks < 100
  CHECK(CombatClock(1000, 3, 51) == 1153);
  CHECK(RebaseDelta(2000, 1153) == 847);
}

TEST_CASE("tbc APR: engine short encoding and 3/2 alternation") {
  CHECK(AprHalvesFromStat(0) == 0);
  CHECK(AprHalvesFromStat(1) == 2);
  CHECK(AprHalvesFromStat(5) == 10);
  CHECK(AprHalvesFromStat(6) == 1);   // 0.5
  CHECK(AprHalvesFromStat(7) == 3);   // 1.5
  CHECK(AprHalvesFromStat(10) == 9);  // 4.5
  CHECK(AprHalvesFromStat(11) == 0);
  CHECK(AprHalvesFromStat(-2) == 0);
  CHECK(AttacksThisRound(3, 0) == 2);
  CHECK(AttacksThisRound(3, 1) == 1);
  CHECK(AttacksThisRound(3, 2) == 2);
  CHECK(AttacksThisRound(1, 0) == 1);
  CHECK(AttacksThisRound(1, 1) == 0);
  CHECK(AttacksThisRound(4, 7) == 2);
}

TEST_CASE("tbc initiative: lower first, party wins ties, rng deterministic") {
  CHECK(Initiative(7, 2) == 5);
  CHECK(InitBefore({3, false, 5, 1}, {4, true, 1, 0}));
  CHECK(InitBefore({4, true, 9, 9}, {4, false, 1, 0}));
  CHECK(InitBefore({4, false, 2, 9}, {4, false, 3, 0}));
  CHECK(InitBefore({4, false, 3, 1}, {4, false, 3, 2}));
  Rng a(42), b(42);
  bool in_range = true;
  for (int i = 0; i < 1000; ++i) {
    int d = a.Die(10);
    in_range = in_range && d >= 1 && d <= 10 && d == b.Die(10);
  }
  CHECK(in_range);
}

TEST_CASE("tbc path clipping: prefix within budget, partial last segment") {
  double spent = 0;
  auto p = ClipPath({{0, 0}, {30, 40}, {30, 140}}, 100, &spent);  // 50 + 100
  CHECK(p.size() == 3);
  CHECK(p[1] == (Pt{30, 40}));
  CHECK(p[2] == (Pt{30, 90}));
  CHECK(spent == 100);
  auto all = ClipPath({{0, 0}, {30, 40}}, 500, &spent);
  CHECK(all.size() == 2 && spent == 50);
  auto none = ClipPath({{5, 5}, {50, 5}}, 0, &spent);
  CHECK(none.size() == 1 && spent == 0);
}

TEST_CASE("tbc opportunity: leaving reach triggers, staying or entering does not") {
  CHECK(LeavesReach({0, 0}, {100, 0}, {10, 0}, 30));
  CHECK(!LeavesReach({0, 0}, {20, 0}, {10, 0}, 30));
  CHECK(!LeavesReach({100, 0}, {0, 0}, {10, 0}, 30));
}

TEST_CASE("tbc director: order, budgets, turn ends only on events") {
  Director d(1, kRoundTicksPst);
  d.Start({H(10, -50), P(1, 50), P(2, -20)}, 5000);
  CHECK(d.Running());
  CHECK((d.Order() == std::vector<int32_t>{1, 2, 10}));
  CHECK(d.Current() == 1);
  CHECK(d.Round() == 1);
  auto ev = d.TakeEvents();
  CHECK(Has(ev, EvType::CombatStart) && Has(ev, EvType::RoundStart) && Has(ev, EvType::TurnStart, 1));

  CHECK(!d.BeginMove(1, 101));  // over budget
  CHECK(d.BeginMove(1, 60));
  CHECK(!d.EndTurn(1));         // never end mid-walk
  CHECK(!d.BeginSwing(1));      // one thing at a time
  d.MoveFinished(1, 60);
  CHECK(d.Find(1)->move_left == 40);
  CHECK(d.BeginSwing(1));       // 1 APR: action spent, 0 swings left
  CHECK(d.Find(1)->actions_left == 0);
  CHECK(!d.BeginAction(1));
  d.SwingResolved(1);
  CHECK(d.Current() == 1);      // movement left: turn stays open
  CHECK(d.BeginMove(1, 40));
  d.MoveFinished(1, 40);        // nothing left -> auto end, next in group
  CHECK(d.Current() == 2);
  CHECK(d.EndTurn(2));
  CHECK(d.Current() == 10);
  CHECK(d.EndTurn(10));
  CHECK(d.Round() == 2);
  CHECK(d.Current() == 1);
  CHECK(d.Clock() == 5000 + 51);
}

TEST_CASE("tbc director: a combatant changing sides keeps its turn; an empty side ends the fight") {
  Director d(1, kRoundTicksPst);
  d.Start({H(10, -50), P(1, 50), A(20, 10)}, 5000);  // 20: a neutral that joined on the party's side
  CHECK((d.Order() == std::vector<int32_t>{1, 20, 10}));
  CHECK(d.EndTurn(1));
  CHECK(d.Current() == 20);
  CHECK(!d.SetSide(20, Side::Party));   // same side: nothing
  CHECK(!d.SetSide(99, Side::Hostile)); // not in the fight
  CHECK(d.SetSide(20, Side::Hostile));  // its script turned it hostile on its own turn
  CHECK(d.Running() && d.Current() == 20 && d.Find(20)->r.side == Side::Hostile);
  CHECK(d.EndTurn(20));
  CHECK(d.Current() == 10);
  d.Remove(10);
  CHECK(d.Running());                   // 20 still fights the party
  CHECK(d.SetSide(20, Side::Party));    // ... until it is friendly again: no hostile left
  CHECK(!d.Running());
}

TEST_CASE("tbc director: 3/2 APR gives 2 swings in round 1, 1 in round 2") {
  Director d(7, kRoundTicksPst);
  d.Start({P(1, 50, 3), H(10, -50)}, 0);
  CHECK(d.BeginSwing(1));
  d.SwingResolved(1);
  CHECK(d.Current() == 1);
  CHECK(d.Find(1)->attacks_left == 1);
  CHECK(d.BeginSwing(1));
  d.SwingResolved(1);
  CHECK(d.EndTurn(1));
  CHECK(d.EndTurn(10));
  CHECK(d.Round() == 2);
  CHECK(d.BeginSwing(1));
  CHECK(d.Find(1)->attacks_left == 0);
  d.SwingResolved(1);
  CHECK(!d.BeginSwing(1));
}

TEST_CASE("tbc director: party group switching keeps unspent budgets") {
  Director d(3, kRoundTicksPst);
  d.Start({P(1, 50), P(2, 40), H(10, -50)}, 0);
  CHECK(d.Current() == 1);
  CHECK(d.BeginMove(1, 30));
  CHECK(!d.SwitchTo(2));         // busy
  d.MoveFinished(1, 30);
  CHECK(d.SwitchTo(2));
  CHECK(d.Current() == 2);
  CHECK(!d.SwitchTo(10));        // not party
  CHECK(d.EndTurn(2));
  CHECK(d.Current() == 1);       // back to the member with budget left
  CHECK(d.Find(1)->move_left == 70);
  CHECK(d.EndTurn(1));
  CHECK(d.Current() == 10);
}

TEST_CASE("tbc director: turns follow the cards inside a party group, whatever order the members joined in") {
  Director d(3, kRoundTicksPst);
  d.Start({P(1, 20), P(2, 0), P(3, 60), P(4, 40), H(10, -50)}, 0);
  CHECK((d.Order() == std::vector<int32_t>{3, 4, 1, 2, 10}));
  for (int round = 0; round < 2; ++round)
    for (int32_t id : d.Order()) {
      CHECK(d.Current() == id);
      CHECK(d.EndTurn(id));
    }
}

TEST_CASE("tbc director: hostile between party members splits the groups") {
  Director d(3, kRoundTicksPst);
  d.Start({P(1, 50), H(10, 0), P(2, -50)}, 0);
  CHECK((d.Order() == std::vector<int32_t>{1, 10, 2}));
  CHECK(!d.SwitchTo(2));
}

namespace {
// Order forced by the DEX bonus: first in the list acts first whatever the d10 says.
std::vector<Recruit> Line(const std::vector<std::pair<int32_t, int32_t>>& id_kind) {
  std::vector<Recruit> v;
  int bonus = 1000;
  for (const auto& [id, kind] : id_kind)
    v.push_back({id, id < 10 ? Side::Party : Side::Hostile, bonus -= 20, 2, 100, id < 10 ? 0 : kind, id < 10});
  return v;
}
using Ids = std::vector<int32_t>;
}  // namespace

TEST_CASE("tbc swarm: neighbours of one kind act together, anyone between them splits them") {
  Director d(1, kRoundTicksPst);
  d.SetSwarmRule(4);
  // rat rat PARTY rat thug rat rat
  d.Start(Line({{10, 7}, {11, 7}, {1, 0}, {12, 7}, {20, 9}, {13, 7}, {14, 7}}), 0);
  CHECK(d.Acting() == (Ids{10, 11}));
  CHECK(d.Find(11)->actions_left == 1);
  CHECK(!d.EndTurn(12));          // not its turn
  CHECK(!d.Reaction(11));         // it acts: no reaction
  CHECK(d.EndTurn(11));           // the second one may finish first
  CHECK(d.Acting() == (Ids{10}));
  CHECK(!d.EndTurn(11));          // not twice
  CHECK(d.EndTurn(10));
  CHECK(d.Acting() == (Ids{1}));
  CHECK(d.EndTurn(1));
  CHECK(d.Acting() == (Ids{12}));
  CHECK(d.EndTurn(12));
  CHECK(d.Acting() == (Ids{20}));
  CHECK(d.EndTurn(20));
  CHECK(d.Acting() == (Ids{13, 14}));
  CHECK(d.EndTurn(13));           // the first one first: the other leads
  CHECK(d.Current() == 14);
  CHECK(d.Round() == 1);
  CHECK(d.EndTurn(14));
  CHECK(d.Round() == 2);
  CHECK(d.Acting() == (Ids{10, 11}));
}

TEST_CASE("tbc swarm: off, size limit, distance, two kinds side by side") {
  const auto who = Line({{10, 7}, {11, 7}, {12, 7}, {13, 7}, {14, 7}, {20, 9}, {21, 9}, {30, 0}, {31, 0}, {1, 0}});
  Director off(1, kRoundTicksPst);
  off.Start(who, 0);
  CHECK(off.Acting() == (Ids{10}));
  Director d(1, kRoundTicksPst);
  d.SetSwarmRule(3);
  d.Start(who, 0);
  CHECK(d.Acting() == (Ids{10, 11, 12}));
  for (int32_t id : {10, 11, 12}) CHECK(d.EndTurn(id));
  CHECK(d.Acting() == (Ids{13, 14}));  // the rest of the pack next, not the other kind with it
  for (int32_t id : {13, 14}) CHECK(d.EndTurn(id));
  CHECK(d.Acting() == (Ids{20, 21}));
  for (int32_t id : {20, 21}) CHECK(d.EndTurn(id));
  CHECK(d.Acting() == (Ids{30}));      // kind 0: alone
  Director far(1, kRoundTicksPst);
  far.SetSwarmRule(4, [](int32_t, int32_t b) { return b != 11; });  // 11 stands across the map
  far.Start(who, 0);
  CHECK(far.Acting() == (Ids{10}));    // the order is never jumped: 12 does not go ahead of 11
}

TEST_CASE("tbc swarm: deaths, side changes and joiners in the middle") {
  Director d(1, kRoundTicksPst);
  d.SetSwarmRule(4);
  d.Start(Line({{10, 7}, {11, 7}, {12, 7}, {1, 0}}), 0);
  CHECK(d.Acting() == (Ids{10, 11, 12}));
  d.Remove(10);  // the first one dies (an attack of opportunity)
  CHECK(d.Acting() == (Ids{11, 12}));
  d.Remove(12);
  CHECK(d.Acting() == (Ids{11}));
  d.Join({13, Side::Hostile, -500, 2, 100, 7, false});  // last in the order, after the party member
  CHECK(d.Acting() == (Ids{11}));                // nobody slips into a swarm that acts
  d.Remove(11);
  CHECK(d.Acting() == (Ids{1}));
  CHECK(d.EndTurn(1));
  CHECK(d.Acting() == (Ids{13}));

  Director c(1, kRoundTicksPst);
  c.SetSwarmRule(4);
  c.Start(Line({{10, 7}, {11, 7}, {12, 7}, {1, 0}}), 0);
  CHECK(c.SetSide(11, Side::Party));  // charmed in its turn: it ends that turn with the others
  CHECK(c.Acting() == (Ids{10, 11, 12}));
  for (int32_t id : {10, 11, 12, 1}) CHECK(c.EndTurn(id));
  CHECK(c.Round() == 2);
  CHECK(c.Acting() == (Ids{10}));     // now it stands between them, on the other side
  c.Remove(10);
  c.Remove(12);                       // no hostile left
  CHECK(!c.Running());
  CHECK(c.Acting().empty());
}

TEST_CASE("tbc shared turns: the party's neighbours act together, the foe goes once all of them are done") {
  Director d(1, kRoundTicksPst);
  d.SetShared(true);
  // Morte 1, the Nameless One 2, the foe 3
  d.Start(Line({{1, 0}, {2, 0}, {10, 0}}), 0);
  CHECK(d.Acting() == (Ids{1, 2}));
  CHECK(d.EndTurn(2));              // the Nameless One first
  CHECK(d.Acting() == (Ids{1}));    // on with Morte, not with the foe
  CHECK(d.Current() == 1);
  CHECK(!d.EndTurn(10));
  CHECK(!d.EndTurn(2));             // not twice
  CHECK(d.EndTurn(1));
  CHECK(d.Acting() == (Ids{10}));
  CHECK(d.Round() == 1);
  CHECK(d.EndTurn(10));
  CHECK(d.Round() == 2);
  CHECK(d.Acting() == (Ids{1, 2}));
  CHECK(d.EndTurn(1));              // the other way round
  CHECK(d.Acting() == (Ids{2}));
  CHECK(d.EndTurn(2));
  CHECK(d.Acting() == (Ids{10}));
}

TEST_CASE("tbc shared turns: budgets are their own, a foe between splits, no cap, off = one by one") {
  Director d(1, kRoundTicksPst);
  d.SetShared(true);
  d.SetSwarmRule(4, [](int32_t, int32_t) { return false; });  // a swarm's distance is no rule for the party
  d.Start(Line({{1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {10, 0}, {7, 0}, {8, 0}}), 0);
  CHECK(d.Acting() == (Ids{1, 2, 3, 4, 5, 6}));
  CHECK(d.BeginMove(1, 30));
  d.MoveFinished(1, 30);
  CHECK(d.Find(1)->move_left == 70);
  CHECK(d.Find(2)->move_left == 100);
  for (int32_t id : {3, 6, 5, 4}) CHECK(d.EndTurn(id));
  CHECK(d.Find(1)->move_left == 70);  // nobody begins it again
  CHECK(d.EndTurn(1));
  d.Remove(2);                        // the last one dies: the foe's turn
  CHECK(d.Acting() == (Ids{10}));
  CHECK(d.EndTurn(10));
  CHECK(d.Acting() == (Ids{7, 8}));
  Director off(1, kRoundTicksPst);
  off.Start(Line({{1, 0}, {2, 0}, {10, 0}}), 0);
  CHECK(off.Acting() == (Ids{1}));
  off.SetShared(true);                // switched on in the middle: from the next turn
  CHECK(off.Acting() == (Ids{1}));
  Director foes(1, kRoundTicksPst);
  foes.SetShared(true);               // no rule for foes
  foes.Start(Line({{10, 7}, {11, 7}, {1, 0}}), 0);
  CHECK(foes.Acting() == (Ids{10}));
}

TEST_CASE("tbc shared turns: an allied NPC acts on its own and breaks the party's run") {
  Director d(1, kRoundTicksPst);
  d.SetShared(true);
  d.SetSwarmRule(4, [](int32_t, int32_t) { return true; });  // no swarm rule reaches an ally
  // party member, allied neutral, party member, hostile
  d.Start({P(1, 60), A(20, 40), P(2, 20), H(10, -50)}, 0);
  CHECK((d.Order() == Ids{1, 20, 2, 10}));
  CHECK(d.Acting() == (Ids{1}));
  CHECK(!d.SwitchTo(2));              // the ally is not part of the party group
  CHECK(d.EndTurn(1));
  CHECK(d.Acting() == (Ids{20}));     // it acts on its own, not with either player
  CHECK(!d.SwitchTo(2));
  CHECK(d.EndTurn(20));
  CHECK(d.Acting() == (Ids{2}));
  CHECK(d.EndTurn(2));
  CHECK(d.Acting() == (Ids{10}));
  CHECK(d.EndTurn(10));
  CHECK(d.Round() == 2);
  CHECK(d.Acting() == (Ids{1}));

  Director before(1, kRoundTicksPst);
  before.SetShared(true);
  before.Start({A(20, 100), P(1, 50), P(2, 20), H(10, -50)}, 0);
  CHECK((before.Order() == Ids{20, 1, 2, 10}));
  CHECK(before.Acting() == (Ids{20}));  // an ally ahead of the party goes before it
  CHECK(before.EndTurn(20));
  CHECK(before.Acting() == (Ids{1, 2}));  // the players still share theirs
  CHECK(before.EndTurn(2));
  CHECK(before.Acting() == (Ids{1}));
  CHECK(before.EndTurn(1));
  CHECK(before.Acting() == (Ids{10}));

  Director swarm(1, kRoundTicksPst);
  swarm.SetSwarmRule(4, [](int32_t, int32_t) { return true; });
  swarm.Start({A(20, 40, 2, 7), A(21, 30, 2, 7), H(10, -50)}, 0);  // even if an ally were given a kind
  CHECK(swarm.Acting() == (Ids{20}));  // it never swarms
  CHECK(swarm.EndTurn(20));
  CHECK(swarm.Acting() == (Ids{21}));
}

TEST_CASE("tbc swarm: equal rolls of one kind stand together") {
  CHECK(InitBefore({4, false, 4, 30, 7}, {4, false, 4, 10, 9}));
  CHECK(InitBefore({4, false, 4, 10}, {4, false, 4, 30}));  // no kinds: by id, as ever
  CHECK(InitBefore({3, false, 3, 30, 9}, {4, false, 4, 10, 7}));
}

TEST_CASE("tbc swarm: who fits") {
  const int avg = 60;  // weak = 36 HP at most
  CHECK(FitsSwarm({"Cranium Rat", true, false, 3, 65}, avg, 60) == SwarmFit::Yes);
  CHECK(FitsSwarm({"Cranium Rat", true, true, 3, 65}, avg, 60) == SwarmFit::Caster);        // SPELRAT
  CHECK(FitsSwarm({"Curst Thug", true, false, 36, 300}, avg, 60) == SwarmFit::Yes);
  CHECK(FitsSwarm({"Curst Guard", true, false, 55, 3250}, avg, 60) == SwarmFit::Strong);
  CHECK(FitsSwarm({"Curst Guard", true, false, 55, 3250}, 100, 60) == SwarmFit::Yes);       // a later party
  CHECK(FitsSwarm({"Black Abishai", true, false, 60, 7000}, 200, 60) == SwarmFit::Worth);  // never
  CHECK(FitsSwarm({"Grillig", true, false, 24, 2300}, 40, 60) == SwarmFit::Worth);
  CHECK(SwarmXpLimit(20) == 1500);
  CHECK(SwarmXpLimit(65) == 3250);
  CHECK(SwarmXpLimit(200) == 5000);
  CHECK(FitsSwarm({"Hive Thug", false, false, 16, 65}, avg, 60) == SwarmFit::NotHostile);
  CHECK(FitsSwarm({"", true, false, 3, 65}, avg, 60) == SwarmFit::NoName);
  CHECK(FitsSwarm({"Cranium Rat", true, false, 10, 65}, 1, 60) == SwarmFit::Yes);           // vermin always
  CHECK(FitsSwarm({"Cranium Rat", true, false, 11, 65}, 1, 60) == SwarmFit::Strong);
  CHECK(FitsSwarm({"Cranium Rat", true, false, 0, 65}, avg, 60) == SwarmFit::Unknown);
  CHECK(FitsSwarm({"Cranium Rat", true, false, 3, INT32_MIN}, avg, 60) == SwarmFit::Unknown);
  CHECK(SwarmKind("Zombie") == SwarmKind("zombie"));
  CHECK(SwarmKind("Zombie") != SwarmKind("Zombie Worker"));
  CHECK(SwarmKind("") != 0);
  CHECK(AverageHp({30, 0, 90}) == 60);
  CHECK(AverageHp({}) == 0);
}

TEST_CASE("tbc director: reactions once per own turn, joiners wait if slot passed") {
  Director d(9, kRoundTicksPst);
  d.Start({P(1, 0), H(10, -50)}, 0);
  CHECK(d.Current() == 1);
  CHECK(d.Reaction(10));
  CHECK(!d.Reaction(10));
  CHECK(!d.Reaction(1));         // the mover cannot react on its own turn
  d.Join(H(11, 50));             // initiative far below current: slot passed
  CHECK(d.Find(11)->first_round == 2);
  d.Join(H(12, -60));            // acts later this round
  CHECK(d.Find(12)->first_round == 1);
  CHECK(d.EndTurn(1));
  CHECK(d.Current() == 10);
  CHECK(d.EndTurn(10));
  CHECK(d.Current() == 12);
  CHECK(d.EndTurn(12));
  CHECK(d.Round() == 2);
  CHECK(d.Current() == 11);      // now first in order
  CHECK(d.EndTurn(11));
  CHECK(d.EndTurn(1));
  CHECK(d.Current() == 10);
  CHECK(!d.Find(10)->reaction_used);  // refreshed at its turn start
}

TEST_CASE("tbc director: one that left and comes back (raised) is in the order again") {
  Director d(9, kRoundTicksPst);
  d.Start({P(1, 0), P(2, -10), H(10, -50)}, 0);
  d.Remove(2);  // died
  auto has = [&](int32_t id) { const auto o = d.Order(); return std::find(o.begin(), o.end(), id) != o.end(); };
  CHECK(!has(2) && d.Running());
  d.Join(P(2, -10));  // Raise Dead: before, its inactive entry blocked the join (S183)
  CHECK(has(2) && d.Find(2)->active);
  bool turn = false;
  for (int i = 0; i < 8 && !turn; ++i) {
    turn = d.Current() == 2;
    d.EndTurn(d.Current());
  }
  CHECK(turn);
  d.Join(P(2, -10));  // already in: nothing changes
  const auto order = d.Order();
  CHECK(std::count(order.begin(), order.end(), 2) == 1);
}

TEST_CASE("tbc director: death ends the fight, removal of current advances") {
  Director d(5, kRoundTicksPst);
  d.Start({P(1, 50), H(10, 0), H(11, -50)}, 0);
  d.Remove(1);                   // party gone -> end, hostile side wins
  auto ev = d.TakeEvents();
  CHECK(!d.Running());
  CHECK(Has(ev, EvType::CombatEnd));
  CHECK(ev.back().value == 1);

  Director e(5, kRoundTicksPst);
  e.Start({P(1, 50), H(10, 0), H(11, -50)}, 0);
  CHECK(e.EndTurn(1));
  CHECK(e.Current() == 10);
  e.Remove(10);                  // fled on its own turn
  CHECK(e.Running());
  CHECK(e.Current() == 11);
  e.Remove(11);
  CHECK(!e.Running());
  CHECK(e.TakeEvents().back().value == 0);  // party wins

  Director f(5, kRoundTicksPst);
  f.Start({P(1, 0)}, 0);         // nobody to fight: ends at once
  CHECK(!f.Running());
}

TEST_CASE("tbc sim: same seed, same fight; party wins with PST round length") {
  auto a = RunSim(1, kRoundTicksPst), b = RunSim(1, kRoundTicksPst);
  CHECK(a.winner == 0);
  CHECK(a.Summary() == b.Summary());
  CHECK(a.clock_ticks == (a.rounds - 1) * kRoundTicksPst);
  CHECK(a.swings >= 6);  // 6 hostile hp, every party swing hits
}

#include "modules/dev/autoload_logic.h"

TEST_CASE("dev autoload: continue after a stable start screen, script after a stable world") {
  using pstf::dev::Act;
  using pstf::dev::Autoload;
  using pstf::dev::Scr;
  Autoload a;
  for (uint32_t i = 0; i < 10; ++i) CHECK(a.Step(Scr::Other) == Act::None);  // movies, splash
  for (uint32_t i = 1; i < Autoload::kStartStable; ++i) CHECK(a.Step(Scr::Start) == Act::None);
  CHECK(a.Step(Scr::Start) == Act::Continue);
  for (int i = 0; i < 20; ++i) CHECK(a.Step(Scr::Load) == Act::None);
  CHECK(a.Step(Scr::World) == Act::None);
  CHECK(a.Step(Scr::Other) == Act::None);  // a flicker resets the count
  for (uint32_t i = 1; i < Autoload::kWorldStable; ++i) CHECK(a.Step(Scr::World) == Act::None);
  CHECK(a.Step(Scr::World) == Act::RunScript);
  CHECK(a.Step(Scr::World) == Act::None);  // once only

  Autoload b;
  Act last = Act::None;
  for (uint32_t i = 0; i <= Autoload::kTimeout; ++i) last = b.Step(Scr::Other);
  CHECK(last == Act::Fail);
  Autoload c;
  for (uint32_t i = 0; i < Autoload::kStartStable; ++i) c.Step(Scr::Start);
  c.ContinueFailed();
  CHECK(c.Step(Scr::World) == Act::None);
}

#include "modules/tbc/census.h"
#include "modules/tbc/turn_clock.h"

TEST_CASE("tbc census: start, join, leave") {
  Radii r;  // 450 / 650 / 1100
  std::vector<Seen> w = {
      {1, true, 2, true, 1000, 1000},     // party (EA PC)
      {2, true, 2, true, 1040, 1000},     // party
      {10, false, 255, true, 1300, 1000}, // hostile 300 px away: inside start radius
      {11, false, 255, true, 1600, 1000}, // hostile 600: joins, does not start
      {12, false, 128, true, 1010, 1000}, // neutral next to us: never joins
      {13, false, 255, false, 1001, 1000},// dead hostile
      {14, false, 255, true, 3000, 1000}, // far hostile
  };
  auto c = Census(w, {}, false, r);
  CHECK(c.start);
  std::vector<int32_t> ids;
  for (auto& s : c.join) ids.push_back(s.id);
  std::sort(ids.begin(), ids.end());
  CHECK((ids == std::vector<int32_t>{1, 2, 10, 11}));

  w[2].x = 1600;  // nearest hostile now 600 away: no fight yet
  CHECK(!Census(w, {}, false, r).start);
  // vertical distance counts 4/3 more (isometric): 340 px up = 453 on the ellipse
  CHECK(!Near(0, 0, 0, 340, 450));
  CHECK(Near(0, 0, 0, 337, 450));

  // running: 10 died, 14 fled out of range was never in; 11 runs off beyond 1100
  w[2].alive = false;
  w[3].x = 2200;
  auto d = Census(w, {1, 2, 10, 11}, true, r);
  std::sort(d.leave.begin(), d.leave.end());
  CHECK((d.leave == std::vector<int32_t>{10, 11}));
  CHECK(d.join.empty());
  // a party member who left the area (not in the list) leaves too
  auto e = Census({w[0]}, {1, 2}, true, r);
  CHECK((e.leave == std::vector<int32_t>{2}));
}

TEST_CASE("tbc census: unseen hostiles (closed room, S182) start nothing and do not join") {
  Radii r;
  auto ids = [](const CensusOut& c) {
    std::vector<int32_t> v;
    for (const auto& s : c.join) v.push_back(s.id);
    std::sort(v.begin(), v.end());
    return v;
  };
  std::vector<Seen> w = {
      {1, true, 2, true, 1000, 1000},
      {10, false, 255, true, 1300, 1000},  // guard behind a closed door, 300 px
      {11, false, 255, true, 1400, 1000},  // its neighbour, seen
  };
  w[1].seen = false;
  w[2].seen = false;
  CHECK(!Census(w, {}, false, r).start);  // nobody seen, nobody engaged: no fight
  r.sees = false;
  CHECK(Census(w, {}, false, r).start);   // the toggle: distance alone
  r.sees = true;
  w[2].seen = true;
  auto c = Census(w, {}, false, r);
  CHECK(c.start);
  CHECK((ids(c) == std::vector<int32_t>{1, 11}));  // the hidden guard stays out
  // engaged although unseen: it attacks a party member, or a party member targets it
  w[2].seen = false;
  w[1].fighting = true, w[1].target = 1;
  CHECK(Census(w, {}, false, r).start);
  w[1].fighting = false, w[1].target = -1;
  w[0].target = 10;
  CHECK(Census(w, {}, false, r).start);
  w[0].target = -1;
  // running: an unseen one in join range waits; once it comes through the door (seen) it joins
  CHECK(Census(w, {1, 11}, true, r).join.empty());
  w[1].seen = true;
  CHECK((ids(Census(w, {1, 11}, true, r)) == std::vector<int32_t>{10}));
}

TEST_CASE("tbc census: a neutral fighting a combatant joins on the other side") {
  Radii r;
  auto find = [](const CensusOut& c, int32_t id) -> const Seen* {
    for (const auto& s : c.join)
      if (s.id == id) return &s;
    return nullptr;
  };
  std::vector<Seen> w = {
      {1, true, 2, true, 1000, 1000},
      {10, false, 255, true, 1300, 1000},                 // hostile: starts the fight
      {20, false, 128, true, 1350, 1000, 10, true},        // neutral attacking the hostile
      {21, false, 128, true, 1100, 1000, 10, false},       // neutral whose last target was it, now idle
      {22, false, 128, true, 1400, 1000, 23, true},        // neutral attacking neutral 23 ...
      {23, false, 128, true, 1450, 1000, 10, true},        // ... who attacks the hostile: both join
      {24, false, 128, true, 1500, 1000, 25, true},        // neutral vs neutral, nobody in the fight
      {25, false, 128, true, 1550, 1000, 24, true},
      {26, false, 128, true, 2500, 1000, 10, true},        // fights the hostile but beyond the join radius
  };
  auto c = Census(w, {}, false, r);
  CHECK(c.start);
  CHECK(find(c, 20) && find(c, 20)->ally);
  CHECK(!find(c, 21));
  CHECK(find(c, 23) && find(c, 23)->ally);
  CHECK(find(c, 22) && !find(c, 22)->ally);  // it attacks the party's side
  CHECK(!find(c, 24) && !find(c, 25) && !find(c, 26));
  CHECK(c.join.size() == 5);  // 1, 10, 20, 22, 23

  // running: the hostile (10, hostile side) attacks neutral 21 on its turn: 21 joins on the party side;
  // a neutral attacking the party (1) joins on the hostile side
  w[1].target = 21, w[1].fighting = true;
  w[7] = {27, false, 128, true, 1050, 1000, 1, true};
  auto d = Census(w, {1, 10, 20, 22, 23}, true, r, {10, 22});
  CHECK(find(d, 21) && find(d, 21)->ally);
  CHECK(find(d, 27) && !find(d, 27)->ally);
  CHECK(!find(d, 24));
  CHECK(d.join.size() == 2);
  // nobody fighting: no neutral joins
  for (auto& s : w) s.fighting = false;
  CHECK(Census(w, {1, 10}, true, r, {10}).join.empty());
}

TEST_CASE("tbc turn clock: budget of busy ticks, AI idle end, party waits") {
  TurnClock ai(51, false);
  CHECK(ai.Feed(10, false) == TurnEnd::No);  // thinking
  CHECK(ai.Feed(10, true) == TurnEnd::No);   // attacking
  CHECK(ai.Feed(5, false) == TurnEnd::No);
  CHECK(ai.Feed(3, false) == TurnEnd::Idle); // 8 idle ticks after acting
  TurnClock lazy(51, false);
  CHECK(lazy.Feed(29, false) == TurnEnd::No);
  CHECK(lazy.Feed(1, false) == TurnEnd::Idle);  // nothing chosen in 2 s
  TurnClock busy(51, false);
  CHECK(busy.Feed(50, true) == TurnEnd::No);
  CHECK(busy.Feed(1, true) == TurnEnd::Budget);
  TurnClock pc(51, true);
  CHECK(pc.Feed(10000, false) == TurnEnd::No);  // the player thinks for free
  CHECK(pc.Feed(30, true) == TurnEnd::No);
  CHECK(pc.Feed(500, false) == TurnEnd::No);   // walked, now waits for more orders
  CHECK(pc.Feed(21, true) == TurnEnd::Budget);
  CHECK(pc.busy == 51);
}

// ---- action economy, movement line, HUD text ---------------------------------------------------
#include "modules/tbc/economy.h"
#include "modules/tbc/combat_log.h"
#include "modules/tbc/hover.h"
#include "modules/tbc/attack_die.h"
#include <cmath>
#include "modules/tbc/round_rules.h"
#include "modules/tbc/hud.h"
#include "modules/tbc/approach.h"
#include "modules/tbc/path_line.h"

TEST_CASE("tbc economy: feet on the 16x12 cell metric") {
  CHECK(FeetBetween(0, 0, 16, 0) == 1.0);
  CHECK(FeetBetween(0, 0, 0, 12) == 1.0);
  CHECK(FeetBetween(0, 0, 48, 48) == 5.0);  // 3 ft across, 4 ft down
  CHECK(IsMoveAction(23) && IsMoveAction(22) && !IsMoveAction(3) && !IsMoveAction(31));
  CHECK(IsIdleAction(0) && !IsIdleAction(3));
}

TEST_CASE("tbc economy: walking spends feet and stops when they are gone") {
  Economy e(31, 51, true);
  auto st = e.Feed(1, 10, true, 23);  // MoveToPoint, 10 ft
  CHECK(st.stop == Stop::None && !st.hold_walk && !st.end_turn);
  CHECK(e.move_ft == 21.0);
  e.Feed(1, 15, true, 23);
  st = e.Feed(1, 10, true, 23);  // overshoot: clamp at 0, path still wants more
  CHECK(e.move_ft == 0.0);
  CHECK(st.stop == Stop::OutOfMove && st.hold_walk);
  CHECK(!e.action_used);
  st = e.Feed(1, 0, false, 0);  // cleared; action still free: party turn goes on
  CHECK(!st.end_turn);
  CHECK(e.Feed(1, 40, false, 0).hold_walk);  // a teleport-sized jump is not walking
  CHECK(e.move_ft == 0.0);
}

TEST_CASE("tbc economy: one action, one attack round, then nothing else") {
  Economy e(31, 51, true);
  auto st = e.Feed(1, 3, true, 3);  // Attack: walking up to the target, not the action yet
  CHECK(!e.action_used);
  st = e.Feed(10, 0, false, 3);  // in reach: swinging
  CHECK(e.action_used && e.acting && st.stop == Stop::None);
  st = e.Feed(40, 0, false, 3);  // 50 ticks
  CHECK(e.acting);
  st = e.Feed(1, 0, false, 3);  // 51 = one round
  CHECK(st.stop == Stop::RoundDone && !e.acting);
  st = e.Feed(1, 0, false, 0);
  CHECK(!st.end_turn);  // 28 ft of movement left
  st = e.Feed(1, 0, false, 31);  // Spell: no action left
  CHECK(st.stop == Stop::NoAction);
  e.Feed(1, 15, true, 23);
  st = e.Feed(1, 15, true, 23);  // walk the rest
  CHECK(st.stop == Stop::OutOfMove);
  st = e.Feed(1, 0, false, 0);
  CHECK(st.end_turn);
}

TEST_CASE("tbc economy: a cast ends when the engine finishes it") {
  Economy e(31, 51, true);
  e.Feed(1, 0, false, 31);
  CHECK(e.acting);
  auto st = e.Feed(20, 0, false, 0);  // casting done after 20 ticks
  CHECK(!e.acting && e.action_used && st.stop == Stop::None);
}

TEST_CASE("tbc economy: AI turns end after acting or idling, never hang") {
  Economy a(31, 51, false);
  a.Feed(1, 0, false, 3);
  auto st = a.Feed(51, 0, false, 3);
  CHECK(st.stop == Stop::RoundDone);
  st = a.Feed(8, 0, false, 0);
  CHECK(st.end_turn);
  Economy idle(31, 51, false);
  auto think = idle.Feed(17, 0, false, 0);  // a script pass comes every 16 ticks: no nudge before it had one
  CHECK(!think.end_turn && !think.nudge);
  auto n = idle.Feed(1, 0, false, 0);  // 18 ticks of thinking, nothing chosen: nudge, once
  CHECK(n.nudge && !n.end_turn);
  CHECK(!idle.Feed(19, 0, false, 0).nudge);
  CHECK(idle.Feed(1, 0, false, 0).end_turn);  // nudged, still nothing after 20 ticks
  // Hive Wizard: its first pass was SetGlobal; Help (instant), the spell came with the next one, 16 ticks later
  Economy busy(31, 51, false);
  busy.Feed(16, 0, false, 0);
  CHECK(busy.ScriptBookkept());
  CHECK(!busy.Feed(17, 0, false, 0).nudge);
  CHECK(!busy.Feed(1, 0, false, 31).nudge);  // its Spell
  CHECK(!busy.ScriptBookkept());             // it has acted
  Economy chat(31, 51, false);  // a script that chats on every pass: the attack order comes after three
  uint32_t t = 0;
  bool nudge = false;
  while (!nudge && t < 200) {
    nudge = chat.Feed(1, 0, false, 0).nudge;
    if (++t % 16 == 0) chat.ScriptBookkept();
  }
  CHECK(nudge && t == 3 * 16 + 18);
  const uint16_t call[] = {0, 30, 17}, cast[] = {0, 30, 31}, wait[] = {0, 30, 63}, none[] = {0, 0};
  CHECK(OnlyBookkeeping(call, 3));
  CHECK(!OnlyBookkeeping(cast, 3) && !OnlyBookkeeping(wait, 3) && !OnlyBookkeeping(none, 2));
  Economy stuck(31, 51, false);
  bool ended = false;
  for (int i = 0; i < 200 && !ended; ++i) ended = stuck.Feed(1, 0, true, 23).end_turn;  // path never walked
  CHECK(ended);
}

TEST_CASE("tbc economy: a panicked creature's flee walk is its turn (engine-driven AI)") {
  // Horror on a thug: the engine's actions were Panic 24, 184, then a 354 walk; the settle rule held the walk
  Economy held(31, 51, false);
  held.Feed(1, 0, false, 24);
  EconomyStep st;
  for (int i = 0; i < 10; ++i) st = held.Feed(1, 0, false, 0);
  st = held.Feed(1, 0, true, 354);
  CHECK(st.hold_walk || st.end_turn);  // a normal AI: no wandering after its action
  Economy p(31, 51, false);
  p.engine_driven = true;
  p.Feed(1, 0, false, 24);
  bool ended = false;
  double walked = 0;
  for (int i = 0; i < 200 && !ended; ++i) {
    st = p.Feed(1, 0.5, true, 354);
    CHECK(!st.hold_walk || !p.MoveLeft());
    walked = p.walked_ft;
    ended = st.end_turn;
  }
  CHECK(walked > 30.9);  // it fled its whole movement
  st = p.Feed(1, 0, false, 354);
  CHECK(st.end_turn);
  Economy wander(31, 51, false);  // confused, "wander away": its RandomWalk is a walk, not an ignored wait
  wander.engine_driven = true;
  st = wander.Feed(1, 0.5, true, 85);
  CHECK(!st.end_turn && !st.hold_walk && !st.nudge);
  Economy c(31, 51, false);  // confused, standing (RandomTurn): ends on the idle wait, no nudge
  c.engine_driven = true;
  ended = false;
  for (int i = 0; i < 200 && !ended; ++i) ended = c.Feed(1, 0, false, 0).end_turn;
  CHECK(ended);
}

TEST_CASE("tbc economy: script waits are free; walking up to attack is movement, not the round") {
  CHECK(IsIdleAction(368) && IsIdleAction(84) && IsIdleAction(30) && !IsIdleAction(31) && !IsIdleAction(113));
  Economy w(31, 51, false);
  auto st = w.Feed(10, 0, false, 368);  // WaitRandom from its script: not an action
  CHECK(!w.action_used && !w.acting && st.stop == Stop::None);
  // Enemy attacking from 25 ft away: path search pending (no path, not moving), then it walks.
  Economy e(31, 51, false);
  e.Feed(2, 0, false, 3);  // Attack chosen, path not back yet
  CHECK(e.action_used && e.acting);
  double walked = 0;
  for (int i = 0; i < 60; ++i) {  // 60 ticks of walking at 0.4 ft per tick = 24 ft
    st = e.Feed(1, 0.4, true, 3);
    walked += 0.4;
    CHECK(st.stop == Stop::None);
  }
  CHECK(e.acting && e.move_ft < 31 - 23.9);  // the walk was not cut by the 51-tick round
  for (int i = 0; i < 48; ++i) st = e.Feed(1, 0, false, 3);  // swinging: 2 + 49 = 51 standing ticks
  CHECK(st.stop == Stop::None);
  st = e.Feed(1, 0, false, 3);
  CHECK(st.stop == Stop::RoundDone);
}

TEST_CASE("tbc path line: hidden while the creature casts") {
  CHECK(ShowPathLine(true, 0));     // no action: the walk preview
  CHECK(ShowPathLine(true, 23));    // MoveToPoint
  CHECK(!ShowPathLine(true, 31));   // Spell (also its walk into range)
  CHECK(!ShowPathLine(true, 95));   // SpellPoint
  CHECK(!ShowPathLine(true, 191));  // SpellNoDec
  CHECK(!ShowPathLine(false, 0));   // not the party's turn
  CHECK(!ShowPathLine(true, 34));   // UseItem
  CHECK(!ShowPathLine(true, 97));   // UseItemPoint
}

TEST_CASE("tbc move preview: none until the caster can act again") {
  PreviewGate g;
  g.show_line = g.party = g.move_left = true;
  CHECK(ShowMovePreview(g));
  CHECK(std::string(PreviewBlock(g)).empty());
  PreviewGate c = g;
  c.cast_live = true;  // the action ended, the spell still goes off
  CHECK(!ShowMovePreview(c));
  CHECK(std::string(PreviewBlock(c)) == "casting");
  c = g;
  c.since_flying = 0;  // its projectile is in the air
  CHECK(std::string(PreviewBlock(c)) == "projectile");
  c.since_flying = kPreviewSettleTicks - 1;
  CHECK(!ShowMovePreview(c));
  c.since_flying = kPreviewSettleTicks;  // landed: it may walk again
  CHECK(ShowMovePreview(c));
  c = g;
  c.acting = true;
  CHECK(std::string(PreviewBlock(c)) == "acting");
  c = g;
  c.aiming = true;
  CHECK(std::string(PreviewBlock(c)) == "aiming");
  c = g;
  c.move_left = false;
  CHECK(!ShowMovePreview(c));
  c = g;
  c.show_line = false;  // SpellNoDec ordered (ShowPathLine false)
  CHECK(std::string(PreviewBlock(c)) == "cast order");
}

TEST_CASE("tbc move preview: none over the interface or a creature, but the walk into reach shows while aiming") {
  PreviewGate g;
  g.show_line = g.party = g.move_left = true;
  PreviewGate c = g;
  c.over_ui = true;
  CHECK(std::string(PreviewBlock(c)) == "over the interface");
  c.approach = true;  // aiming, with the mouse back on the hotbar: still none
  CHECK(!ShowMovePreview(c));
  c = g;
  c.creature = true;  // an ally: a click selects or talks
  CHECK(std::string(PreviewBlock(c)) == "a creature");
  c.approach = true;  // a foe: the walk into reach
  CHECK(ShowMovePreview(c));
  c = g;
  c.aiming = c.approach = true;
  CHECK(ShowMovePreview(c));
  c.move_left = false;  // no feet: the line is red and says "Too far!"
  CHECK(ShowMovePreview(c));
  c.acting = true;
  CHECK(!ShowMovePreview(c));
}

TEST_CASE("tbc path line: rounded corners, even points, px and feet along it") {
  const auto l = SmoothLine({0, 0}, {{160, 0}, {160, 120}});
  CHECK(l.front().x == 0 && l.front().y == 0 && l.front().px == 0);
  CHECK(l.back().x == 160 && l.back().y == 120);
  bool corner = false;
  for (size_t i = 1; i < l.size(); ++i) {
    CHECK(l[i].px > l[i - 1].px);
    CHECK(l[i].feet > l[i - 1].feet);
    CHECK(std::hypot(l[i].x - l[i - 1].x, l[i].y - l[i - 1].y) <= 6.01);
    corner = corner || (l[i].x == 160 && l[i].y == 0);
    // never further than the corner's own cut from the walk
    CHECK((l[i].y <= 22.f && l[i].x <= 160.f) || std::abs(l[i].x - 160.f) < 0.01f);
  }
  CHECK(!corner);                                        // rounded off
  CHECK(l.back().feet < 20.0 && l.back().feet > 18.0);   // 20 ft of walk, a little less over the curve
  CHECK(SmoothLine({5, 5}, {{5, 5}}).empty());
  CHECK(SmoothLine({0, 0}, {{0, 0}, {0, 30}, {0, 30}}).back().px == 30.f);
}

TEST_CASE("tbc approach: the engine's ranges") {
  // Litany of Curses: range 50 -> 52 cells, round
  const Reach s = SpellReach(50);
  CHECK(s.cells == 52 && s.limit && s.sight && !s.squares);
  CHECK(WithinReach(s, {0, 0}, {52 * 16, 0}));
  CHECK(!WithinReach(s, {0, 0}, {53 * 16, 0}));
  CHECK(!WithinReach(s, {0, 0}, {52 * 16, 12}));  // 52^2 + 1^2 > 52^2
  CHECK(WithinReach(SpellReach(kNoRangeLimit), {0, 0}, {5000, 5000}));
  CHECK(WithinReach(SpellReach(1), {0, 0}, {48, 0}) && !WithinReach(SpellReach(1), {0, 0}, {64, 0}));  // touch: 3 cells
  const Reach i = ItemReach(20, 3, 3);  // 20 + (1 + 1 - 1)
  CHECK(i.cells == 21 && i.sight);
  CHECK(ItemReach(1, 3, 0).cells == 2 && !ItemReach(1, 3, 0).sight);
  CHECK(!ItemReach(kNoRangeLimit, 3, 3).limit && !ItemReach(kNoRangeLimit, 3, 3).sight);
  const Reach m = AttackReach(1, false, 3, 3, false);  // melee: squares
  CHECK(m.cells == ReachCells(1, 3, 3) && m.squares);
  CHECK(WithinReach(m, {0, 0}, {m.cells * 16, m.cells * 12}));  // a corner counts as near as a side
  CHECK(AttackReach(1, false, 3, 3, true).cells == m.cells + 1);
  CHECK(!AttackReach(30, true, 3, 3, false).squares);
}

TEST_CASE("tbc approach: walks just close enough, and says when that is too far") {
  // a touch spell (3 cells) at a target 320 px east: it stops 3 cells short
  const Pt target{328, 6};
  const auto can = [&](Pt p) { return WithinReach(SpellReach(1), p, target); };
  Approach a = WalkIntoReach({8, 6}, {target}, can);
  CHECK(a.reached && a.pts.size() == 1);
  CHECK(target.x / 16 - a.pts[0].x / 16 == 3);
  CHECK(std::abs(a.feet - (a.pts[0].x - 8) / 16.0) < 1e-9);
  CHECK(!TooFar(a, 31.0));
  CHECK(!TooFar(a, a.feet + 0.5));
  CHECK(TooFar(a, a.feet));
  CHECK(TooFar(a, 0.0));  // no feet left
  // in reach already: no walk, never too far
  a = WalkIntoReach({300, 6}, {target}, can);
  CHECK(a.reached && a.pts.empty() && a.feet == 0);
  CHECK(!TooFar(a, 0.0));
  // no way there
  a = WalkIntoReach({8, 6}, {}, can);
  CHECK(!a.reached && TooFar(a, 31.0));
  // a wall until the corner is turned (line of sight): the first spot past it
  const auto sees = [&](Pt p) { return p.y >= 60; };
  a = WalkIntoReach({0, 0}, {{100, 0}, {100, 120}}, sees);
  CHECK(a.reached && a.pts.size() == 2 && a.pts[1].x == 100 && a.pts[1].y >= 60 && a.pts[1].y < 65);
}

TEST_CASE("tbc economy: a party order that has to walk is not the action; out of feet it stops at once") {
  // the bug: Morte, no feet left, Litany of Curses at someone too far. The engine searches a path it never gets.
  Economy e(31, 51, true);
  e.move_ft = 0;
  EconomyStep st = e.Feed(1, 0, false, 191, true);
  CHECK(st.stop == Stop::OutOfMove);
  CHECK(!e.action_used && !e.acting);
  st = e.Feed(1, 0, false, 0);  // the order was cleared: the turn goes on, the action is still there
  CHECK(st.stop == Stop::None && !st.end_turn && !e.action_used);
  // feet left: searching, walking, then the cast takes the action
  Economy w(31, 51, true);
  CHECK(w.Feed(1, 0, false, 191, true).stop == Stop::None);
  CHECK(!w.action_used);
  w.Feed(1, 1, true, 191);
  CHECK(!w.action_used);
  w.Feed(1, 0, false, 191);
  CHECK(w.action_used && w.acting);
  w.Feed(1, 0, false, 0);
  // the action is spent: a second order is refused before it walks anywhere
  st = w.Feed(1, 0, false, 191, true);
  CHECK(st.stop == Stop::NoAction);
  // a move order in search with no feet stops too
  Economy m(31, 51, true);
  m.move_ft = 0;
  CHECK(m.Feed(1, 0, false, 23, true).stop == Stop::OutOfMove);
}

TEST_CASE("tbc path line: cells decode as AIUpdateWalk, dots split at the budget") {
  const Grid g;
  // cell = (GRID_ACTUALY - 1 - y) * GRID_ACTUALX + x
  const Pt p = CellCentre((320 - 1 - 10) * 320 + 5, g);
  CHECK(p.x == 5 * 16 + 8 && p.y == 10 * 12 + 6);
  const Pt from{0, 0};
  const std::vector<Pt> nodes = {{160, 0}, {160, 120}};  // 10 ft across, then 10 ft down
  CHECK(PathFeet(from, nodes) == 20.0);
  const auto dots = PathDots(from, nodes, 12.0, 2.0, 40);
  CHECK(dots.size() == 10);
  CHECK(dots[0].p.x == 32 && dots[0].p.y == 0 && dots[0].reachable);
  CHECK(dots[5].reachable && !dots[6].reachable);  // 12 ft reachable, 14 ft not
  CHECK(dots[9].p.x == 160 && dots[9].p.y == 120);
  CHECK(PathDots(from, nodes, 12.0, 2.0, 3).size() == 3);
}

TEST_CASE("tbc hud: menu text and Lua data") {
  const std::string m = BuildHudMenu();
  CHECK(m.find("name 'PSTF_TBC'") != std::string::npos);
  CHECK(m.find("name \"pstfCardImg12\"") != std::string::npos);
  CHECK(m.find("pstfDot1\"") == std::string::npos);  // the line is drawn by the engine now
  CHECK(m.find("pstfOrigPortraitL") != std::string::npos);
  CHECK(m.find("action \"PSTF_PlayerEndTurn()\"") != std::string::npos);
  CHECK(m.find("name 'PSTF_STATUS'") != std::string::npos);
  CHECK(m.find("pstfHudGuard") != std::string::npos);
  CHECK(std::count(m.begin(), m.end(), '`') == 2);  // one inline Lua chunk
  CHECK(std::count(m.begin(), m.end(), '{') == std::count(m.begin(), m.end(), '}'));
  HudView v;
  v.on = true;
  v.round = 2;
  v.party_turn = true;
  v.move_ft = 12.5;
  v.max_ft = 31;
  HudCard c;
  c.id = 7;
  c.bestiary = 43;
  c.name_ref = 274;
  c.name = "a \"b\"";
  c.hp = 5;
  c.max_hp = 10;
  c.active = true;
  v.cards.push_back(c);
  v.dots = {1, 2};
  const std::string lua = BuildHudLua(v);
  CHECK(lua.find("round=2,slot=-1,party=true,move=12.50,maxMove=31.00") != std::string::npos);
  CHECK(lua.find("{id=7,best=43,pic='',name=274,hp=5,maxhp=10,foe=false,active=true,done=false,str=\"a b\",red=0.000,grey=false,"
                 "dim=false,dying=false,fall=0.000,da=1.000,slot=1.000,big=0.000,wait=false,ready=false,sw=false,st={}}") != std::string::npos);
  // a card's statuses, grey, and a dead card's fall (card_fx.h)
  c.grey = true, c.dying = true, c.red = 1, c.fall = 0.25, c.alpha = 0.5, c.slot = 0.75, c.big = 0.5;
  c.icons.push_back(StatusIconView{"SPWI101", "IBLESS", 100, "", 3, false, {1, 2, 12, 12}, {{0, 0, 16, 2}}});
  v.cards = {c};
  CHECK(BuildHudLua(v).find("red=1.000,grey=true,dim=false,dying=true,fall=0.250,da=0.500,slot=0.750,big=0.500,wait=false,ready=false,sw=false,st={{b=\"IBLESS\",n=100,r=3,"
                            "d=false,fit={1,2,12,12},f={0,0,16,2,}},}}") != std::string::npos);
  CHECK(m.find("name \"pstfCardGrey1\"\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfCardGrey(1)\"") != std::string::npos);
  CHECK(m.find("pstfStripBg") == std::string::npos);  // no panel behind the row: a dead card's gap shows the world
  CHECK(m.find("pstfSt101_6I") != std::string::npos && m.find("pstfSt112_6I") != std::string::npos);  // icons under every card
  const std::string falls = BuildCardFallMenu();
  CHECK(falls.find("name 'PSTF_CFALL4'") != std::string::npos && falls.find("PSTF_CFALL5") == std::string::npos);
  CHECK(falls.find("opacity lua \"pstfFallAlpha(1)\"") != std::string::npos);
  CHECK(std::count(falls.begin(), falls.end(), '{') == std::count(falls.begin(), falls.end(), '}'));
  CHECK(lua.find("dots={1,2},rdots={}") != std::string::npos);
  CHECK(lua.find(",aoo=false") != std::string::npos);
  v.provokes = true;  // the previewed walk leaves a foe's reach: the "Provokes attack of opportunity" line
  CHECK(BuildHudLua(v).find(",aoo=true") != std::string::npos);
}

#include "modules/tbc/path_preview.h"

TEST_CASE("tbc preview: A* around a wall, smoothed to turning points") {
  // 10x10 open grid with a wall at x=5, y=0..7 (gap at y=8,9).
  auto cost = [](int x, int y) { return (x == 5 && y <= 7) ? kImpassable : 1; };
  const auto p = FindCellPath({1, 1}, {8, 1}, cost, 10000, 10, 10);
  CHECK(!p.empty());
  CHECK(p.front().x == 1 && p.front().y == 1);
  CHECK(p.back().x == 8 && p.back().y == 1);
  for (size_t i = 1; i < p.size(); ++i) CHECK(LineWalkable(p[i - 1], p[i], cost));
  bool below = false;
  for (const Pt& q : p) below = below || q.y >= 8;
  CHECK(below);              // it goes round through the gap
  CHECK(p.size() <= 5);      // smoothed, not one point per cell
  // Straight line when nothing is in the way.
  const auto s = FindCellPath({0, 0}, {9, 0}, [](int, int) { return 1; }, 10000, 10, 10);
  CHECK(s.size() == 2);
  // Unreachable goal and blocked goal give nothing; so does a tiny search budget.
  CHECK(FindCellPath({1, 1}, {5, 3}, cost, 10000, 10, 10).empty());
  auto boxed = [](int x, int y) { return (x >= 6 && y >= 6 && (x == 6 || y == 6)) ? kImpassable : 1; };
  CHECK(FindCellPath({1, 1}, {8, 8}, boxed, 10000, 10, 10).empty());
  CHECK(FindCellPath({1, 1}, {8, 1}, cost, 5, 10, 10).empty());
  // Uniform cost 5 (the engine's open ground): with min_cost the search stays narrow.
  auto five = [](int, int) { return 5; };
  CHECK(FindCellPath({0, 0}, {60, 40}, five, 200, 100, 100, 5).size() == 2);
}

TEST_CASE("tbc hover: hit chance from THAC0 and AC, 5..95 %") {
  CHECK(NeedsToHit(17, 9) == 8);
  CHECK(HitChancePercent(17, 9) == 65);   // needs 8: faces 8..20 = 13 of 20
  CHECK(HitChancePercent(12, 2) == 55);   // the 64-HP undead (THAC0 12) against AC 2: needs 10
  CHECK(HitChancePercent(20, -10) == 5);  // needs 30: only a natural 20
  CHECK(HitChancePercent(5, 10) == 95);   // needs -5: all but a natural 1
  CHECK(HitChanceNatural(1) == 100);      // a helpless target: no roll can miss
  CHECK(HitChanceNatural(2) == 95);
  CHECK(HitChanceNatural(8) == 65);
  CHECK(HitChanceNatural(20) == 5);
  CHECK(HitChanceNatural(0) == 0);
}

TEST_CASE("tbc hover: no attack cursor and no chance once the party member's action is used") {
  CHECK(AttackCursorShows(true, true, false));
  CHECK(!AttackCursorShows(true, true, true));
  CHECK(AttackCursorShows(true, false, true));   // somebody else's turn: nobody is selected, the engine shows no axe anyway
  CHECK(AttackCursorShows(false, false, true));  // no fight: vanilla
}

TEST_CASE("tbc hover: the hit chance stays with the attack cursor a weapon switch leaves") {
  CHECK(HitChanceCursor(0, 0));                    // the normal cursor
  CHECK(HitChanceCursor(1, kCursorModeAttack));    // a weapon of the action bar clicked: target mode, attack cursor
  CHECK(!HitChanceCursor(1, 20));                  // a spell's target cursor
  CHECK(!HitChanceCursor(1, 18));                  // talk
  CHECK(!HitChanceCursor(1, 24));                  // pick a lock / pocket
}

TEST_CASE("tbc hover: the card shows always, in fights only, or never ([tbc] hover_card)") {
  CHECK(HoverCardShows(kCardAlways, false));
  CHECK(HoverCardShows(kCardAlways, true));
  CHECK(!HoverCardShows(kCardInFights, false));
  CHECK(HoverCardShows(kCardInFights, true));
  CHECK(!HoverCardShows(kCardNever, true));
  CHECK(!HoverCardShows(kCardNever, false));
}

TEST_CASE("tbc hover: the engine's head text only where the card does not say it ([tbc] head_text)") {
  const int32_t dakkon = 0x880088, drunk = 0x80008;
  CHECK(!HeadTextShows(true, dakkon, dakkon));  // the card at the top shows Dak'kon: no "Dak'kon 66/66" over him
  CHECK(HeadTextShows(true, drunk, -1));        // card off (in fights only, out of one): the engine's text
  CHECK(HeadTextShows(true, drunk, dakkon));
  CHECK(!HeadTextShows(false, drunk, -1));      // the default: never
}

TEST_CASE("tbc hover: the engine's pick (what a click selects or attacks), candidates only") {
  const std::vector<int32_t> c = {0x870087, 0x180018};
  CHECK(HoverPick(c, 0x180018) == 0x180018);  // the thug's selection circle is under the mouse
  CHECK(HoverPick(c, -1) == -1);              // nothing picked: no card
  CHECK(HoverPick(c, 0x510051) == -1);        // a bystander outside the fight (or a door): no card
  CHECK(HoverPick({}, 0x180018) == -1);
}

TEST_CASE("tbc attack die: spins while the swing is on, settles on the roll, never waits") {
  AttackDie d;
  CHECK(!d.Visible());
  d.Swinging(1000, 7, 9, true);  // its attack animation begins
  CHECK(d.phase == AttackDie::Spin && d.actor == 7 && d.target == 9 && d.Alpha(1000) == 1.0);
  d.Swinging(1500, 7, 9, false);
  CHECK(d.phase == AttackDie::Spin && d.spin_t0 == 1000);  // keeps spinning, same throw
  // the engine rolled: the settle starts at once (nothing is held for the die)
  d.Rolled(1800, 7, 9, 14, 17, 15, true, false, 0);
  CHECK(d.phase == AttackDie::Result && d.land_t == 1800 && !d.Settled(1800));
  CHECK(d.settle_ms >= kSettleMin && d.settle_ms <= kSettleMax);
  // no jump at the landing: the settle starts from the spin's own pose
  const auto b = SpinPose(800, d.th);
  CHECK(ad::PoseDistance(d.FrameAt(1800).pose, b) < 1e-6);
  const uint32_t up = 1800 + static_cast<uint32_t>(d.settle_ms) + 1;
  CHECK(d.Settled(up));
  const auto fr = d.FrameAt(up);
  CHECK(ad::FrontFace(fr.pose) == ad::FaceOf(14) && fr.front_face == ad::FaceOf(14) && fr.front_text == 14);
  CHECK(d.Look(up) == DieLook::Plain);
  // a swing that begins right away does not hide the result; it spins once the result stood kRespinMs
  d.Swinging(up + 100, 7, 9, true);
  CHECK(d.phase == AttackDie::Result && d.armed == 7);
  d.Swinging(up + AttackDie::kRespinMs, 7, 9, false);
  CHECK(d.phase == AttackDie::Spin && d.armed == -1);
}

TEST_CASE("tbc attack die: a hit without a roll shows its text at once, the die lies still") {
  AttackDie d;
  d.Swinging(1000, 7, 9, true);
  d.Sure(1200, 7, 9, true);
  CHECK(d.Settled(1200) && d.sure && d.success && d.Look(1200) == DieLook::Plain && d.Alpha(1200) == 1.0);
  CHECK(std::string(SureReason(d.sure_helpless)) == "due to helplessness");
  CHECK(ad::PoseDistance(d.FrameAt(1200).pose, d.FrameAt(2900).pose) < 1e-9 && d.FrameAt(1200).front_face == -1);
  d.Swinging(1200 + AttackDie::kShowMs + AttackDie::kFadeMs, -1, -1, false);
  CHECK(!d.Visible());
  d.Sure(5000, 7, 9, true);
  d.Rolled(5100, 8, 9, 20, 22, 10, true, true, 0);  // the next one rolls again
  CHECK(!d.sure && d.Look(5100 + 400) == DieLook::CritHit);
  CHECK(HitChanceNatural(1) == 100);
}

TEST_CASE("tbc attack die: a roll with no swing seen settles at once; a lost swing fades; result fades") {
  AttackDie d;
  d.Rolled(5000, 3, 4, 20, 22, 12, true, true, 0);  // attack of opportunity: no spin seen
  CHECK(d.phase == AttackDie::Result && d.land_t == 5000 && d.Alpha(5100) == 1.0);  // settles from the moment it resolved
  CHECK(d.settle_ms <= kSettleMax && d.FrameAt(5100).front_face == -1);  // the last turn onto the face
  // while that quick spin runs (the landing still ahead) the die stays and a swing does not restart it
  d.Swinging(5100, -1, -1, false);
  CHECK(d.phase == AttackDie::Result);
  d.Swinging(5150, 3, 4, true);
  CHECK(d.phase == AttackDie::Result && d.land_t == 5000);
  const uint32_t up = d.land_t + static_cast<uint32_t>(d.settle_ms);
  CHECK(d.Look(up - 1) == DieLook::Plain && d.Look(up) == DieLook::CritHit);
  CHECK(ad::FrontFace(d.FrameAt(up + 300).pose) == ad::FaceOf(20));
  d.Swinging(up + AttackDie::kShowMs + AttackDie::kFadeMs - 1, -1, -1, false);
  CHECK(d.Visible());
  d.Swinging(up + AttackDie::kShowMs + AttackDie::kFadeMs, -1, -1, false);
  CHECK(!d.Visible());
  // a swing that went away without a roll fades out
  AttackDie e;
  e.Swinging(100, 1, 2, true);
  e.Swinging(100 + AttackDie::kGiveUpMs - 1, -1, -1, false);
  CHECK(e.phase == AttackDie::Spin && !e.fade_t);
  e.Swinging(100 + AttackDie::kGiveUpMs, -1, -1, false);
  CHECK(e.fade_t != 0 && e.Alpha(e.fade_t + AttackDie::kFadeMs / 2) > 0.49 && e.Alpha(e.fade_t + AttackDie::kFadeMs / 2) < 0.51);
  e.Swinging(e.fade_t + AttackDie::kFadeMs, -1, -1, false);
  CHECK(!e.Visible());
  // a swing that stays on but never rolls stops spinning after kMaxSpinMs
  AttackDie m;
  for (uint32_t t = 1000; t < 1000 + AttackDie::kMaxSpinMs; t += 25) m.Swinging(t, 5, 6, t == 1000);
  CHECK(m.phase == AttackDie::Spin && !m.fade_t);
  m.Swinging(1000 + AttackDie::kMaxSpinMs, 5, 6, false);
  CHECK(m.fade_t == 1000 + AttackDie::kMaxSpinMs && m.stalled == 5);
  // the stuck creature keeps its attack action: no new spin for it (it wiggles in place, log of attack_die.lua) ...
  for (uint32_t t = m.fade_t; t < m.fade_t + 3000; t += 25) m.Swinging(t, 5, 6, true);
  CHECK(!m.Visible());
  // ... until it rolls, or another creature swings
  m.Swinging(10000, 8, 6, true);
  CHECK(m.phase == AttackDie::Spin && m.actor == 8 && m.stalled == -1);
}

TEST_CASE("tbc attack die: an attack order alone never spins it, only the attack animation's start") {
  AttackDie d;
  for (uint32_t t = 0; t < 5000; t += 25) d.Swinging(t, 7, 9, false);  // walking / running up with an attack order
  CHECK(!d.Visible());
  d.Swinging(5000, 7, 9, true);  // the swing animation begins
  CHECK(d.phase == AttackDie::Spin && d.spin_t0 == 5000);
  // a beginning that ends before the die is free (animation over) is dropped
  AttackDie e;
  e.Rolled(0, 7, 9, 12, 15, 10, true, false, 0);
  e.Swinging(300, 7, 9, true);
  e.Swinging(325, -1, -1, false);
  e.Swinging(static_cast<uint32_t>(e.settle_ms) + AttackDie::kRespinMs + 10, 7, 9, false);
  CHECK(e.phase == AttackDie::Result);
}

TEST_CASE("tbc attack die: every natural settles on its own face from any spin pose") {
  for (int nat = 1; nat <= 20; ++nat)
    for (uint32_t t : {0u, 137u, 999u, 4321u}) {
      const ad::Throw th = ad::MakeThrow(nat * 7919u + t);
      const ad::M3 from = SpinPose(t, th);
      CHECK(ad::FrontFace(SettlePose(from, nat, 1.0)) == ad::FaceOf(nat));
      CHECK(ad::PoseDistance(SettlePose(from, nat, 0.0), from) < 1e-6);
      // half way it has turned about three quarters of the way (eased out: it leaves fast, stops gently)
      const double all = ad::PoseDistance(from, ad::RestPose(nat));
      if (all > 0.05) CHECK(std::fabs(ad::PoseDistance(from, SettlePose(from, nat, 0.5)) - 0.75 * all) < 1e-6);
    }
}

TEST_CASE("tbc attack die: colours, equation and verdict") {
  CHECK(AttackDieLook(1, false) == DieLook::CritMiss && AttackDieLook(1, true) == DieLook::CritMiss);
  CHECK(AttackDieLook(20, false) == DieLook::CritHit && AttackDieLook(17, true) == DieLook::CritHit);
  CHECK(AttackDieLook(14, false) == DieLook::Plain);
  CHECK(DieColorsOf(DieLook::Plain).base[0] == 112 && DieColorsOf(DieLook::CritHit).base[0] == 150 &&
        DieColorsOf(DieLook::CritMiss).base[0] == 120);
  CHECK(DieEquation(14, 17) == "+ 3 = 17" && DieEquation(14, 12) == "- 2 = 12" && DieEquation(9, 9) == "+ 0 = 9");
  CHECK(DieVerdict(14, true, false, 0, 15) == "Hit  (needs 15)" && DieVerdict(8, false, false, 0, 15) == "Miss  (needs 15)");
  CHECK(DieVerdict(20, true, true, 0, 15) == "Critical Hit!" && DieVerdict(1, false, false, 0, 3) == "Critical Miss!");
  CHECK(DieVerdict(16, true, false, 1, 15) == "Blocked!" && DieVerdict(16, true, false, 2, 15) == "Takedown");
}

TEST_CASE("tbc attack die panel: above the bar's left end, never over the BG3 portrait column") {
  const int icon = kStatusPortraitPx, per = kStatusIcons / 2;
  CHECK(PortraitColumnRight(icon, per) == 4 + 85 + 4 + 4 * 29 - 3);
  for (int sw : {1024, 1280, 1366, 1600, 1920, 2560})
    for (int sh : {720, 768, 900, 1080, 1440}) {
      const DieRect r = DiePanelRect(sw, sh, true, icon, per, sh - 85);
      CHECK(r.x >= PortraitColumnRight(icon, per) + 12);   // the portraits fill the column down to the bar
      CHECK(r.y + r.h == sh - 85 - 8 && r.y > 0);          // just above the bar
      CHECK(r.x >= std::max(0, (sw - 1024) / 2) + 8);      // at the bar's left end, not past it
      CHECK(r.x + r.w <= sw);
    }
  // inside: the die (with its landing pop) below the title and clear of the text; the equation row on its centre
  CHECK(kDieCy - kDieReach >= kDieTitleH && kDieCx - kDieReach >= 0 && kDieCy + kDieReach <= kDiePanelH);
  CHECK(kDieTextX > kDieCx + kDieReach && kDieTextX + 140 <= kDiePanelW);
  CHECK(kDieRadius == 43 && kDieReach == 50 && kDiePanelH == 128);
  // the classic layout has no portrait column: the bar's left end, above the hotbar rows
  const DieRect c = DiePanelRect(1920, 1080, false, icon, per, 900);
  CHECK(c.x == 448 + 8 && c.y == 900 - 8 - kDiePanelH);
}

TEST_CASE("tbc portraits: red share of lost HP") {
  CHECK(DamageShare(64, 64) == 0.0 && DamageShare(0, 64) == 1.0 && DamageShare(-3, 64) == 1.0);
  CHECK(DamageShare(48, 64) == 0.25 && DamageShare(5, 0) == 0.0);
}

TEST_CASE("tbc onsets: 5-second steps are damage over time, other short delays resolve now") {
  CHECK(!OnsetResolvesNow(75) && !OnsetResolvesNow(74) && !OnsetResolvesNow(150));  // Adder's Kiss hits
  CHECK(OnsetResolvesNow(100) && OnsetResolvesNow(99));  // Cone of Cold onset
  CHECK(OnsetResolvesNow(20) && OnsetResolvesNow(0));    // impact a moment later
  CHECK(OnsetResolvesNow(3) && OnsetKind(3, 374) == 1);  // Adder's Kiss casting feature, 3 ticks out
  CHECK(!OnsetResolvesNow(113) && !OnsetResolvesNow(500));  // a round and a half or more: clocked
}

TEST_CASE("tbc waits are ignored on AI turns: attack instead, or the turn is over") {
  CHECK(IsWaitAction(368) && IsWaitAction(63) && IsWaitAction(83) && IsWaitAction(85) && !IsWaitAction(3));
  Economy a(31, 51, false);
  auto st = a.Feed(1, 0, false, 368);  // first tick of its turn: WaitRandom from its script
  CHECK(st.nudge && !st.end_turn);     // no 1-second think: the attack order goes out now
  st = a.Feed(1, 0.5, true, 3);        // it walks up and attacks
  CHECK(!st.end_turn && !st.nudge);
  for (int i = 0; i < 51; ++i) st = a.Feed(1, 0, false, 3);
  CHECK(st.stop == Stop::RoundDone);
  st = a.Feed(1, 0, false, 368);       // script waits again: the turn ends at once
  CHECK(st.end_turn);
  Economy b(31, 51, false);
  b.Feed(1, 0, false, 368);            // nudged
  CHECK(b.Feed(1, 0, false, 63).end_turn);  // still only waiting after the order: turn over
  Economy c(31, 51, false);
  c.Feed(1, 0, false, 3);                   // attacking
  c.Feed(5, 0.4, true, 3);                  // walking up to the target
  CHECK(c.Feed(1, 0, false, 368).end_turn); // its script cuts in with WaitRandom: turn over at once
  Economy p(31, 51, true);
  CHECK(!p.Feed(1, 0, false, 368).nudge);   // party turns: the player decides
}

TEST_CASE("tbc waits: a creature that only fled or walked still picks an action") {
  CHECK(IsMoveAction(355) && IsMoveAction(449) && IsWaitAction(410) && !IsWaitAction(355));
  Economy f(31, 51, false);
  f.Feed(1, 0, false, 29);                  // RunAwayFrom (Curst Citizen, user log 14:32:45)
  f.Feed(10, 0.6, true, 355);               // RunAwayFromNoLeaveArea: walking, 6 ft
  auto st = f.Feed(1, 0, false, 368);       // then WaitRandom
  CHECK(st.nudge && !st.end_turn && !f.action_used);
  CHECK(f.Feed(1, 0, false, 368).end_turn); // still waiting after the order: done
}

TEST_CASE("tbc items: the item takes the action, its own follow-up cast is not stopped") {
  Economy d(31, 51, true);
  d.Feed(1, 0, false, 34);                 // UseItem Whispering Flask (SPICE)
  CHECK(d.action_used && d.acting);
  d.Feed(1, 0, false, 0);                  // item used
  auto st = d.Feed(1, 0, false, 113);      // its op146 makes him ForceSpell Aid (SPPR201)
  CHECK(st.stop == Stop::None && d.acting);
  for (int i = 0; i < 20; ++i) d.Feed(1, 0, false, 0);
  for (int i = 0; i < 20; ++i) d.Feed(1, 0, false, 0);
  CHECK(d.Feed(1, 0, false, 113).stop == Stop::NoAction);  // a cast long after: a second action
  Economy e(31, 51, true);
  e.Feed(1, 0, false, 3);
  CHECK(e.Feed(1, 0, false, 31).stop == Stop::NoAction || e.acting);  // Spell is no follow-up
}

TEST_CASE("tbc ai: a script's cast after its attack is a second action") {
  for (const int gap : {0, 1, 3}) {  // the cast replaces the attack at once, or a few ticks after it ended
    for (const uint16_t cast : {113, 181, 31}) {
      Economy e(31, 51, false);
      e.want_swings = 1;
      for (int i = 0; i < 30; ++i) {
        e.Feed(1, 0, false, 134);  // AttackReevaluate(target, 30)
        if (i == 15) e.Swing();
      }
      for (int i = 0; i < gap; ++i) e.Feed(1, 0, false, 0);
      CHECK(e.Feed(1, 0, false, cast).stop == Stop::NoAction);
      CHECK(!e.acting);
    }
    // it never swung: the cast is the turn's action, and the only one
    Economy f(31, 51, false);
    f.want_swings = 1;
    for (int i = 0; i < 30; ++i) f.Feed(1, 0, false, 134);
    for (int i = 0; i < gap; ++i) f.Feed(1, 0, false, 0);
    CHECK(f.Feed(1, 0, false, 113).stop == Stop::None);
    CHECK(f.acting && f.action_used && f.act_action == 113);
  }
  // an AI's item still casts its own spell
  Economy d(31, 51, false);
  d.Feed(1, 0, false, 34);
  d.Feed(1, 0, false, 0);
  CHECK(d.Feed(1, 0, false, 113).stop == Stop::None);
  CHECK(d.acting);
}

TEST_CASE("tbc onsets: presentation plays now, spells resolve, damage over time is clocked") {
  CHECK(OnsetKind(75, 369) == 2);  // Aid's sparkle (SPPR201 op369, 5 s delay) from the Whispering Flask
  CHECK(OnsetKind(225, 174) == 2); // its sound 15 s later
  CHECK(OnsetKind(45, 374) == 1);  // Adder's Kiss spell hit (op374, 3 s delay): the spell resolving
  CHECK(OnsetKind(75, 12) == 0);   // a damage hit one round on: clocked
}

TEST_CASE("tbc lingering spells: one round of pulse ticks per caster round") {
  PulseBudget b;
  int ran = 0;
  for (int i = 0; i < 200; ++i) ran += b.Run(7) ? 1 : 0;  // the cast round, from landing
  CHECK(ran == PulseBudget::kFirst && b.Spent(7));
  b.NewRound(7);  // caster's next turn
  ran = 0;
  for (int i = 0; i < 200; ++i) ran += b.Run(7) ? 1 : 0;
  CHECK(ran == 75 && b.Spent(7) && !b.Spent(8));
  // Swarm Curse pulses every 75 ticks of its counter: one pulse per round after the first.
  b.Clear();
  int counter = 300, pulses = 0;  // ticks of duration left
  auto tick = [&] { if (b.Run(9)) { --counter; if (counter % 75 == 0) ++pulses; } };
  for (int i = 0; i < 500; ++i) tick();
  CHECK(pulses == 1);             // 300 -> 225 in the cast round: the pulse at 225
  b.NewRound(9);
  for (int i = 0; i < 500; ++i) tick();
  CHECK(pulses == 2);             // 225 -> 150: the pulse at 150
}

TEST_CASE("tbc combat log: line format and action names") {
  CHECK(CombatLogLine(12, 5, 3, 7, 808714, 2, 12, "TURN", "Dak'kon (880088) hp 35/42") ==
        "12:05:03.007 w808714 R2 +0012 | TURN   Dak'kon (880088) hp 35/42");
  CHECK(ActionName(368) == "WaitRandom" && ActionName(3) == "Attack" && ActionName(999) == "action 999");
  // 0403MAGE's step: Spell; Wait(1); IncrementGlobal -> the turn ends at the Wait and the step counter is lost
  const uint16_t q[] = {63, 109};
  int lost = -1;
  CHECK(QueueText(q, 2, &lost) == "Wait, IncrementGlobal" && lost == 1);
  const uint16_t q2[] = {3, 63, 368};
  CHECK(QueueText(q2, 3, &lost) == "Attack, Wait, WaitRandom" && lost == 0);
  CHECK(IsStateAction(111) && IsStateAction(10) && !IsStateAction(425));
}

TEST_CASE("tbc script queue: an AI keeps its sequence across turns, a lead Wait is skipped") {
  // 0403MAGE at its turn end: [Wait, IncrementGlobal] -> kept for its next turn (the step counter climbs)
  const uint16_t mage[] = {63, 109};
  CHECK(KeepQueueAtTurnEnd(false, false, mage, 2));
  CHECK(!KeepQueueAtTurnEnd(true, false, mage, 2));   // party: cleared as before
  CHECK(!KeepQueueAtTurnEnd(false, true, mage, 2));   // our nudge order: cleared
  const uint16_t alone[] = {3};
  CHECK(!KeepQueueAtTurnEnd(false, false, alone, 1));  // nothing queued
  // 0601JUMB step 2: Wait(1); Spell -> the Wait is skipped; Wait; WaitRandom alone -> nudged as before
  const uint16_t lead[] = {63, 31};
  CHECK(SkipLeadWait(lead, 2));
  const uint16_t waits[] = {63, 368};
  CHECK(!SkipLeadWait(waits, 2));
  const uint16_t patrol[] = {63, 23, 143, 63, 23};  // Jumble's pre-fight route: not his fight script
  CHECK(!SkipLeadWait(patrol, 5));
  const uint16_t chatter[] = {368, 425, 454, 36};  // Giltspur's WaitRandom; FloatMessage; PlaySequence; Continue
  CHECK(!SkipLeadWait(chatter, 4));
  const uint16_t act[] = {31, 63};
  CHECK(!SkipLeadWait(act, 2));
  // the step counter after its spell is bookkeeping, not a second action (no "No action left" stop)
  Economy e(31.0, 51, false);
  for (int i = 0; i < 10; ++i) e.Feed(1, 0, false, 31);
  e.Feed(1, 0, false, 0);
  CHECK(e.action_used);
  CHECK(e.Feed(1, 0, false, 109).stop == Stop::None);
  CHECK(IsIdleAction(109) && IsIdleAction(10) && !IsIdleAction(31));
  CHECK(KeepCurrentAtTurnEnd(109) && !KeepCurrentAtTurnEnd(63) && !KeepCurrentAtTurnEnd(3));
  // Soego (1500SOEG) on AttackedBy: poof, recolour x8, polymorph are no action; his Attack is
  CHECK(IsIdleAction(418) && IsIdleAction(440) && IsIdleAction(146) && IsIdleAction(229) && !IsIdleAction(3));
}

TEST_CASE("tbc APR: 1.5 attacks = 2 swings, then 1, the attack ends after its swings") {
  CHECK(AprHalvesFromStat(7) == 3);  // TNO in the Hive save: 1 1/2
  CHECK(AttacksThisRound(3, 0) == 2 && AttacksThisRound(3, 1) == 1 && AttacksThisRound(3, 2) == 2);
  Economy e(31, 51, true);
  e.want_swings = 2;
  e.Feed(1, 0, false, 3);  // Attack, in reach
  for (int i = 0; i < 10; ++i) e.Feed(1, 0, false, 3);
  e.Swing();
  auto st = e.Feed(20, 0, false, 3);
  CHECK(st.stop == Stop::None && e.acting && e.SwingsLeft() == 1);  // one more to come
  e.Swing();
  st = e.Feed(1, 0, false, 3);
  CHECK(st.stop == Stop::None && e.SwingsLeft() == 0);  // its animation finishes first
  for (int i = 0; i < 7 && st.stop == Stop::None; ++i) st = e.Feed(1, 0, false, 3);
  CHECK(st.stop == Stop::RoundDone && !e.acting);
  // The engine's round ended with a swing missing: up to a second round for it.
  Economy l(31, 51, true);
  l.want_swings = 2;
  l.Feed(1, 0, false, 3);
  l.Swing();
  st = l.Feed(55, 0, false, 3);
  CHECK(st.stop == Stop::None && l.acting);
  st = l.Feed(50, 0, false, 3);
  CHECK(st.stop == Stop::RoundDone);
  // One swing wanted, got: done after the tail, well before the 51-tick round.
  Economy o(31, 51, false);
  o.want_swings = 1;
  o.Feed(1, 0, false, 3);
  o.Swing();
  st = o.Feed(8, 0, false, 3);
  CHECK(st.stop == Stop::RoundDone);
}

TEST_CASE("tbc AI: after its action the turn is over, no wandering off") {
  Economy a(31, 51, false);
  a.want_swings = 1;
  a.Feed(1, 0, false, 3);
  a.Swing();
  auto st = a.Feed(8, 0, false, 3);
  CHECK(st.stop == Stop::RoundDone && st.hold_walk);
  st = a.Feed(1, 0, true, 355);  // its script runs away right after: held, not walked
  CHECK(st.hold_walk);
  st = a.Feed(3, 0, true, 355);
  CHECK(st.end_turn);
}

#include "modules/tbc/ui_layout.h"

TEST_CASE("tbc BG3 layout: portraits move to their own menu, select buttons go, the rest stays") {
  std::string bar =
      "menu\n{\n\tname \"WORLD_ACTIONBAR\"\n\tonClose\n\t\"\n\t\tInfinity_PopMenu('WORLD_ACTIONBAR_LEFT')\n\t\"\n}\n"
      "menu\n{\n\tname \"WORLD_ACTIONBAR_LEFT\"\n\tonOpen \"horribleTimeFrameOffset = 0\"\n"
      "\tbutton\n\t{\n\t\tarea 84 57 25 24\n\t\tbam \"CIRCBUTT\"\n\t\taction\n\t\t\"\n\t\t\tgame:SelectAll()\n\t\t\"\n\t}\n";
  for (int q = 0; q < 5; ++q)
    bar += "\tbutton\n\t{\n\t\tarea 110 0 45 85\n\t\tbam \"TACTBUTT\"\n\t\tsequence " + std::to_string(q) + "\n\t}\n";
  for (int n = 5; n >= 0; --n) {
    const std::string k = std::to_string(n);
    bar += "\ttext\n\t{\n\t\tarea 763 0 85 85\n\t\tmosaic lua \"getPortraitBg(" + k + ")\"\n\t}\n";
    bar += "\tbutton\n\t{\n\t\tarea 769 4 74 58\n\t\tportrait " + k + "\n\t\taction \"Infinity_OnPortraitLClick(" + k + ")\"\n\t}\n";
    bar += "\tbutton\n\t{\n\t\tarea 767 64 78 16\n\t\thealthbar " + k + "\n\t}\n";
    bar += "\tbutton \n\t{\n\t\tarea 832 67 10 10\n\t\tenabled \"Infinity_CanLevelUp(" + k + ")\"\n\t\tbam \"LVLBUTT\"\n\t}\n";
  }
  bar += "}\nmenu\n{\n\tname \"WORLD_ACTIONBAR_LEFT_TABLET\"\n\tbutton\n\t{\n\t\tportrait 0\n\t}\n}\n";
  CHECK(MenuItems(bar, "WORLD_ACTIONBAR_LEFT").size() == 30);
  std::string why;
  const std::string out = Bg3Layout(bar, &why);
  CHECK(why.empty());
  const auto left = MenuItems(out, "WORLD_ACTIONBAR_LEFT");
  CHECK(left.size() == 2);  // select-all and Talk (TACTBUTT 4) stay
  CHECK(out.find("sequence 4") != std::string::npos && out.find("sequence 3") == std::string::npos);
  // Talk hides on a non-party turn: its own `enabled`, once, inside its item
  {
    const size_t en = out.find("enabled \"pstfTalkShown == nil or pstfTalkShown()\"");
    CHECK(en != std::string::npos && out.find("pstfTalkShown()", en + 60) == std::string::npos);
    const auto talk = left[1];
    CHECK(en > talk.begin && en < talk.end && out.find("sequence 4", talk.begin) < talk.end);
  }
  const auto port = MenuItems(out, "PSTF_PORTRAITS");
  CHECK(port.size() == 25);  // 24 moved + the layout ticker
  CHECK(out.find("name \"pstfPortPic5\"") != std::string::npos && out.find("name \"pstfPortLvl0\"") != std::string::npos);
  CHECK(MenuItems(out, "WORLD_ACTIONBAR_LEFT_TABLET").size() == 1);  // the tablet bar is untouched
  // Blizzard in Baator's bar: the abilities button in two halves with its own art, the second opens a list of its own
  {
    std::string mod = bar;
    const std::string old = "\t\tbam \"TACTBUTT\"\n\t\tsequence 3\n\t}\n";
    mod.replace(mod.find(old), old.size(),
                "\t\tbam \"g-bbsab\"\n\t\tsequence 1\n\t\taction\n\t\t\"\n\t\t\tshowContextMenu(const.ACTIONBAR_STATE_SPECIAL_ABILITES)\n\t\t\"\n\t}\n"
                "\tbutton\n\t{\n\t\tarea 248 0 45 85\n\t\tbam \"g-bbsab\"\n\t\tsequence 0\n\t\taction\n\t\t\"\n\t\t\tshowContextMenu(106)\n\t\t\"\n\t}\n");
    const std::string modded = Bg3Layout(mod, &why);
    CHECK(why.empty());
    CHECK(MenuItems(modded, "WORLD_ACTIONBAR_LEFT").size() == 2);  // both halves gone, select-all and Talk stay
    CHECK(MenuItems(modded, "PSTF_PORTRAITS").size() == 25);
    CHECK(ExtraBarLists(mod) == "\n`\npstfBarExtra = {106,}\n`\n");
    CHECK(ExtraBarLists(bar).empty());
    std::string three = bar;  // a button is missing: not a bar we know
    three.replace(three.find(old), old.size(), "\t\tbam \"other\"\n\t}\n");
    CHECK(Bg3Layout(three, &why) == three && !why.empty());
  }
  // Not the bar we know: nothing changes.
  const std::string odd = "menu\n{\n\tname \"WORLD_ACTIONBAR_LEFT\"\n\tbutton\n\t{\n\t\tportrait 0\n\t}\n}\n";
  CHECK(Bg3Layout(odd, &why) == odd && !why.empty());
  // the open hook raises our menus over the bar again (no close hook any more: pstfHudGuard)
  CHECK(out.find("pstfHudRaise()") != std::string::npos);
  // 8-member party: slots 6 and 7 are slot 5's group renumbered
  const std::string out8 = Bg3Layout(bar, &why, 8);
  CHECK(why.empty());
  CHECK(MenuItems(out8, "PSTF_PORTRAITS").size() == 33);
  CHECK(out8.find("name \"pstfPortPic7\"") != std::string::npos);
  CHECK(out8.find("\tportrait 7\n") != std::string::npos && out8.find("\thealthbar 6\n") != std::string::npos);
  CHECK(out8.find("getPortraitBg(7)") != std::string::npos && out8.find("Infinity_OnPortraitLClick(6)") != std::string::npos);
  CHECK(out8.find("Infinity_CanLevelUp(7)") != std::string::npos);
  CHECK(out8.find("enabled \"Infinity_GetNumCharacters() > 7\"") != std::string::npos);  // empty slot: no ornament

  // the classic bar with the big party: same menu, same buttons, slots 6 to 8 added, the engine's own areas kept for up to six
  const std::string c8 = ClassicBarBig(bar, &why);
  CHECK(why.empty());
  const auto cl = MenuItems(c8, "WORLD_ACTIONBAR_LEFT");
  CHECK(cl.size() == 30 + 4 + 12);  // all of the bar, the layout ticker and the background pieces, three groups
  CHECK(c8.find("sequence 3") != std::string::npos && c8.find("PSTF_PORTRAITS") == std::string::npos);
  CHECK(c8.find("name \"pstfClassicPic8\"") != std::string::npos && c8.find("\tportrait 8\n") != std::string::npos);
  CHECK(c8.find("\thealthbar 6\n") != std::string::npos && c8.find("Infinity_CanLevelUp(7)") != std::string::npos);
  CHECK(c8.find("Pic5 = {769, 4, 74, 58}") != std::string::npos && c8.find("Hp0 = {767, 64, 78, 16}") != std::string::npos);
  CHECK(c8.find("name \"pstfClassicBtn5\"") != std::string::npos && c8.find("Btn0 = {84, 57, 25, 24}") != std::string::npos);
  CHECK(c8.find("mosaic \"PFBARM\"") < c8.find("mosaic \"PFBARL\"") && c8.find("mosaic \"PFBARR\"") < c8.find("pstfClassicBtn0"));  // under the buttons
  // empty places show the empty socket (all nine, also 6 to 8), a member's place none
  CHECK(c8.find("mosaic lua \"pstfBarSocket(0)\"") != std::string::npos && c8.find("mosaic lua \"pstfBarSocket(8)\"") != std::string::npos);
  CHECK(c8.find("enabled \"pstfBarEmpty(6)\"") != std::string::npos && c8.find("getPortraitBg(") == std::string::npos);
  CHECK(MenuItems(c8, "WORLD_ACTIONBAR_LEFT_TABLET").size() == 1);
  CHECK(ClassicBarBig(out8, &why) == out8 && !why.empty());  // the BG3 layout has been there
  CHECK(ClassicBarBig(c8, &why) == c8 && !why.empty());      // never twice
  CHECK(ClassicBarBig(odd, &why) == odd && !why.empty());
}

TEST_CASE("tbc: selection after a fight") {
  const std::vector<int32_t> party = {10, 11, 12, 13};
  const std::vector<bool> alive = {true, true, false, true};
  CHECK(SelectionAfterFight(party, alive, {11, 12}, true).empty());                        // someone is selected: kept
  CHECK((SelectionAfterFight(party, alive, {11, 12}, false) == std::vector<int32_t>{11}));  // before, alive only
  CHECK((SelectionAfterFight(party, alive, {12}, false) == std::vector<int32_t>{10, 11, 13}));  // all dead: every living one
  CHECK((SelectionAfterFight(party, alive, {}, false) == std::vector<int32_t>{10, 11, 13}));
  CHECK((SelectionAfterFight(party, alive, {99, 13}, false) == std::vector<int32_t>{13}));  // left the party: dropped
}

TEST_CASE("tbc hud: combat mode button and key names") {
  const std::string m = BuildHudMenu(true, 6, KeyName(0x24));
  CHECK(m.find("PSTF_MODE_KEY = 'Home'") != std::string::npos);
  CHECK(m.find("name \"pstfMode\"") != std::string::npos && m.find("bam \"PFMODE\"") != std::string::npos);
  CHECK(m.find("action \"pstfModeClick()\"") != std::string::npos);
  CHECK(m.find("PSTF_CombatMode(-1, 'the HUD button')") != std::string::npos);
  // laid out in both layouts, and the classic layout keeps PSTF_BAR up out of fights for it
  size_t n = 0;
  for (size_t at = m.find("area('pstfMode'"); at != std::string::npos; at = m.find("area('pstfMode'", at + 1)) ++n;
  CHECK(n == 2);
  CHECK(m.find("pstfMenuSync('PSTF_BAR', bar and (pstfBg3 or world))") != std::string::npos);
  CHECK(BuildHudMenu(false, 6, "").find("PSTF_MODE_KEY = ''") != std::string::npos);
  // the formations bar (752 px, centred) and the narrower Quickloot bar (690 px) never cover either mode plaque and the
  // plaque never moves while they open and close: BG3's sits at the bar's left corner (2 + 128 + 6 = (1024 - 752) / 2),
  // classic's right of the formations bar's right edge, 6 px clear, narrower where the screen ends first.
  // The classic group (hotbar, strip, End Turn) lifts above an open bar so none of it is obscured
  CHECK(m.find("Infinity_IsMenuOnStack('WORLD_QUICKLOOT')") != std::string::npos);
  CHECK(m.find("area('pstfMode', x0 + 2, sy - 24, 128, 22)") != std::string::npos);
  CHECK(m.find("my = ql[2] - 24") == std::string::npos);   // no vertical dodge: the plaque stays put
  CHECK(m.find("local lift = top < sh - 85 and math.max(0, sh - 128 + 42 - top + 4) or 0") != std::string::npos);
  CHECK(m.find("local py = sh - 128 - lift") != std::string::npos);   // the group lifts above an open bar
  CHECK(m.find("area('pstfMode', mx, sh - 126, mw, 22)") != std::string::npos);  // the plaque never lifts
  CHECK(m.find("math.floor((sw + 752) / 2) + 6") != std::string::npos);  // classic: 6 px right of the bar
  CHECK(m.find("math.min(150, sw - 2 - mx)") != std::string::npos);
  // the journal and bestiary popups step out of a turn-based fight ([tbc] hide_journal): pstfHudGuard watches
  // every frame, the ones open at the fight's start are remembered and pushed back after it (bottom first)
  CHECK(m.find("PSTF_JOURNAL_MENUS = {'JOURNAL_NEW_BESTIARY', 'JOURNAL_NEW_MODE', 'JOURNAL_NEW_ORIGINAL', 'JOURNAL_ORIGINAL', 'JOURNAL_NEW', 'JOURNAL'}") != std::string::npos);
  CHECK(m.find("function pstfHudGuard()\n\tpstfJournalWatch()") != std::string::npos);
  CHECK(m.find("for k = #pstfJournalHidden, 1, -1 do Infinity_PushMenu(pstfJournalHidden[k]) end") != std::string::npos);
  HudView hv;
  hv.on = true;
  CHECK(BuildHudLua(hv).find("hideJournal=true") != std::string::npos);
  hv.hide_journal = false;
  CHECK(BuildHudLua(hv).find("hideJournal=false") != std::string::npos);
  // [tbc] bar_moves_only: with the classic bottom bar the hotbar reads none of the engine's rows (weapons, spells,
  // items, abilities), only the maneuvers; the BG3 layout ignores it (its hotbar is the only weapon/spell picker)
  CHECK(BuildHudLua(hv).find("movesOnly=false") != std::string::npos);
  hv.moves_only = true;
  CHECK(BuildHudLua(hv).find("movesOnly=true") != std::string::npos);
  CHECK(m.find("local engineRows = not (pstfTbc.movesOnly and not pstfBg3)") != std::string::npos);
  CHECK(m.find("local r, st = row[1], engineRows and row[2]") != std::string::npos);
  CHECK(KeyName(0) == "");
  CHECK(KeyName(0x23) == "End");
  CHECK(KeyName(0x70) == "F1" && KeyName(0x7B) == "F12");
  CHECK(KeyName('T') == "T" && KeyName('7') == "7");
  CHECK(KeyName(0x63) == "Num 3");
  CHECK(KeyName(0xDE) == "key 0xDE");
  for (int vk = 1; vk < 256; ++vk) CHECK(KeyName(vk).find_first_of("`'\"\\") == std::string::npos);  // safe in the menu text
}

TEST_CASE("tbc hud: hotbar menu, End Turn bam, floats and attacks in the Lua data") {
  const std::string m = BuildHudMenu(true);
  CHECK(m.find("name 'PSTF_BAR'") != std::string::npos);
  CHECK(m.find("bam \"PFENDTRN\"") != std::string::npos);
  CHECK(m.find("pstfBg3 = pstfBg3Ok == true") != std::string::npos);
  CHECK(m.find("icon = 'PFBLOCK'") != std::string::npos);
  CHECK(m.find("'PFTRIP'") != std::string::npos && m.find("'AMGUARD'") == std::string::npos);  // no Block/Guard
  CHECK(m.find("bam \"PFPAGEUP\"") != std::string::npos && m.find("action \"pstfBarNext()\"") != std::string::npos);
  CHECK(m.find("PSTF_BAR_COLS = 10") != std::string::npos && m.find("PSTF_BAR_ROWS = 2") != std::string::npos);
  CHECK(m.find("text color lua \"0xFFFFFF\"") != std::string::npos);  // white "Initiative: N", "23 / 31 ft"
  CHECK(m.find("name \"pstfSt5_8R5\"") != std::string::npos && m.find("name \"pstfSt6_1O\"") == std::string::npos);
  CHECK(BuildHudMenu(true, 8).find("name \"pstfSt7_8G1\"") != std::string::npos);
  CHECK(m.find("name \"pstfStH_8I\"") != std::string::npos);
  CHECK(m.find("name \"pstfCardBtn1\"") != std::string::npos && m.find("name \"pstfFloat16\"") != std::string::npos);
  CHECK(std::count(m.begin(), m.end(), '{') == std::count(m.begin(), m.end(), '}'));
  CHECK(BuildHudMenu(false).find("pstfBg3 = false") != std::string::npos);
  HudView v;
  v.on = true;
  v.attacks_left = 1;
  v.attacks_round = 2;
  v.floats.push_back({100, 50, "Initiative: 7"});
  const std::string lua = BuildHudLua(v);
  CHECK(lua.find(",atk=1,atkRound=2,locked=false,busy=false,canEnd=true,ini=false,hideJournal=true,movesOnly=false,sw={},floats={{x=100,y=50,t=\"Initiative: 7\"},}") != std::string::npos);
  // the journal watch hides an engine-screen journal with the engine's own toggle click, not a bare PopMenu
  CHECK(m.find("e:GetActiveEngine():OnLeftPanelButtonClick(2)") != std::string::npos);
  CHECK(m.find("pstfJournalScreen = e:GetActiveEngine() ~= e:GetEngineWorld()") != std::string::npos);
  // the toggle click only while the journal screen is up (a click on the world screen would open it), and
  // nothing comes back until the world screen is (the fight can end under the inventory, a load, death)
  const size_t watch = m.find("function pstfJournalWatch()");
  CHECK(watch != std::string::npos);
  CHECK(m.find("if e:GetActiveEngine() ~= e:GetEngineWorld() then\n\t\t\t\te:GetActiveEngine():OnLeftPanelButtonClick(2)", watch) !=
        std::string::npos);
  CHECK(m.find("if e:GetActiveEngine() ~= e:GetEngineWorld() then return end", watch) != std::string::npos);
  CHECK(m.find("for k = #pstfJournalHidden, 1, -1 do  -- then the tabs over it, bottom first", watch) != std::string::npos);
}

#include "modules/tbc/status.h"

TEST_CASE("tbc status: one icon per spell/item, debuffs first, rounds left and the drained share") {
  StatusSpans spans;
  std::vector<StatusEffect> fx = {
      {1, "SPWI101", 0, 450, true},     // 4.5 rounds of a buff (two effects of it)
      {1, "SPWI101", 0, 300, true},
      {1, "SPPR101", 0x400, 120, true}, // a hostile spell: debuff, 2 rounds
      {1, "SPFLASH", 0, 20, true},      // a flash, not a status
      {2, "POTN08", 0, 900, true},      // a potion
      {1, "SPEQUIP", 0, 0, false},      // not timed
  };
  auto icons = CollectStatus(7, fx, 1000, 100, &spans, 8);
  CHECK(icons.size() == 3);
  CHECK(icons[0].parent == "SPPR101" && icons[0].debuff && icons[0].rounds == 2);
  CHECK(icons[1].parent == "SPWI101" && !icons[1].debuff && icons[1].rounds == 5);
  CHECK(icons[2].parent == "POTN08" && icons[2].parent_type == 2 && icons[2].rounds == 9);
  CHECK(icons[1].share == 1.0);
  // 150 ticks later: 300 of 450 left
  fx = {{1, "SPWI101", 0, 300, true}};
  icons = CollectStatus(7, fx, 1150, 100, &spans, 8);
  CHECK(icons.size() == 1 && std::abs(icons[0].share - 300.0 / 450.0) < 1e-9);
  // recast: a later end restarts the span
  fx = {{1, "SPWI101", 0, 600, true}};
  icons = CollectStatus(7, fx, 1200, 100, &spans, 8);
  CHECK(icons[0].share == 1.0 && icons[0].rounds == 6);
  CHECK(CollectStatus(7, fx, 1200, 100, nullptr, 0).empty());
  // Globe of Invulnerability: its sphere re-applies 3 s (45 tick) protections: a status (a quarter round is 25)
  fx = {{1, "SPWI602", 0, 45, true}, {1, "SPFLASH", 0, 24, true}};
  icons = CollectStatus(8, fx, 1200, 100, &spans, 8);
  CHECK(icons.size() == 1 && icons[0].parent == "SPWI602" && icons[0].rounds == 1);
}

TEST_CASE("tbc status: Guardian Mantle's attached object gets the spell seen on its way") {
  OrphanMap m;
  // the spell's delayed effects arrive (parent SPWI704), then the attached object (no parent, timed)
  std::vector<StatusEffect> fx = {{1, "SPWI704", 0, 30, true, true, 11}};
  AttributeOrphans(5, &fx, 1000, &m);
  fx = {{0, "", 0, 1200, true, false, 0xABC0}};
  AttributeOrphans(5, &fx, 1040, &m);
  CHECK(fx[0].parent == "SPWI704" && fx[0].parent_type == 1);
  const auto icons = CollectStatus(5, fx, 1040, 100, nullptr, 8);
  CHECK(icons.size() == 1 && icons[0].parent == "SPWI704" && icons[0].rounds == 12);
}

TEST_CASE("tbc status: the drained frame and fitted icons") {
  // full: the whole outline of a 22 px box, 2 px thick, in five pieces from the top centre
  auto f = DrainFrame(0, 0, 22, 2, 1.0);
  CHECK(f.size() == 5);
  CHECK(f[0].x == 1 && f[0].y == 0 && f[0].w == 10 && f[0].h == 2);   // top, centre to the left corner
  CHECK(f[1].x == 0 && f[1].y == 0 && f[1].w == 2 && f[1].h == 22);   // left side
  CHECK(f[2].x == 0 && f[2].y == 20 && f[2].w == 22 && f[2].h == 2);  // bottom
  CHECK(f[3].x == 20 && f[3].y == 0 && f[3].w == 2 && f[3].h == 22);  // right side
  CHECK(f[4].x == 10 && f[4].y == 0 && f[4].w == 12 && f[4].h == 2);  // top, right corner to the centre
  // a quarter: half the top-left leg's way... the top-left leg (10) and 10 of the left side
  f = DrainFrame(0, 0, 22, 2, 0.25);
  CHECK(f.size() == 2 && f[0].w == 10 && f[1].h == 12);
  CHECK(DrainFrame(0, 0, 22, 2, 0.0).empty());
  // item icons keep their aspect: Bandages (30 x 23) in a 38 px square
  const Rect r = FitIcon(30, 23, 38);
  CHECK(r.w == 38 && r.h == 29 && r.x == 0 && r.y == 4);
  const Rect q = FitIcon(32, 32, 38);
  CHECK(q.w == 38 && q.h == 38);
  const StatusIconView v = MakeIconView({"SPWI101", 1, 3, 0.5, false}, "SPWI101C", 274, 32, 32, 22);
  CHECK(v.fit.x == 3 && v.fit.w == 16 && v.frame.size() == 3);
  CHECK(MakeIconView({"X", 1, 1, 1.0, true}, "B", -1, 256, 256, kStatusPortraitPx).fit.w == kStatusPortraitPx - 6);
  HoverView h;
  h.on = true;
  h.name_ref = 5;
  h.icons.push_back(v);
  const std::string lua = BuildStatusLua({{}, {v}}, h);
  CHECK(lua.find("pstfStat = {[0]={},[1]={{b=\"SPWI101C\",n=274,r=3,d=false,fit={3,3,16,16},f={") != std::string::npos);
  CHECK(lua.find("pstfHov = {on=true,card=true,fight=false,name=5,") != std::string::npos);
  CHECK(lua.find("aim=false,cx=-1,cy=-1,") != std::string::npos);
  // the hit chance goes next to the cursor (BG3), not on the card
  h.foe = true, h.fight = true, h.chance = 80, h.aim = true, h.cur_x = 400, h.cur_y = 300, h.px_w = 2560;
  CHECK(BuildStatusLua({}, h).find("chance=80,ac=0,needs=0,lv=0,aim=true,cx=400,cy=300,pw=2560,") != std::string::npos);
}

TEST_CASE("tbc preview: a creature is dear ground, the path goes round it and stays round") {
  // open ground 5, a creature footprint (cost 55) in a 3x3 block in the middle of a straight line
  auto cost = [](int x, int y) { return (x >= 4 && x <= 6 && y >= 3 && y <= 5) ? 55 : 5; };
  const auto p = FindCellPath({0, 4}, {10, 4}, cost, 10000, 12, 12, 5);
  CHECK(p.size() >= 3);  // not a straight cut through it
  for (size_t i = 1; i < p.size(); ++i) CHECK(LineWalkable(p[i - 1], p[i], cost, 5));
}

TEST_CASE("tbc status: parentless spell effects take the spell seen on its way (Submerge the Will, Power of One)") {
  using namespace pstf::tbc;
  OrphanMap m;
  // Submerge the Will as the probe saw it: delayed op375 (parent SPWI119) first, then op0/op33..37 with no parent.
  std::vector<StatusEffect> fx{{1, "SPWI119", 0, 25, false, true, 0x10}};
  AttributeOrphans(0x870087, &fx, 1000, &m);
  std::vector<StatusEffect> later{{0, "", 0, 1680, true, false, 0x20}, {0, "", 0, 1680, true, false, 0x28}};
  AttributeOrphans(0x870087, &later, 1030, &m);
  CHECK(later[0].parent == "SPWI119" && later[0].parent_type == 1);
  CHECK(later[1].parent == "SPWI119");
  // They keep it long after the window, and the icon shows: one source, 1600 ticks left = 16 rounds of 100.
  std::vector<StatusEffect> much_later{{0, "", 0, 1600, true, false, 0x20}};
  AttributeOrphans(0x870087, &much_later, 5000, &m);
  CHECK(much_later[0].parent == "SPWI119");
  const auto icons = CollectStatus(0x870087, much_later, 5000, 100, nullptr, 8);
  CHECK(icons.size() == 1 && icons[0].parent == "SPWI119" && icons[0].rounds == 16);
  // A new orphan long after the window is not guessed; another creature's spell is not borrowed.
  std::vector<StatusEffect> stray{{0, "", 0, 900, true, false, 0x30}};
  AttributeOrphans(0x870087, &stray, 5000, &m);
  CHECK(stray[0].parent.empty());
  std::vector<StatusEffect> other{{0, "", 0, 900, true, false, 0x40}};
  AttributeOrphans(0x880088, &other, 1030, &m);
  CHECK(other[0].parent.empty());
  // Effects that went away forget their parent (a reused key gets a fresh look).
  std::vector<StatusEffect> none;
  AttributeOrphans(0x870087, &none, 6000, &m);
  std::vector<StatusEffect> reused{{0, "", 0, 900, true, false, 0x20}};
  AttributeOrphans(0x870087, &reused, 6000, &m);
  CHECK(reused[0].parent.empty());
}

TEST_CASE("tbc round clock: the casting aura clears between a caster's turns, as DoAction clears it after a round") {
  // Values from the all-spells suite (tbc_spells_all.lua -Trace): after a cast the counter sat at 25..33 at the
  // next turn (the caster's AI ran only during its own turn) and SpellPST refused every spell (no cast feedback).
  CHECK(StepCastAura(-1, 75, 51, false) == -1);  // clean stays clean
  CHECK(StepCastAura(31, 75, 51, false) == -1);  // 31 + one round (75) >= ROUND_LENGTH 51: may cast again
  CHECK(StepCastAura(0, 51, 51, false) == -1);   // exactly a round
  CHECK(StepCastAura(0, 50, 51, false) == 50);   // a tick short
  CHECK(StepCastAura(31, 75, 51, true) == 106);  // a cast still running keeps it (DoAction checks +0x46B0)
  CHECK(StepCastAura(0x7FF0, 75, 51, true) == 0x7FFF);  // no wrap
}

TEST_CASE("tbc economy: a long cast is not cut by the attack-round limit") {
  // All-spells suite: Rune of Torment (SPWI914, casting speed 9) was stopped "Attack round done" at 51 ticks with
  // its casting glow on, so it never went off. A cast runs until the engine ends it; an attack still stops.
  Economy e(31, 51, true);
  EconomyStep st;
  for (int i = 0; i < 80; ++i) st = e.Feed(1, 0, false, 191);  // SpellNoDec, still casting after 80 ticks
  CHECK(st.stop == Stop::None && e.acting && e.action_used);
  st = e.Feed(1, 0, false, 0);  // the engine finished the cast
  CHECK(st.stop == Stop::None && !e.acting);
  Economy hung(31, 51, true);
  for (uint32_t i = 0; i < 4 * 51; ++i) st = hung.Feed(1, 0, false, 31);  // Spell: a hung cast, 4 rounds
  CHECK(st.stop == Stop::RoundDone && !hung.acting);
  Economy atk(31, 51, true);
  for (int i = 0; i < 51; ++i) st = atk.Feed(1, 0, false, 3);  // Attack: one round
  CHECK(st.stop == Stop::RoundDone);
  CHECK(IsCastAction(191) && IsCastAction(192) && IsCastAction(95) && !IsCastAction(3) && !IsCastAction(34));
}

TEST_CASE("tbc economy: a cast with no casting time still spends the action") {
  // All-spells suite: Identify (SPWI105, speed 0) went off with the engine's cast feedback while every frame showed
  // no action, so the turn's action stayed free. The cast feedback takes it.
  Economy e(31, 51, true);
  auto st = e.Feed(1, 0, false, 0);
  CHECK(!e.action_used);
  CHECK(e.SawCast());
  CHECK(e.action_used && e.act_action == 191 && !e.acting);
  CHECK(!e.SawCast());  // once
  st = e.Feed(1, 0, false, 3);  // a later attack: no action left
  CHECK(st.stop == Stop::NoAction);
}

TEST_CASE("tbc onsets: a 75-tick impact timed to its spell's visuals resolves now, a damage series stays clocked") {
  // Stygian Ice Storm (SPWI705) as seen one tick after it landed: op12 8d8 at 74, op373 ice drop 64, op269 shake
  // and op174 sound 69, op128 44 (all one source).
  const uint64_t ice = 0x353037495750ull, other = 0x313032495750ull;
  OnsetSeen v[] = {{74, 12, ice, OnsetKind(74, 12)}, {64, 373, ice, OnsetKind(64, 373)}, {69, 269, ice, OnsetKind(69, 269)},
                   {69, 174, ice, OnsetKind(69, 174)}, {44, 128, ice, OnsetKind(44, 128)}};
  CHECK(v[0].kind == 0);  // alone: on a 5-second step
  SyncSpellOnsets(v, 5);
  CHECK(v[0].kind == 1 && v[1].kind == 2 && v[2].kind == 1 && v[3].kind == 2 && v[4].kind == 1);
  // A damage series with a sound at each step: the same opcode at 75 and 150 stays round-clocked.
  OnsetSeen dot[] = {{75, 12, other, 0}, {150, 12, other, 0}, {75, 174, other, 2}, {150, 174, other, 2}};
  SyncSpellOnsets(dot, 4);
  CHECK(dot[0].kind == 0 && dot[1].kind == 0);
  // Visuals of another spell do not pull it in; visuals 20 ticks away do not either.
  OnsetSeen apart[] = {{75, 12, other, 0}, {70, 373, ice, 2}, {150, 12, ice, 0}, {130, 373, ice, 2}};
  SyncSpellOnsets(apart, 4);
  CHECK(apart[0].kind == 0 && apart[2].kind == 0);
}

TEST_CASE("tbc projectiles: theirs move in their caster's turn, one born outside it flies on and lands") {
  ProjectilePace pace;
  PulseBudget pulses;
  const int32_t ignus = 7, tno = 1, fire = 100, missile = 101, cloud = 102;
  // Ignus' fire that started the fight: first seen in the Nameless One's turn, it keeps flying.
  CHECK(pace.Runs(ignus, fire, tno, false, &pulses));
  CHECK(pace.Runs(ignus, fire, tno, false, &pulses));
  // Ignus' own-turn missile: moves in his turn, waits in another's.
  CHECK(pace.Runs(ignus, missile, ignus, false, &pulses));
  CHECK(!pace.Runs(ignus, missile, tno, false, &pulses));
  // A landed cloud born free still keeps to its caster's pulse budget.
  CHECK(!pace.Runs(ignus, cloud, tno, true, &pulses));
  CHECK(pace.Runs(ignus, cloud, ignus, true, &pulses));
  pace.Clear();
  CHECK(pace.free.empty());
}

TEST_CASE("tbc projectiles: a swarm whose pulses are over flies off at once; Shroud of Shadows keeps a round per round") {
  ProjectilePace pace;
  PulseBudget pulses;
  const int32_t dakkon = 7, foe = 2, swarm = 200, shroud = 201;
  // Landed: paced by the round (its caster's turn, this round's ticks).
  for (int i = 0; i < PulseBudget::kFirst; ++i) CHECK(pace.Runs(dakkon, swarm, dakkon, true, &pulses));
  CHECK(!pace.Runs(dakkon, swarm, dakkon, true, &pulses));  // the round's ticks are spent on the last pulse
  CHECK(!pace.Runs(dakkon, swarm, foe, true, &pulses));
  // Its counter ran out (or it no longer counts as landed): the flight off runs in anyone's turn, budget or not.
  CHECK(pace.Runs(dakkon, swarm, foe, false, &pulses));
  CHECK(pace.Runs(dakkon, swarm, dakkon, false, &pulses));
  // A missile that never landed is not freed by that rule.
  CHECK(pace.Runs(dakkon, 203, dakkon, false, &pulses));
  CHECK(!pace.Runs(dakkon, 203, foe, false, &pulses));

  // Shroud of Shadows: only SPWI408 stays on its caster.
  CHECK(StaysOnCaster("SPWI408") && !StaysOnCaster("SPWI212") && !StaysOnCaster(""));
  CHECK(!pace.Known(shroud));
  pace.Aura(shroud, dakkon);
  CHECK(pace.Known(shroud) && pace.IsAura(shroud) && pace.AurasOf(dakkon) == std::vector<int32_t>{shroud});
  CHECK(pace.AurasOf(foe).empty());
  // 75 ticks in the cast round, in anyone's turn, then it waits for its caster's next turn start.
  int ran = 0;
  for (int i = 0; i < 40; ++i) ran += pace.Runs(dakkon, shroud, dakkon, false, &pulses) ? 1 : 0;
  for (int i = 0; i < 100; ++i) ran += pace.Runs(dakkon, shroud, foe, false, &pulses) ? 1 : 0;
  CHECK(ran == PulseBudget::kFirst);
  pulses.NewRound(shroud);
  ran = 0;
  for (int i = 0; i < 100; ++i) ran += pace.Runs(dakkon, shroud, foe, false, &pulses) ? 1 : 0;
  CHECK(ran == PulseBudget::kRound);
  pace.Clear();
  CHECK(!pace.Known(shroud) && pace.landed.empty());
}

TEST_CASE("tbc ice knife: a missed one lies 5 s in real time, in a fight until its caster's next turn") {
  const int32_t knife = 100, tno = 1, foe = 2;
  const int32_t engine_ticks = 45 * 7;  // caster level 7: 21 s in the engine
  // Real time: 6 ticks of falling do not count, then 75 on the ground; the engine's time runs on (the cold's penalty).
  MissedKnives rt;
  int32_t left = engine_ticks;
  uint32_t now = 1000;
  CHECK(rt.Tick(knife, tno, false, false, now, &left));
  for (int i = 0; i < 6; ++i) CHECK(!rt.Tick(knife, tno, false, false, ++now, &left));
  for (int i = 0; i < 74; ++i) rt.Tick(knife, tno, true, false, ++now, &left);
  CHECK(left == engine_ticks - 80);
  CHECK(!rt.knives[knife].melted);
  rt.Tick(knife, tno, true, false, ++now, &left);
  CHECK(left == 0 && rt.knives[knife].melted);
  // In a fight: 2000 ticks of other turns change nothing; another creature's turn neither; the caster's next one does.
  MissedKnives f;
  left = engine_ticks, now = 1000;
  f.Tick(knife, tno, true, true, now, &left);
  for (int i = 0; i < 2000; ++i) f.Tick(knife, tno, true, true, ++now, &left);
  CHECK(left == engine_ticks);
  CHECK(f.CasterTurn(foe) == 0);
  f.Tick(knife, tno, true, true, ++now, &left);
  CHECK(left == engine_ticks);
  CHECK(f.CasterTurn(tno) == 1);
  f.Tick(knife, tno, true, true, ++now, &left);
  CHECK(left == 0 && f.knives[knife].melted);
  // The fight ends first: 5 seconds from then on. A pause that takes the clock a tick back adds nothing.
  MissedKnives e;
  left = engine_ticks, now = 1000;
  for (int i = 0; i < 300; ++i) e.Tick(knife, tno, true, true, ++now, &left);
  e.Tick(knife, tno, true, false, now - 1, &left);
  CHECK(left == engine_ticks);
  e.Tick(knife, tno, true, false, now + 73, &left);
  CHECK(left > 0);
  e.Tick(knife, tno, true, false, now + 74, &left);
  CHECK(left == 0);
  // A loaded game may hand the same id to another knife: it starts anew.
  left = engine_ticks;
  CHECK(e.Tick(knife, foe, true, false, 100, &left));
  CHECK(left == engine_ticks && e.knives.size() == 1);
}

TEST_CASE("tbc status: a glow that outlasts the buff does not stretch its icon, a glow alone is no status") {
  // Blessing (SPPR101) as seen in game: op130 bless 450 ticks left, op9 glow 480 (tbc_spells_all, 2026-11-25)
  StatusEffect bless, glow;
  bless.parent_type = glow.parent_type = 1;
  bless.parent = glow.parent = "SPPR101";
  bless.timed = glow.timed = true;
  bless.left = 450, bless.opcode = 130, bless.key = 1;
  glow.left = 480, glow.opcode = 9, glow.key = 2;
  auto icons = CollectStatus(1, {bless, glow}, 0, 75, nullptr, 8);
  CHECK(icons.size() == 1 && icons[0].rounds == 6);
  CHECK(CollectStatus(1, {glow}, 0, 75, nullptr, 8).empty());
  // an attached spell object (opcode unknown) still counts
  StatusEffect att = bless;
  att.opcode = -1, att.left = 300;
  icons = CollectStatus(1, {att}, 0, 75, nullptr, 8);
  CHECK(icons.size() == 1 && icons[0].rounds == 4);
}

TEST_CASE("tbc status: Halo's parentless AC takes the spell whose glow arrived with it, not an old one") {
  using namespace pstf::tbc;
  OrphanMap m;
  // first look: an old Blessing (parented, timed) and nothing else: nothing is "arriving"
  std::vector<StatusEffect> fx{{1, "SPPR101", 0, 300, true, false, 0x10}};
  AttributeOrphans(0x180018, &fx, 1000, &m);
  // Halo of Lesser Revelation lands (projectile 259): its op9 glow (parent SPPR105, 45 ticks) and the AC effect
  // the projectile builds with no parent, 20 s per level
  fx = {{1, "SPPR101", 0, 290, true, false, 0x10}, {1, "SPPR105", 0, 45, true, false, 0x50, 9},
        {0, "", 0, 4200, true, false, 0x58}};
  AttributeOrphans(0x180018, &fx, 1010, &m);
  CHECK(fx[2].parent == "SPPR105");
  // a creature seen for the first time with an orphan and a parented effect: no guess
  std::vector<StatusEffect> first{{1, "SPPR101", 0, 300, true, false, 0x70}, {0, "", 0, 900, true, false, 0x78}};
  AttributeOrphans(0x190019, &first, 1010, &m);
  CHECK(first[1].parent.empty());
}

TEST_CASE("tbc round clock: an attached object's pulse fires once per owner round (Conflagration)") {
  // the engine: 51 (ROUND_LENGTH) after a burn, -1 per update; the shift gives the frame's ticks back
  uint16_t c = 51;
  for (int t = 0; t < 300; ++t) {  // 300 world ticks of other creatures' turns: no burn
    c = static_cast<uint16_t>(c - 1);
    c = PulseAfterShift(c, 1);
  }
  CHECK(c == 51);
  c = PulseAfterShift(c, -75);  // the owner's turn start
  CHECK(c == 0);                // its next update burns
  CHECK(PulseAfterShift(c, 1) == 0);  // the same frame's shift keeps it due
  CHECK(PulseAfterShift(1, -75) == 0 && PulseAfterShift(0x7FF0, 100) == 0x7FFF);
}

TEST_CASE("tbc D1: an effect that lands out of turn covers its first owner turn too") {
  // Curse 30 s = 450 ticks, landed on a foe: first turn start steps nothing, six foe turns covered (END at T7).
  CHECK(EffectCoversFirstTurn(true, 4096, 450, false));
  CHECK(!EffectCoversFirstTurn(false, 4096, 450, false));   // self-cast in the caster's own turn
  CHECK(!EffectCoversFirstTurn(true, 4096, 0, false));      // an instant damage record has no turn to cover
  CHECK(!EffectCoversFirstTurn(true, 4096, 450, true));     // presentation, not a rule effect
  CHECK(!EffectCoversFirstTurn(true, 7, 450, false));       // delayed: lands later, that is when its count starts
}

TEST_CASE("tbc persistent effects: the cast-turn pulse is only on the creature whose turn it is") {
  // Prayer's aura is added to the caster during the caster's turn (pulse now, everyone in range gets it at once);
  // Acid Storm's poison is added to the thug during the caster's turn and waits for the thug's own turn (D2).
  CHECK(FirstPulseNow(true, true));
  CHECK(!FirstPulseNow(true, false));
  CHECK(!FirstPulseNow(false, true));
}

TEST_CASE("tbc D2: Acid Storm's hits are one series, none of them in the caster's turn") {
  // what one victim got as the cloud landed (game log 2026-12-29, SPWI701 at level 20)
  std::vector<OnsetSeen> v;
  for (int i = 0; i < 6; ++i) v.push_back({19 + 75 * i, 12, 7, 0});
  v.push_back({19, 25, 7, 0});  // the poisoned state: on at once
  v.push_back({11, 369, 7, 0});
  for (auto& o : v) o.kind = OnsetKind(o.left, o.opcode);
  CHECK(v[0].kind == 1 && v[1].kind == 1);  // each on its own looks like the landing
  SyncSpellOnsets(v.data(), static_cast<int>(v.size()));
  for (int i = 0; i < 6; ++i) CHECK(v[i].kind == 0);
  CHECK(v[6].kind == 1);
  CHECK(v[7].kind == 2);
  // two hits are no series; an impact and hits from another source stay as they are
  OnsetSeen two[] = {{19, 12, 7, 1}, {94, 12, 7, 1}, {169, 12, 8, 0}};
  SyncSpellOnsets(two, 3);
  CHECK(two[0].kind == 1 && two[1].kind == 1);
  // Adder's Kiss: its first hit is due at once and stays in the cast turn, the later ones are on the 75-tick steps
  OnsetSeen adder[] = {{2, 12, 9, 1}, {75, 12, 9, 0}, {150, 12, 9, 0}, {225, 12, 9, 0}};
  SyncSpellOnsets(adder, 4);
  CHECK(adder[0].kind == 1 && adder[1].kind == 0 && adder[3].kind == 0);
  // Desert Hell: four hits spread over its animation, all now
  OnsetSeen desert[] = {{30, 12, 5, 1}, {60, 12, 5, 1}, {90, 12, 5, 1}, {120, 12, 5, 0}};
  SyncSpellOnsets(desert, 4);
  for (const auto& o : desert) CHECK(o.kind == 1);
}

TEST_CASE("tbc D2: Swarm Curse bites every victim at its own turn starts, as often as in real time") {
  const int32_t a = 0x180018, b = 0x1C001C, outsider = 0x290029, other = 0x880088;
  auto all = [](int32_t) { return true; };
  SwarmHits s;
  s.Land({a, b, outsider}, 225, 4);  // level 20: 225 ticks = 3 bites; nobody of them was the spell's target
  CHECK(s.round == 4);
  CHECK(s.Ticks(all) == 225);
  CHECK(!s.Take(other));  // not one of its victims
  CHECK(s.Take(a) && s.Take(a) && s.Take(a));
  CHECK(!s.Take(a));      // three, then no more
  CHECK(s.Ticks(all) == 225);  // the others still get all of theirs
  CHECK(s.Take(b) && s.Take(outsider));
  CHECK(s.Ticks(all) == 150);  // a fight that ends now leaves two bites to real time
  CHECK(s.Ticks([&](int32_t id) { return id == a; }) == 0);  // the rest are dead: it flies off
  CHECK(s.Take(b) && s.Take(b) && s.Take(outsider) && s.Take(outsider));
  CHECK(s.Ticks(all) == 0);
  SwarmHits late;  // the fight begins in the middle of one: 150 left = bites at 75 and 0; 149 = the same two
  late.Land({a}, 150, 1);
  late.Land({b}, 149, 1);
  CHECK(late.left[a] == 2 && late.left[b] == 2);
  SwarmHits none;  // it landed on nobody
  none.Land({}, 0, 1);
  CHECK(none.Ticks(all) == 0);
}

TEST_CASE("tbc turns: the turn-lost check waits for the engine's state after the step") {
  LoseTurnCheck c;
  CHECK(!c.Due(5));  // not started
  c.Start();
  CHECK(!c.Due(0));  // the turn-start frame itself: STATE still has the expired sleep's bit
  CHECK(!c.Due(1));
  CHECK(c.Due(1));   // 2 ticks in: read now
  CHECK(!c.Due(1));  // once per turn
  c.Start();
  CHECK(c.Due(3));
}

TEST_CASE("tbc turns: a confused creature rolls once per turn and takes no orders") {
  CHECK(IsConfused(0x80000000LL) && IsConfused(0x80000004LL));
  CHECK(!IsConfused(0) && !IsConfused(0x4) && !IsConfused(-1));
  CHECK(!IsConfused(0x80000800LL));  // dead
  CHECK(!ConfusionRollDue(false, false, 0));  // the turn-start step may still end the confusion
  CHECK(!ConfusionRollDue(false, false, 1));
  CHECK(ConfusionRollDue(false, false, 2));
  CHECK(ConfusionRollDue(false, false, 40));   // asked again until the engine could roll
  CHECK(!ConfusionRollDue(true, false, 75));   // no second roll in a long turn
  CHECK(!ConfusionRollDue(false, true, 10));   // confused after it acted: from its next turn
  CHECK(PlayerCommands(true, false, false));
  CHECK(!PlayerCommands(true, false, true));   // the engine unselects a confused party member
  CHECK(!PlayerCommands(true, true, false) && !PlayerCommands(false, false, false));
}

TEST_CASE("tbc turns: confused, panicked and berserk creatures are left to the engine's AI") {
  // Confusion (SPWI402) set 0x80000000 on the thug; the idle nudge then ordered Attack(Player6) every turn
  CHECK(EngineDrivesAi(0x80000000LL));
  CHECK(EngineDrivesAi(0x4));   // panic (Horror, Ignus' Terror)
  CHECK(EngineDrivesAi(0x2));   // berserk
  CHECK(EngineDrivesAi(0x4 | 0x40000));
  CHECK(!EngineDrivesAi(0));
  CHECK(!EngineDrivesAi(0x40000));  // blind: still our nudge
  CHECK(!EngineDrivesAi(-1));
}

// Issue #4: whose turn a party member's turn is, and what keeps it from ending.
TEST_CASE("tbc turn lock: the engine's own Orderable decides who commands; helpless loses the turn") {
  CHECK(WhoControls(true, 0) == Control::Player);
  CHECK(WhoControls(true, 0x40000) == Control::Player);          // blind: still commanded
  CHECK(WhoControls(false, 0x4) == Control::Engine);             // Horror
  CHECK(WhoControls(false, 0x80000000LL) == Control::Engine);    // Confusion
  CHECK(WhoControls(false, 0x2) == Control::Engine);
  CHECK(WhoControls(true, 0x2) == Control::Player);              // a rage the engine still takes orders in
  CHECK(WhoControls(false, 0x2000) == Control::Engine);          // charmed
  CHECK(WhoControls(false, 0x100000) == Control::Engine);        // feebleminded: it stands
  CHECK(WhoControls(false, 0) == Control::Engine);               // no state bit (another's time stop)
  for (int64_t s : {0x1, 0x8, 0x20, 0x40, 0x80, 0x8 | 0x4}) CHECK(WhoControls(false, s) == Control::Helpless);
  CHECK(std::string(ControlWhy(0x4)) == "panicked" && std::string(ControlWhy(0x80000000LL)) == "confused");
  CHECK(std::string(ControlWhy(0x8)) == "helpless" && std::string(ControlWhy(0)) == "not orderable");
}

TEST_CASE("tbc turn lock: End Turn and orders wait for what is in progress") {
  HoldIn in;
  CHECK(WhatHolds(in) == Hold::None);
  CHECK(MayEndTurn(Control::Player, Hold::None) && MayOrder(Control::Player, Hold::None, false));
  in.order = true;  // walking up to its target: no End Turn, another order may replace it
  CHECK(WhatHolds(in) == Hold::Order);
  CHECK(!MayEndTurn(Control::Player, Hold::Order) && MayOrder(Control::Player, Hold::Order, false));
  in.stuck = kStuckTicks;  // ... unless the way is blocked
  CHECK(WhatHolds(in) == Hold::None);
  in = {};
  in.acting = true;
  CHECK(WhatHolds(in) == Hold::Acting);
  CHECK(!MayEndTurn(Control::Player, Hold::Acting) && !MayOrder(Control::Player, Hold::Acting, false));
  in = {};
  for (SpellWait w : {SpellWait::Casting, SpellWait::Appearing, SpellWait::Flying, SpellWait::Pulsing, SpellWait::Landing,
                      SpellWait::Settling}) {
    in.spell = w;
    CHECK(WhatHolds(in) == Hold::Spell);
  }
  CHECK(!MayEndTurn(Control::Player, Hold::Spell) && !MayOrder(Control::Player, Hold::Spell, false));
  in.spell = SpellWait::Capped;  // a hung spell never locks the fight
  CHECK(WhatHolds(in) == Hold::None);
  in = {};
  in.reaction = in.aiming = true;
  CHECK(WhatHolds(in) == Hold::Reaction && !MayOrder(Control::Player, Hold::Reaction, true));
  for (Hold h : {Hold::None, Hold::Order, Hold::Acting, Hold::Spell})
    for (Control c : {Control::Engine, Control::Helpless}) CHECK(!MayEndTurn(c, h) && !MayOrder(c, h, true));
}

TEST_CASE("tbc attack_ends_turn: when the player's attack counts as over") {
  Economy e(31.0, 51, true);
  e.want_swings = 2;
  const auto ends = [&](bool on = true, Control c = Control::Player, Hold h = Hold::None, bool path = false) {
    return AttackOver(on, e, c, h, path);
  };
  CHECK(!ends());        // a fresh turn
  e.Feed(1, 0, true, 3);  // walks up to its target
  CHECK(!ends());
  e.Feed(1, 0, false, 3);
  e.Swing();
  e.Feed(1, 0, false, 3);
  CHECK(e.acting && !ends());  // one of two swings
  e.Swing();
  uint32_t t = 0;
  while (e.acting && t < 100) ++t, e.Feed(1, 0, false, 3);
  CHECK(t == Economy::kSwingTailTicks);
  CHECK(e.MoveLeft() && !ends());  // just stopped
  t = 0;
  while (!ends() && t < 100) { ++t; CHECK(!e.Feed(1, 0, false, 0).end_turn); }  // the economy itself would go on: feet left
  CHECK(t == kAfterAttackTicks - 1);  // the tick it stopped in counts
  CHECK(!ends(false));                             // the option off
  CHECK(!ends(true, Control::Engine));             // berserk: the engine's own rule
  CHECK(!ends(true, Control::Player, Hold::Spell) && !ends(true, Control::Player, Hold::Reaction));
  CHECK(!ends(true, Control::Player, Hold::None, true));  // walks: when it has arrived
  Economy foe = e;
  foe.party = false;
  CHECK(!AttackOver(true, foe, Control::Player, Hold::None, false));
  // never swung (its foe died or ran first), and what is no attack: the player ends the turn
  Economy none = e;
  none.swings = 0;
  CHECK(!AttackOver(true, none, Control::Player, Hold::None, false));
}

TEST_CASE("tbc attack_ends_turn: a spell, an ability or an item counts too, once it is over") {
  const auto over = [](const Economy& e, bool on = true, Control c = Control::Player, Hold h = Hold::None, bool path = false,
                       bool aiming = false) { return ActionOver(on, e, c, h, path, aiming); };
  Economy fresh(31.0, 51, true);
  CHECK(!over(fresh));
  // an item used while it is still "walking" up to its target
  Economy item(31.0, 51, true);
  item.Feed(1, 1.0, true, 34);
  CHECK(!item.action_used);
  CHECK(item.SawItem() && item.action_used && item.act_action == 34 && item.since_act == 0);
  CHECK(!item.SawItem());  // once
  CHECK(!over(item));      // just now
  for (uint32_t i = 0; i < kAfterAttackTicks; ++i) CHECK(!item.Feed(1, 0, false, 0).end_turn);
  CHECK(over(item) && !AttackOver(true, item, Control::Player, Hold::None, false));
  CHECK(!over(item, false) && !over(item, true, Control::Engine) && !over(item, true, Control::Player, Hold::Spell));
  CHECK(!over(item, true, Control::Player, Hold::None, true) && !over(item, true, Control::Player, Hold::None, false, true));
  CHECK(item.Feed(1, 0, false, 34).stop == Stop::NoAction);  // a second one in this turn
  // a spell: over when its action has stopped
  Economy cast(31.0, 51, true);
  cast.Feed(1, 0, false, 31);
  CHECK(cast.acting && !over(cast));
  for (uint32_t i = 0; i <= kAfterAttackTicks; ++i) cast.Feed(1, 0, false, 0);
  CHECK(over(cast));
  cast.party = false;
  CHECK(!over(cast));
  // Block, but not Run: its feet are what it is for
  Economy block(31.0, 51, true), run(31.0, 51, true);
  Stance s, r;
  CHECK(ApplyBlock(&block, &s, true, 2) && ApplyRun(&run, &r));
  CHECK(!over(block));
  for (uint32_t i = 0; i <= kAfterAttackTicks; ++i) block.Feed(1, 0, false, 0), run.Feed(1, 0, false, 0);
  CHECK(over(block) && !over(run));
}

TEST_CASE("tbc moment pictures: shorter than a round = world time, longer = the round clock") {
  // the Bone Charm's op 369 sparkle (1 s = 15 ticks) looped until its owner's next turn; Swarm Curse's flies last 15 s
  CHECK(IsMomentPicture(15) && IsMomentPicture(45) && !IsMomentPicture(75) && !IsMomentPicture(225));
  MomentBook b;
  bool fresh = false;
  CHECK(b.Moment(0x1000, 7, 515, 15, &fresh) && fresh);
  CHECK(b.Moment(0x1000, 7, 515, 1, &fresh) && !fresh);
  CHECK(!b.Moment(0x2000, 7, 725, 225, &fresh) && fresh);
  CHECK(!b.Moment(0x2000, 7, 575, 40, &fresh) && !fresh);  // its last round: still the round clock's
  CHECK(!b.Moment(0x1000, 7, 900, 225, &fresh) && fresh);  // the sparkle is gone, a long picture took its memory
  b.Prune(7, {0x1000});
  CHECK(b.e.size() == 1);
  CHECK(b.Moment(0x2000, 7, 940, 15, &fresh) && fresh);  // pruned: judged anew
  b.Prune(8, {});
  CHECK(b.e.size() == 2);  // another creature's
}

TEST_CASE("tbc attack_ends_turn: the turn ends only when walking off would be punished") {
  int asked = 0;
  const auto foe = [&] { ++asked; return true; };
  const auto nobody = [&] { ++asked; return false; };
  AttackEnd a;
  CHECK(!a.Step(false, foe) && asked == 0);  // the attack still runs
  CHECK(a.Step(true, foe) && !a.free);
  AttackEnd b;
  asked = 0;
  CHECK(!b.Step(true, nobody) && b.free);  // the only foe near is dead
  CHECK(!b.Step(true, foe) && asked == 1);  // walks up to another foe then: still the player's to end
}

TEST_CASE("tbc turn lock: spells the player goes on aiming") {
  HoldIn in;
  in.aiming = in.acting = true;  // Force Missiles: the next target is asked for
  in.flying = 1;
  in.spell = SpellWait::Flying;
  CHECK(WhatHolds(in) == Hold::Spell);  // no End Turn while one flies
  CHECK(MayOrder(Control::Player, Hold::Spell, true));  // the click on the next target goes through
  in.flying = 0;
  CHECK(WhatHolds(in) == Hold::None);  // End Turn drops the rest
  in = {};
  in.hovering = true;  // Missile of Patience: its own object counts as flying for as long as it hovers
  in.flying = 1;
  in.spell = SpellWait::Flying;
  CHECK(WhatHolds(in) == Hold::None);
}

TEST_CASE("tbc turn lock: the spell clock starts again with each phase and stops at the cap") {
  SpellHoldClock c;
  c.Feed(SpellWait::Casting, 1);
  c.Feed(SpellWait::Casting, 10);
  CHECK(c.ticks == 10);
  c.Feed(SpellWait::Flying, 1);
  CHECK(c.ticks == 0);
  SpellWaitIn in;
  in.flying = 1;
  uint32_t n = 0;
  for (; n < 2 * kSpellHoldCapTicks; ++n) {
    in.waited = c.ticks;
    const SpellWait w = TurnWaitsForSpell(in);
    c.Feed(w, 1);
    if (w == SpellWait::Capped) break;
  }
  CHECK(n == kSpellHoldCapTicks);
  in.waited = c.ticks;
  CHECK(TurnWaitsForSpell(in) == SpellWait::Capped);  // and stays capped
}

TEST_CASE("tbc economy: a party turn the engine took ends by itself, whatever the player did before") {
  Economy stand(31, 51, true);
  stand.Feed(1, 5, true, 23);   // the player walked ...
  stand.Feed(500, 0, false, 0);  // ... and thought for a long time
  stand.EngineTakes();
  EconomyStep st;
  for (int i = 0; i < 34; ++i) st = stand.Feed(1, 0, false, 0);
  CHECK(!st.end_turn && !st.nudge);
  CHECK(stand.Feed(1, 0, false, 0).end_turn);  // 35 ticks of nothing: it stands

  Economy flee(31, 51, true);
  flee.EngineTakes();
  flee.Feed(1, 0, false, 24);  // Panic
  int ticks = 0;
  do st = flee.Feed(1, 0.5, true, 23), ++ticks;
  while (!st.end_turn && ticks < 100);
  CHECK(flee.walked_ft > 30.9);  // never cut while it runs and has feet
  CHECK(flee.Feed(1, 0, false, 23).end_turn);

  Economy hit(31, 51, true);
  hit.EngineTakes();
  for (int i = 0; i < 50; ++i) CHECK(!hit.Feed(1, 0, false, 3).end_turn);  // its swing is not cut
  hit.Feed(1, 0, false, 3);
  for (int i = 0; i < 7; ++i) st = hit.Feed(1, 0, false, 0);
  CHECK(!st.end_turn || hit.idle >= Economy::kIdleTicks);
  CHECK(hit.Feed(1, 0, false, 0).end_turn);

  Economy player(31, 51, true);
  CHECK(!player.Feed(600, 0, false, 0).end_turn);  // the player's own turn still waits for End Turn
}

TEST_CASE("tbc turn lock: HUD data, buttons and the move preview") {
  HudView v;
  v.on = v.locked = true;
  v.can_end = false;
  CHECK(BuildHudLua(v).find(",locked=true,busy=false,canEnd=false,") != std::string::npos);
  const std::string m = BuildHudMenu(true);
  CHECK(m.find("greyscale lua \"pstfEndTurnOff()\"") != std::string::npos);
  CHECK(m.find("function pstfBarClick(k)\n\tif pstfTbc.on and pstfTbc.busy then return end") != std::string::npos);
  PreviewGate g;
  g.party = g.show_line = g.move_left = true;
  CHECK(std::string(PreviewBlock(g)).empty());
  g.locked = true;
  CHECK(std::string(PreviewBlock(g)) == "no orders now");
}

TEST_CASE("tbc turns: sleeping, stunned, paralysed, held, frozen or stone creatures lose their turn") {
  // STATE bits as the all-spells suite saw them: Chromatic Orb 0x20 (paralyse), Horror 0x4, Confusion 0x80000000
  CHECK(LosesTurn(0x20));
  CHECK(LosesTurn(0x1));
  CHECK(LosesTurn(0x8));
  CHECK(LosesTurn(0x40) && LosesTurn(0x80));
  CHECK(!LosesTurn(0x4));          // panic: the engine's AI runs away on its turn
  CHECK(!LosesTurn(0x80000000LL)); // confused: acts on its own
  CHECK(!LosesTurn(0x2));          // berserk
  CHECK(!LosesTurn(0x40000));      // blind: acts with penalties
  CHECK(!LosesTurn(0x800 | 0x20)); // dead
  CHECK(!LosesTurn(0) && !LosesTurn(-1));
}

TEST_CASE("tbc status: in a fight the drain frame keeps the length from the cast and never refills between turns") {
  // A 17-round buff (1275 ticks) cast in a fight: the round clock holds effect time while the world clock runs, so
  // `left` stays 1275 through the cast turn and other creatures' turns, then drops 75 at each owner turn start.
  StatusSpans spans;
  std::vector<StatusEffect> fx{{1, "SPWI216", 0, 1275, true, false, 1, 0}};
  auto icons = CollectStatus(9, fx, 5000, 75, &spans, 8);
  CHECK(icons.size() == 1 && icons[0].rounds == 17 && icons[0].share == 1.0);
  for (int64_t now = 5001; now < 5400; now += 7) {  // other turns: world time runs, left does not
    icons = CollectStatus(9, fx, now, 75, &spans, 8);
    CHECK(icons[0].share == 1.0 && icons[0].rounds == 17);
  }
  fx[0].left = 1200;  // the owner's turn start
  icons = CollectStatus(9, fx, 5400, 75, &spans, 8);
  CHECK(icons[0].rounds == 16 && std::abs(icons[0].share - 1200.0 / 1275.0) < 1e-9);
  for (int64_t now = 5401; now < 5800; now += 7) {  // and it stays there, no refill
    icons = CollectStatus(9, fx, now, 75, &spans, 8);
    CHECK(icons[0].rounds == 16 && std::abs(icons[0].share - 1200.0 / 1275.0) < 1e-9);
  }
  // ten rounds on: 7 of 17 left
  fx[0].left = 525;
  icons = CollectStatus(9, fx, 9000, 75, &spans, 8);
  CHECK(icons[0].rounds == 7 && std::abs(icons[0].share - 525.0 / 1275.0) < 1e-9);
  // a recast: the time left goes up, the span starts again from the new length
  fx[0].left = 1275;
  icons = CollectStatus(9, fx, 9100, 75, &spans, 8);
  CHECK(icons[0].rounds == 17 && icons[0].share == 1.0);
}

TEST_CASE("tbc onsets: a classified delayed effect is forgotten when it runs, so reused memory is classified anew") {
  // tbc_decay.lua: Submerge the Will's delayed op375 (29 ticks: resolves now) landed at an address where an earlier
  // round-clocked effect had lived; the stale entry round-clocked the shield to its caster's next turn.
  OnsetBook b;
  const uint64_t addr = 0x7F00AA00, tno = 0x860086, sub = 0x393131495750ull, old = 0x333031525050ull;
  b.Add(addr, 0, tno, 12, old);       // an earlier damage step, round-clocked
  CHECK(b.Known(addr, tno, 12, old) && b.Kind(addr) == 0);
  uint64_t none[1] = {0};
  b.Prune(tno, none, 0);              // it ran: no longer pending on its owner
  CHECK(b.Kind(addr) == -1);
  CHECK(!b.Known(addr, tno, 375, sub));  // the new effect at that address is new
  b.Add(addr, 1, tno, 375, sub);
  CHECK(b.Kind(addr) == 1);
  // a reuse within one pass (no prune between): another opcode or source is not the same effect
  CHECK(!b.Known(addr, tno, 12, old) && b.Kind(addr) == -1);
  // another creature's prune leaves this creature's entries
  b.Add(addr, 1, tno, 375, sub);
  b.Prune(0x180018, none, 0);
  CHECK(b.Kind(addr) == 1);
  uint64_t live[1] = {addr};
  b.Prune(tno, live, 1);
  CHECK(b.Kind(addr) == 1);
}

TEST_CASE("tbc status: an orphan the creature already had does not take a newly arriving spell") {
  // the all-spells suite: Blindness (60 s) showed 50 rounds: a 3750-tick parentless leftover on the foe took it
  OrphanMap m;
  std::vector<StatusEffect> fx{{0, "", 0, 3750, true, false, 0x90}};
  AttributeOrphans(0x180018, &fx, 1000, &m);  // first look: the leftover
  fx = {{0, "", 0, 3750, true, false, 0x90}, {1, "SPWI115", 0x400, 900, true, false, 0x98, 74}};
  AttributeOrphans(0x180018, &fx, 1020, &m);  // Blindness arrives
  CHECK(fx[0].parent.empty());
  const auto icons = CollectStatus(0x180018, fx, 1020, 75, nullptr, 8);
  CHECK(icons.size() == 1 && icons[0].parent == "SPWI115" && icons[0].rounds == 12);
}

TEST_CASE("tbc status: a menu or a pause takes a tick or two off the clock, nameless effects keep their spell") {
  // A player's save, 2027-01-01: the crypt priest's Curse (op 379 with no parent) lost its icon as the options opened.
  constexpr int32_t kTno = 0x720072;
  OrphanMap m;
  StatusSpans spans;
  std::vector<StatusEffect> fx;
  AttributeOrphans(kTno, &fx, 511000, &m);
  m.NoteCast("SPPR103", 0x400, 511001, true);
  const auto look = [&](int64_t now, int32_t left) {
    fx = {{0, "", 0, left, true, false, 0x40, 379}};
    AttributeOrphans(kTno, &fx, now, &m);
    return CollectStatus(kTno, fx, now, 75, &spans, 8);
  };
  CHECK(look(511005, 450).size() == 1);
  CHECK(look(511097, 375).size() == 1);
  for (const auto& [now, left] : {std::pair<int64_t, int32_t>{511095, 377}, {511095, 375}, {511094, 376}, {511086, 375}}) {
    const auto icons = look(now, left);
    CHECK(icons.size() == 1 && icons[0].parent == "SPPR103" && icons[0].share < 0.9);  // and the frame does not fill up again
  }
  CHECK(look(500000, 450).empty());  // a game was loaded: another game's effect at the same address
}

TEST_CASE("tbc status: a spell seen before a load, or an older one still sounding, does not name the next one") {
  // A player's report, 2026-12-29: Shroud of Shadows after loading a game showed as Guardian Mantle.
  constexpr int32_t kTno = 0x880088;
  const std::vector<StatusEffect> mantle{{1, "SPWI704", 0, 700, false, true, 0x10, 174}};   // its queued sounds
  const std::vector<StatusEffect> shroud{{0, "", 0, 300, true, false, 0x20, 0}, {0, "", 0, 300, true, false, 0x28, 59}};
  OrphanMap m;
  std::vector<StatusEffect> fx, none;
  AttributeOrphans(kTno, &none, 5000, &m);
  m.NoteCast("SPWI704", 0, 5001, true);
  fx = mantle;
  AttributeOrphans(kTno, &fx, 5005, &m);
  // the clock went back: whatever arrives next is not the Mantle's
  OrphanMap loaded = m;
  AttributeOrphans(kTno, &none, 1000, &loaded);
  fx = shroud;
  AttributeOrphans(kTno, &fx, 1005, &loaded);
  CHECK(fx[0].parent.empty());
  // Shroud cast while the Mantle's sounds are still queued: the later cast names it
  m.NoteCast("SPWI408", 0, 5100, true);
  fx = mantle;
  AttributeOrphans(kTno, &fx, 5101, &m);
  fx = shroud;
  fx.push_back(mantle[0]);
  AttributeOrphans(kTno, &fx, 5110, &m);
  CHECK(fx[0].parent == "SPWI408" && fx[1].parent == "SPWI408");
  // a short effect a shield puts on again keeps its shield, whatever was cast since
  OrphanMap s;
  AttributeOrphans(kTno, &none, 100, &s);
  s.NoteCast("SPWI601", 0, 101, true);
  fx = {{0, "", 0, 60, true, false, 0x30, 166}};
  AttributeOrphans(kTno, &fx, 105, &s);
  CHECK(fx[0].parent == "SPWI601");
  s.NoteCast("SPWI211", 0, 150, true);
  fx = {{0, "", 0, 60, true, false, 0x38, 166}};
  AttributeOrphans(kTno, &fx, 165, &s);
  CHECK(fx[0].parent == "SPWI601");
}

TEST_CASE("tbc status: an aura's pulses stay the aura's, whatever is cast since") {
  // status_audit.lua, 2026-12-29: Prayer (op 130, 90 ticks, new every 75) gave the whole party the name of each later spell.
  constexpr int32_t kTno = 0x880088, kGrace = 0x8D008D;
  OrphanMap m;
  std::vector<StatusEffect> fx, none;
  AttributeOrphans(kTno, &none, 1000, &m, true);
  AttributeOrphans(kGrace, &none, 1000, &m, true);
  m.NoteCast("SPPR303", 0, 1001, true);
  fx = {{0, "", 0, 88, true, false, 0x10, 130}};
  AttributeOrphans(kTno, &fx, 1003, &m, true);
  CHECK(fx[0].parent == "SPPR303");
  m.NoteCast("SPWI102", 0, 1060, true);  // Armor on somebody else
  fx = {{0, "", 0, 87, true, false, 0x18, 130}, {0, "", 0, 7000, true, false, 0x20, 0}};
  AttributeOrphans(kTno, &fx, 1079, &m, true);
  CHECK(fx[0].parent == "SPPR303");
  CHECK(fx[1].parent == "SPWI102");  // Armor's own effect is Armor's
  fx = {{0, "", 0, 86, true, false, 0x30, 130}};
  AttributeOrphans(kGrace, &fx, 1080, &m, true);  // walked into the aura
  CHECK(fx[0].parent == "SPPR303");
  m.NoteCast("SPPR101", 0, 1085, true);  // Blessing: the same opcode, but 30 s of it
  fx = {{0, "", 0, 80, true, false, 0x30, 130}, {0, "", 0, 450, true, false, 0x38, 130}};
  AttributeOrphans(kGrace, &fx, 1086, &m, true);
  CHECK(fx[0].parent == "SPPR303" && fx[1].parent == "SPPR101");
}

TEST_CASE("tbc status: Globe's icon stays between its pulses in real time and goes when they stop") {
  constexpr int32_t kTno = 0x880088;
  OrphanMap m;
  std::vector<StatusEffect> fx, none;
  const auto icons = [&](std::vector<StatusEffect> now_on, int64_t now, bool hold = true) {
    AttributeOrphans(kTno, &now_on, now, &m, hold);
    const auto s = CollectStatus(kTno, now_on, now, 75, nullptr, 8);
    return s.empty() ? std::string("none") : s[0].parent + " r" + std::to_string(s[0].rounds);
  };
  CHECK(icons({}, 1000) == "none");
  m.NoteCast("SPWI602", 0, 1001, true);
  CHECK(icons({{0, "", 0, 44, true, false, 0x10, 102}}, 1003) == "SPWI602 r1");
  CHECK(icons({{0, "", 0, 7, true, false, 0x10, 102}}, 1040) == "SPWI602 r1");  // under a quarter round: was hidden
  CHECK(icons({}, 1050) == "SPWI602 r1");                                        // between two pulses
  CHECK(icons({{0, "", 0, 43, true, false, 0x18, 102}}, 1056) == "SPWI602 r1");
  m.NoteCast("SPWI601", 0, 1060, true);  // Antimagic Shell: the same opcode for 60 ticks, not one of Globe's pulses
  CHECK(icons({{0, "", 0, 59, true, false, 0x40, 102}}, 1062) != "none");
  CHECK(m.given[kTno].at(0x40).res == "SPWI601");
  m.held[kTno].erase("SPWI601");
  CHECK(icons({}, 1115) == "none");                                              // no more pulses
  CHECK(icons({{0, "", 0, 7, true, false, 0x20, 102}}, 1120, false) == "none");  // in a fight: the round clock's own
}

TEST_CASE("tbc status: pulses that carry their spell's name hold its icon too, a long spell's last second does not") {
  constexpr int32_t kTno = 0x880088;  // Globe in game: op 102, 45 ticks, the next 52 to 60 ticks after the last
  OrphanMap m;
  const auto icons = [&](std::vector<StatusEffect> fx, int64_t now) {
    AttributeOrphans(kTno, &fx, now, &m, true);
    const auto s = CollectStatus(kTno, fx, now, 75, nullptr, 8);
    return s.empty() ? std::string("none") : s[0].parent;
  };
  icons({}, 1000);
  CHECK(icons({{1, "SPWI602", 0, 43, true, false, 0x10, 102}}, 1002) == "SPWI602");
  CHECK(icons({{1, "SPWI602", 0, 13, true, false, 0x10, 102}}, 1032) == "SPWI602");
  CHECK(icons({}, 1052) == "SPWI602");
  CHECK(icons({{1, "SPWI602", 0, 44, true, false, 0x10, 102}}, 1053) == "SPWI602");  // the same address again
  CHECK(icons({}, 1105) == "SPWI602");
  CHECK(icons({}, 1113) == "none");  // walked out of it
  CHECK(icons({{1, "SPPR101", 0, 450, true, false, 0x20, 130}}, 2000) == "SPPR101");
  CHECK(icons({{1, "SPPR101", 0, 5, true, false, 0x20, 130}}, 2445) == "none");
}

TEST_CASE("tbc status: one more pulse of an aura takes no other spell's effects") {
  constexpr int32_t kFoe = 0x180018;  // in game: Howl's stun landed just after a pulse of Globe and showed as Globe
  OrphanMap m;
  std::vector<StatusEffect> fx;
  AttributeOrphans(kFoe, &fx, 1000, &m, true);
  fx = {{1, "SPWI602", 0, 44, true, false, 0x10, 102}};
  AttributeOrphans(kFoe, &fx, 1001, &m, true);
  m.NoteCast("SPWI603", 0x400, 1040, true);
  fx = {{1, "SPWI602", 0, 44, true, false, 0x18, 102}, {0, "", 0, 2967, true, false, 0x20, 45}};
  AttributeOrphans(kFoe, &fx, 1055, &m, true);
  CHECK(fx[1].parent == "SPWI603");
}

TEST_CASE("tbc status: parentless effects with no parented one beside them take the spell being cast") {
  // probe icons.lua: Halo of Lesser Revelation puts op9 + op0 on the foe, both parentless; Black-Barbed Shield an
  // op0 on its caster. The spell being cast (CGameSprite +0x47F8) is their parent.
  OrphanMap m;
  std::vector<StatusEffect> fx;
  AttributeOrphans(0x180018, &fx, 1000, &m);  // a look before
  m.NoteCast("SPPR105", 0x400, 1005);
  fx = {{0, "", 0, 6300, true, false, 0xA0, 9}, {0, "", 0, 6300, true, false, 0xA8, 0}};
  AttributeOrphans(0x180018, &fx, 1020, &m);
  CHECK(fx[0].parent == "SPPR105" && fx[1].parent == "SPPR105" && (fx[1].parent_flags & 0x400));
  auto icons = CollectStatus(0x180018, fx, 1020, 75, nullptr, 8);
  CHECK(icons.size() == 1 && icons[0].debuff && icons[0].rounds == 84);
  // long after the cast a new orphan is not guessed
  std::vector<StatusEffect> late{{0, "", 0, 900, true, false, 0xB0, 0}};
  AttributeOrphans(0x180018, &late, 1500, &m);
  CHECK(late[0].parent.empty());
}

TEST_CASE("tbc: a turn does not end before its spell has finished for this round") {
  using namespace pstf::tbc;
  SpellWaitIn in;
  CHECK(TurnWaitsForSpell(in) == SpellWait::None);  // nothing cast: ends at once
  // still in its casting animation, however long (Rune of Torment, speed 9): no 120-tick cut any more
  in.casting = true, in.cast_this_turn = true, in.since_action = 0, in.waited = 200;
  CHECK(TurnWaitsForSpell(in) == SpellWait::Casting);
  // the cast is over: a second for its projectile to appear
  in.casting = false, in.since_action = 10;
  CHECK(TurnWaitsForSpell(in) == SpellWait::Appearing);
  in.since_action = kSpellAppearTicks;
  CHECK(TurnWaitsForSpell(in) == SpellWait::None);
  // flying, then this round's pulse of a landed cloud, then an onset 100 ticks after landing, past 120 ticks waited
  in.flying = 1;
  CHECK(TurnWaitsForSpell(in) == SpellWait::Flying);
  in.flying = 0, in.lingering = 1, in.waited = 150;
  CHECK(TurnWaitsForSpell(in) == SpellWait::Pulsing);
  in.lingering = 0, in.onsets = 1, in.waited = 230;
  CHECK(TurnWaitsForSpell(in) == SpellWait::Landing);
  // a hung spell: 4 rounds after the end was asked, the turn ends anyway
  in.waited = kSpellHoldCapTicks;
  CHECK(kSpellHoldCapTicks == 300);
  CHECK(TurnWaitsForSpell(in) == SpellWait::Capped);
  // a melee swing has no projectile to wait for
  SpellWaitIn melee;
  melee.since_action = 3;
  CHECK(TurnWaitsForSpell(melee) == SpellWait::None);
}
TEST_CASE("tbc spells: the turn goes on for a moment after its spell is over ([tbc] spell_pause_ms)") {
  SettleClock c;
  c.Feed(true, true, SpellWait::Casting, 50);  // the cast runs
  CHECK(c.Left(2000) == 2000);
  c.Feed(true, false, SpellWait::Appearing, 500);  // nothing in the air yet: that time counts
  CHECK(c.Left(2000) == 1500);
  c.Feed(true, false, SpellWait::Flying, 50);  // something came: from the start again once it is over
  CHECK(c.Left(2000) == 2000);
  c.Feed(true, false, SpellWait::Landing, 50);
  CHECK(c.Left(2000) == 2000);
  SpellWaitIn in;
  in.cast_this_turn = true;
  int n = 0;
  for (; n < 100; ++n) {
    in.settle_ms = c.Left(2000);
    if (TurnWaitsForSpell(in) != SpellWait::Settling) break;
    c.Feed(true, false, SpellWait::None, 50);
  }
  CHECK(n == 40);  // 2 s
  CHECK(TurnWaitsForSpell(in) == SpellWait::None);
  CHECK(std::string(SpellWaitName(SpellWait::Settling)) == "settling" && std::string(SpellWaitName(SpellWait::Capped)) == "capped");
  c = {};
  c.Feed(true, false, SpellWait::None, 50);  // a cast with no casting time: its first tick starts the pause
  CHECK(c.Left(2000) == 2000 && c.Left(0) == 0);
  c.Feed(false, false, SpellWait::None, 50);  // the action came back (a cast that never happened): no pause
  CHECK(c.Left(2000) == 0);
  c = {};
  c.Feed(false, true, SpellWait::None, 50);  // a melee attack: none
  CHECK(c.Left(2000) == 0);
  in.settle_ms = 2000, in.flying = 1, in.waited = kSpellHoldCapTicks;  // a hung spell gets no pause on top
  CHECK(TurnWaitsForSpell(in) == SpellWait::Capped);
}

TEST_CASE("tbc spells: a cinematic spell that freezes the world holds the turn past the 4-round cap") {
  SpellWaitIn in;
  in.flying = 1;
  in.waited = kSpellHoldCapTicks;
  CHECK(TurnWaitsForSpell(in) == SpellWait::Capped);  // an ordinary projectile: cut at 4 rounds
  in.cinematic = true;  // Celestial Host owns the game freeze: stage 13 of ~25 at 300 ticks
  CHECK(TurnWaitsForSpell(in) == SpellWait::Flying);
  in.waited = kCinematicCapTicks;
  CHECK(TurnWaitsForSpell(in) == SpellWait::Capped);  // still a safety cap
  in.flying = 0, in.cinematic = false, in.waited = 951;  // it just ended: the landing hold is not a cap
  in.cast_this_turn = true, in.since_action = 900, in.since_flying = 0;
  CHECK(TurnWaitsForSpell(in) == SpellWait::Landing);
}

TEST_CASE("tbc spells: the turn holds a few ticks after the last projectile is gone (Deathbolt)") {
  SpellWaitIn in;
  in.cast_this_turn = true;
  in.since_action = 200;
  in.since_flying = 0;  // the bolt just went: its death effect is still on its way
  CHECK(TurnWaitsForSpell(in) == SpellWait::Landing);
  in.since_flying = kSpellLandTicks;
  CHECK(TurnWaitsForSpell(in) == SpellWait::None);
  in.cast_this_turn = false;  // a melee swing: nothing to hold
  in.since_flying = 0;
  CHECK(TurnWaitsForSpell(in) == SpellWait::None);
}


TEST_CASE("tbc status: an effect until destroyed (Armor, ~INT_MAX ticks) has an icon with no countdown") {
  using namespace pstf::tbc;
  // spell_follow on SPWI102: op 8 and op 0 with 2147483640 ticks; the icon read r-28633114 (int32 overflow)
  std::vector<StatusEffect> fx{{1, "SPWI102", 0, 2147483640, true, false, 0, 0},
                               {1, "SPPR101", 0, 450, true, false, 0, 130}};
  StatusSpans spans;
  const auto icons = CollectStatus(1, fx, 0, kRoundTicks5s, &spans, 8);
  CHECK(icons.size() == 2);
  CHECK(icons[0].parent == "SPPR101" && icons[0].rounds == 6);  // the one with an end first
  CHECK(icons[1].parent == "SPWI102" && icons[1].rounds == 0 && icons[1].share == 1.0);
}

TEST_CASE("tbc status: an attached visual does not hold the icon past the spell's own effects (Friends)") {
  using namespace pstf::tbc;
  // spell_follow SPWI114 at owner turn start 22: CHR (op 6) gone, its sparkle (an attached object) 105 ticks left
  StatusSpans spans;
  std::vector<StatusEffect> fx{{1, "SPWI114", 0, 30, true, false, 0, 6}, {1, "SPWI114", 0, 105, true, false, 0, -1}};
  auto icons = CollectStatus(1, fx, 0, kRoundTicks5s, &spans, 8);
  CHECK(icons.size() == 1 && icons[0].rounds == 1);  // the CHR's last round, not the sparkle's 2
  // the whole spell: the CHR over, the sparkle has two rounds to go: no icon (it showed r1, then r2)
  std::vector<StatusEffect> whole{{1, "SPWI114", 0, 1650, true, false, 0, 6}, {1, "SPWI114", 0, 1740, true, false, 0, -1}};
  CHECK(CollectStatus(2, whole, 0, kRoundTicks5s, &spans, 8).size() == 1);
  std::vector<StatusEffect> sparkle{{1, "SPWI114", 0, 90, true, false, 0, -1}};
  CHECK(CollectStatus(2, sparkle, 0, kRoundTicks5s, &spans, 8).empty());
  CHECK(CollectStatus(2, whole, 0, kRoundTicks5s, &spans, 8).size() == 1);  // cast again
  // a spell with only an attached object (Submerge the Will's shield) keeps its icon from it
  std::vector<StatusEffect> only{{1, "SPWI119", 0, 1080, true, false, 0, -1}};
  icons = CollectStatus(1, only, 0, kRoundTicks5s, &spans, 8);
  CHECK(icons.size() == 1 && icons[0].rounds == 15);
}

TEST_CASE("tbc status: a parentless effect at a reused address is a new effect (Black-Barbed Shield after Submerge)") {
  using namespace pstf::tbc;
  OrphanMap m;
  // Submerge the Will's AC: parentless, given SPWI119 while it was cast
  std::vector<StatusEffect> fx{{0, "", 0, 3000, true, false, 0xABC, 0}};
  AttributeOrphans(1, &fx, 0, &m);  // first look
  m.NoteCast("SPWI119", 0, 10);
  fx = {{0, "", 0, 3000, true, false, 0xABC, 0}, {0, "", 0, 2990, true, false, 0xDEF, 33}};
  AttributeOrphans(1, &fx, 10, &m);
  CHECK(fx[1].parent == "SPWI119");
  // the suite removes it; Black-Barbed Shield's AC (op 0, 450 ticks) lands at that freed address while it is cast
  m.NoteCast("SPWI203", 0, 500);
  fx = {{0, "", 0, 450, true, false, 0xDEF, 0}};
  AttributeOrphans(1, &fx, 500, &m);
  CHECK(fx[0].parent == "SPWI203");
  // a look later it keeps that parent (same opcode, time falling)
  fx = {{0, "", 0, 440, true, false, 0xDEF, 0}};
  AttributeOrphans(1, &fx, 1000, &m);
  CHECK(fx[0].parent == "SPWI203");
}

TEST_CASE("tbc status: an attached object's re-applied parentless effects do not shorten its icon (Antimagic Shell)") {
  using namespace pstf::tbc;
  // spell_follow SPWI601, end of the cast turn: 13 resistances of 60 ticks (engine-built, given the spell by
  // AttributeOrphans) and the shell object with 4500 ticks: r60, not r1
  StatusSpans spans;
  StatusEffect res{1, "SPWI601", 0, 60, true, false, 1, 0};
  res.orphan = true;
  std::vector<StatusEffect> fx{res, {1, "SPWI601", 0, 4500, true, false, 0, -1}};
  auto icons = CollectStatus(1, fx, 0, kRoundTicks5s, &spans, 8);
  CHECK(icons.size() == 1 && icons[0].rounds == 60);
  // engine-built effects alone (Power of One's strength) keep their own length
  std::vector<StatusEffect> alone{res};
  alone[0].left = 600;
  icons = CollectStatus(1, alone, 0, kRoundTicks5s, &spans, 8);
  CHECK(icons.size() == 1 && icons[0].rounds == 8);
}

TEST_CASE("hover card: level is the highest class level; subtitle is the class or the stance") {
  CHECK(HoverLevel(3, 9, 0) == 9);
  CHECK(HoverLevel(12, 0, 0) == 12);
  CHECK(std::string(HoverSubtitle(7, 2, true)) == "Fighter / Mage");
  CHECK(std::string(HoverSubtitle(3, 2, true)) == "Priest");
  CHECK(std::string(HoverSubtitle(99, 2, true)) == "Companion");
  CHECK(std::string(HoverSubtitle(2, 255, false)) == "Hostile");
  CHECK(std::string(HoverSubtitle(2, 128, false)) == "Neutral");
  CHECK(std::string(HoverSubtitle(2, 4, false)) == "Ally");
}

TEST_CASE("combat text menu: one Lua chunk, a menu per line, balanced braces") {
  const std::string m = BuildCombatTextMenu();
  CHECK(std::count(m.begin(), m.end(), '`') == 2);
  CHECK(std::count(m.begin(), m.end(), '{') == std::count(m.begin(), m.end(), '}'));
  CHECK(m.find("name 'PSTF_CT1'") != std::string::npos);
  CHECK(m.find("name 'PSTF_CT24'") != std::string::npos);
  CHECK(m.find("pstfCtGuard") != std::string::npos);
  // damage numbers in PTSERIF (VOLLKORN's old-style "1" reads as an I), measured in the same font
  CHECK(m.find("text font \"PTSERIF\"\n\t\ttext point 26") != std::string::npos);
  CHECK(m.find("text font \"VOLLKORN\"\n\t\ttext point 26") == std::string::npos);
  CHECK(m.find("PSTF_CT_NUMFONT = 'PTSERIF'") != std::string::npos);
  CHECK(m.find("pstfCtWidth(s.t[k], 26, PSTF_CT_NUMFONT)") != std::string::npos);
  const std::string h = BuildHudMenu();
  CHECK(h.find("pstfHovIN1") != std::string::npos);  // status names on the hover card
  CHECK(h.find("pstfHoverLv") != std::string::npos);
}

TEST_CASE("tbc script timers: one round of timer time per round") {
  // a 75-tick round, its own turn ran 45 ticks (3 s counted by CheckTimers): 30 ticks owed = 2 s
  TimerClock c;
  CHECK(c.Owe(75, 45) == 2 && c.debt == 0);
  CHECK(c.Owe(75, 68) == 0 && c.debt == 7);   // 7 ticks carried
  CHECK(c.Owe(75, 67) == 1 && c.debt == 0);   // 7 + 8 = 15 -> 1 s
  CHECK(c.Owe(75, 200) == 0 && c.debt == 0);  // a long turn owes nothing ...
  CHECK(c.Owe(75, 15) == 4 && c.debt == 0);   // ... but one that cast after 15 ticks and then stood frozen does
}

TEST_CASE("tbc economy: no nudge while a step's variable waits behind its Wait") {
  // S12 apprentice (3012APR2): Spell spent, then [Wait, IncrementGlobal]: the nudge's ClearAI would drop the step
  const uint16_t step[] = {63, 109};
  CHECK(QueueHoldsScriptState(step, 2));
  const uint16_t set[] = {63, 30};      // SetGlobal
  const uint16_t timer[] = {63, 115};   // SetGlobalTimer
  CHECK(QueueHoldsScriptState(set, 2) && QueueHoldsScriptState(timer, 2));
  const uint16_t chatter[] = {63, 369, 229};  // Wait; PlaySequence; FaceObject: nudged as before
  CHECK(!QueueHoldsScriptState(chatter, 3));
  CHECK(!QueueHoldsScriptState(nullptr, 0));
}

TEST_CASE("tbc stalemate: whole quiet rounds end the fight") {
  // S31: three party members and a Hive thug that cannot reach each other, 4 turns a round, HP 82 in all
  Stalemate s;
  bool end = false;
  for (uint32_t r = 1; r <= 3; ++r)
    for (int t = 0; t < 4; ++t) {
      CHECK(!end);
      s.Turn(false, false, false, 82, 4);
      end = s.Round(t == 3 ? r + 1 : r, 3);  // the last turn's end hands over to the next round
    }
  CHECK(end && s.quiet == 3);  // round 4 would start: three whole quiet rounds, the fight ends
  // a swing, a walk, a cast, an HP change or a join breaks the streak
  Stalemate b;
  b.Turn(false, false, false, 82, 4); b.Round(1, 2);
  b.Turn(false, false, false, 82, 4); b.Round(2, 2);
  CHECK(b.quiet == 1);
  b.Turn(false, false, false, 80, 4); b.Round(3, 2);  // a hit in round 2
  CHECK(b.quiet == 0);
  b.Turn(false, false, false, 80, 4); b.Round(4, 2);
  CHECK(b.quiet == 1);
  b.Turn(false, false, false, 80, 5); b.Round(5, 2);  // a join in round 4
  CHECK(b.quiet == 0);
  b.Turn(true, false, false, 80, 5); b.Round(6, 2);
  b.Turn(false, true, false, 80, 5); b.Round(7, 2);
  b.Turn(false, false, true, 80, 5); b.Round(8, 2);
  CHECK(b.quiet == 0);
  CHECK(!Stalemate{}.Round(9, 0));  // limit 0 = off
}

TEST_CASE("tbc stalemate: no new fight until a creature changed") {
  StaleHold h;
  CHECK(!h.Holds({{8, 2252, 2110, 16}}));  // no stalemate yet
  h.at = {{0x80008, 2252, 2110, 16}, {0x950095, 2132, 2150, 16}};
  CHECK(h.Holds({{0x80008, 2252, 2110, 16}, {0x950095, 2132, 2150, 16}}));
  CHECK(h.Holds({{0x80008, 2260, 2120, 16}, {0x950095, 2132, 2150, 16}}));   // a step on the spot
  CHECK(!h.Holds({{0x80008, 2252, 2110, 12}, {0x950095, 2132, 2150, 16}}));  // hurt
  CHECK(!h.Holds({{0x80008, 2300, 2110, 16}, {0x950095, 2132, 2150, 16}}));  // walked 48 px
  CHECK(!h.Holds({{0x80008, 2252, 2110, 16}, {0x40004, 2000, 2000, 30}}));   // someone new
}

TEST_CASE("tbc economy: a spent Spell gives its action back") {
  Economy e(31.0, 51, false);
  e.Feed(1, 0, false, 31);  // Spell starts: the action is taken
  CHECK(e.action_used);
  e.Refund();               // it ended without a cast
  CHECK(!e.action_used && !e.acting);
  const auto st = e.Feed(1, 0, false, 63);  // the Wait behind it is a lead Wait again, not the turn's end
  CHECK(!st.end_turn);
}

TEST_CASE("tbc economy: a flight still searching its path is not nudged at once") {
  Economy e(31.0, 51, false);
  bool nudge = false;
  for (int i = 0; i < 20; ++i) nudge = nudge || e.Feed(1, 0, false, 355).nudge;  // RunAwayFromNoLeaveArea, no step yet
  CHECK(!nudge);
  for (int i = 0; i < 15; ++i) nudge = nudge || e.Feed(1, 0, false, 355).nudge;  // still not moving at 30 ticks
  CHECK(nudge);
}

TEST_CASE("tbc economy: a cosmetic action still playing is not nudged at once") {
  Economy e(31.0, 51, false);
  bool nudge = false;
  for (int i = 0; i < 30; ++i) nudge = nudge || e.Feed(1, 0, false, 454).nudge;  // PlaySequence before its ForceSpell
  CHECK(!nudge);
  for (int i = 0; i < 20; ++i) nudge = nudge || e.Feed(1, 0, false, 454).nudge;
  CHECK(nudge);  // a sequence that never ends still gets the attack
}


// G12 / S122 (docs/TBC_COVERAGE_PLAN.md): every action the game's scripts and dialogues use has a decided class, and
// the table (tools/tbc_coverage.py economy) agrees with economy.h. Free actions never take the turn's action: an AI
// response "X; Attack(Player1)" attacks in the same turn, as in real time (X is instant there).
TEST_CASE("tbc economy table: every used action decided; free ones leave the attack its turn") {
  int n = 0, free_n = 0;
  for (const auto& r : kEconomyTable) {
    ++n;
    CHECK_MSG(r.cls != ActClass::Undecided, r.name);
    CHECK_MSG(ClassOf(r.id) == r.cls, r.name);  // stale table: re-run tools/tbc_coverage.py economy
    if (r.cls != ActClass::Free) continue;
    ++free_n;
    for (bool party : {false, true}) {
      Economy e(31, 51, party);
      auto st = e.Feed(1, 0, false, r.id);
      CHECK_MSG(!e.action_used && st.stop == Stop::None, r.name);
      st = e.Feed(1, 0, false, 3);  // then the Attack, in reach
      CHECK_MSG(e.action_used && e.acting && e.act_action == 3 && st.stop == Stop::None, r.name);
    }
  }
  CHECK(n == 164 && free_n == 128);
  // The ones that ARE the action: a later attack is refused.
  for (uint16_t id : {3, 8, 34, 134, 137, 413}) {
    Economy e(31, 51, false);
    e.Feed(1, 0, false, id);
    CHECK(e.action_used);
  }
  // Runs are walks (movement), RunningAttack is an attack, RandomFace is ambient idling (an AI is nudged).
  CHECK(ClassOf(395) == ActClass::Move && ClassOf(396) == ActClass::Move && ClassOf(460) == ActClass::Move);
  CHECK(ClassOf(400) == ActClass::Turn && IsWaitAction(415) && IsIdleAction(415));
  Economy r(31, 51, false);
  r.Feed(1, 8, true, 395);  // RunToPoint, 8 ft
  CHECK(!r.action_used && r.move_ft == 23.0);
  CHECK(ClassOf(9999) == ActClass::Undecided);
  // [tbc] instant_free=0: the classes before G12 (SinisterPoof takes the action, the Attack after it is refused).
  Economy off(31, 51, false);
  off.instant_free = false;
  off.Feed(1, 0, false, 444);
  CHECK(off.action_used && off.act_action == 444);
  off.Feed(1, 0, false, 0);
  CHECK(off.Feed(1, 0, false, 3).stop == Stop::NoAction);
}

// S123: a timed cosmetic after a walk does not end an AI's turn on the idle rule (Recoil; Attack attacked a turn late).
TEST_CASE("tbc economy: an AI playing a timed cosmetic is busy, for 2 s at most") {
  Economy e(31, 51, false);
  e.Feed(1, 1.1, true, 48);  // JumpToPoint next to its target: it did something
  e.Feed(1, 0, false, 0);
  for (int i = 0; i < 12; ++i) CHECK(!e.Feed(1, 0, false, 39).end_turn);  // Recoil playing
  e.Feed(1, 0, false, 3);
  CHECK(e.action_used && e.act_action == 3);
  Economy l(31, 51, false);
  l.Feed(1, 1.1, true, 48);
  bool ended = false;
  int t = 0;
  for (; t < 60 && !ended; ++t) ended = l.Feed(1, 0, false, 436).end_turn;  // PlaySequenceTimed(75,10)
  CHECK(ended && t > 30 && t <= 40);  // busy 30 ticks, then idle 8: the turn ends
  CHECK(IsTimedCosmetic(436) && !IsTimedCosmetic(48) && ClassOf(39) == ActClass::Free);
}

// S131: an equip (XEquipItem, as the equip suite and mods order it) is free like the inventory screen's: a party turn
// that equips and unequips an item keeps its action (every one of the 151 wearables spent it before).
TEST_CASE("tbc economy: equipping an item is not the turn's action") {
  for (uint16_t id : {uint16_t{11}, uint16_t{385}, uint16_t{169}}) CHECK_MSG(ClassOf(id) == ActClass::Free, "equip actions");
  Economy e(31, 51, true);
  for (int i = 0; i < 10; ++i) e.Feed(1, 0, false, 385);
  CHECK(!e.action_used);
  e.Feed(1, 0, false, 3);
  CHECK(e.action_used && e.act_action == 3);
}

// S53: an AI that ran out of feet, was stopped, and whose script queued its chase again (MoveToObject, no path: it
// cannot step) ends on the idle rule, not at the 188-tick cap (Starved Dog thugs stood 9 s each).
TEST_CASE("tbc economy: an AI out of feet re-queuing a chase ends its turn") {
  Economy e(31, 51, false);
  for (int i = 0; i < 6; ++i) e.Feed(1, 5.0, true, 23);  // walks 30 of its 31 ft on a MoveToPoint
  CHECK(e.Feed(1, 1.5, true, 23).stop == Stop::OutOfMove);
  int t = 0;
  bool ended = false;
  for (; t < 200 && !ended; ++t) ended = e.Feed(1, 0, false, 22).end_turn;  // MoveToObject, no path
  CHECK(ended && t <= Economy::kIdleTicks + 1);
  Economy off(31, 51, false);
  off.stranded_end = false;
  for (int i = 0; i < 7; ++i) off.Feed(1, 5.0, true, 23);
  t = 0, ended = false;
  for (; t < 200 && !ended; ++t) ended = off.Feed(1, 0, false, 22).end_turn;
  CHECK(ended && t > 150);  // the cap (3 rounds + think + nudge)
  Economy w(31, 51, false);  // feet left: a path search in progress is still busy
  w.Feed(1, 2.0, true, 23);
  for (int i = 0; i < 12; ++i) CHECK(!w.Feed(1, 0, false, 22).end_turn);
}

// S58: a neutral pulled into a fight whose script picks nothing is not ordered to attack ([tbc] neutral_stands).
TEST_CASE("tbc census: no nudge for a neutral that chose nothing") {
  CHECK(!NudgeAllowed(128, true) && !NudgeAllowed(31, true) && !NudgeAllowed(199, true));
  CHECK(NudgeAllowed(255, true) && NudgeAllowed(200, true) && NudgeAllowed(4, true) && NudgeAllowed(30, true));
  CHECK(NudgeAllowed(128, false));
}

// Switching to real time mid-fight: idle foes get the nudge's attack, busy ones keep their own action.
TEST_CASE("tbc census: hand-back to real time orders only the idle") {
  CHECK(HandBackFor(true, true, false, false, true) == HandBack::Order);
  CHECK(HandBackFor(true, false, false, false, true) == HandBack::Busy);   // its own Attack/Spell goes on
  CHECK(HandBackFor(true, true, true, false, true) == HandBack::Busy);     // walking somewhere
  CHECK(HandBackFor(false, true, false, false, true) == HandBack::Dead);
  CHECK(HandBackFor(true, true, false, true, true) == HandBack::EngineDriven);  // panicked: the engine moves it
  CHECK(HandBackFor(true, true, false, false, false) == HandBack::Neutral);
  CHECK(std::string(HandBackName(HandBack::Busy)) == "busy with its own action");
}

// A potion drunk on the inventory screen: the drinker's turn and action, or refused; outside a fight it is free.
TEST_CASE("tbc economy: inventory potions are the turn's action") {
  CHECK(InventoryUse(true, true, true, true, false) == InvUse::Spend);
  CHECK(InventoryUse(true, true, true, true, true) == InvUse::NoAction);
  CHECK(InventoryUse(true, true, true, false, false) == InvUse::NotTurn);  // another party member's turn, or a foe's
  CHECK(InventoryUse(true, false, true, false, false) == InvUse::Free);   // no fight
  CHECK(InventoryUse(true, true, false, false, false) == InvUse::Free);   // the drinker is not in the fight
  CHECK(InventoryUse(false, true, true, false, true) == InvUse::Free);    // [tbc] inventory_items=0
  Economy e(31, 51, true);
  e.SpendItem();
  CHECK(e.action_used && e.act_action == 34 && !e.acting);
  // the next order wants an action: refused, the walk is still free
  CHECK(e.Feed(1, 0, false, 3).stop == Stop::NoAction);
}

// S142: the nudge does not send a hostile after a party member it cannot see ([tbc] nudge_sees).
TEST_CASE("tbc census: the nudge skips invisible party members unless the AI sees invisible") {
  CHECK(NudgeTargetSeen(0, 0, 0, true) && NudgeTargetSeen(0x8, 0, 0, true));
  CHECK(!NudgeTargetSeen(0x10, 0, 0, true) && !NudgeTargetSeen(0x400000, 0, 0, true) && !NudgeTargetSeen(0x400010, 0, 0, true));
  CHECK(NudgeTargetSeen(0x10, 1, 0, true) && NudgeTargetSeen(0x400000, 0, 1, true));
  CHECK(NudgeTargetSeen(0x10, 0, 0, false) && NudgeTargetSeen(-1, 0, 0, true));
}

// Phase 0 (coverage plan): trigger region geometry for the TRAP log and PSTF_RegionEnter.
TEST_CASE("tbc regions: point in polygon, box bounds, a point inside to walk to") {
  const std::vector<RegionPt> tri = {{0, 0}, {100, 0}, {0, 100}};
  CHECK(PointInPoly(tri, 10, 10) && !PointInPoly(tri, 80, 80) && !PointInPoly(tri, -1, 5));
  CHECK(InRegion(tri, 0, 0, 101, 101, 10, 10) && !InRegion(tri, 0, 0, 101, 101, 80, 80));
  CHECK(!InRegion({}, 0, 0, 10, 10, 10, 5) && InRegion({}, 0, 0, 10, 10, 9, 9));  // r/b exclusive, no polygon = box
  const RegionPt c = InsidePoint(tri, 0, 0, 101, 101);  // centre 50,50 is on the hypotenuse's far side
  CHECK(c.x >= 0 && PointInPoly(tri, c.x, c.y));
  const std::vector<RegionPt> sq = {{10, 10}, {30, 10}, {30, 30}, {10, 30}};
  const RegionPt m = InsidePoint(sq, 10, 10, 31, 31);
  CHECK(m.x == 20 && m.y == 20);
  CHECK(InsidePoint({{0, 0}, {5, 0}}, 0, 0, 6, 1).x == 3);  // degenerate (2 points) = the box: its centre
  CHECK(std::string(RegionKindName(0)) == "trap" && std::string(RegionKindName(2)) == "travel");
}

TEST_CASE("tbc: hotbar slots sit on black (items and weapons as the spell icons' own squares)") {
  CHECK(std::string(pstf::tbc::kBarSlotFill) == "\t\tfill 0 0 0 255\n");
}

TEST_CASE("tbc clock: a pause takes a tick back, only a load takes many") {
  CHECK(!ClockSaysLoaded(1625228, 1625227));  // tbc_bar2: right-click on a spell in a fight
  CHECK(!ClockSaysLoaded(100, 100));
  CHECK(!ClockSaysLoaded(100, 101));
  CHECK(!ClockSaysLoaded(100, 92));
  CHECK(ClockSaysLoaded(100, 91));
  CHECK(!ClockSaysLoaded(1156079, 1156050, true));  // a guest: the host set its clock (test_turns.ps1 T3)
  CHECK(ClockSaysLoaded(1156289, 1155834));  // S177: the Hive save loaded in round 2
  // the clocks held for a fight follow the world clock, a menu screen's ticks too
  CHECK(HeldClockStep(1157602, 1157603) == 1);
  CHECK(HeldClockStep(1157603, 1157603) == 0);
  CHECK(HeldClockStep(1157603, 1157602) == -1);      // one menu to the next
  CHECK(HeldClockStep(1157668, 1157653) == 0);       // a game was loaded
  CHECK(HeldClockStep(1156079, 1156050, true) == -29);  // a guest's clock set by the host
  CHECK(HeldClockStep(1000, 1999) == 999);
  CHECK(HeldClockStep(1000, 5500) == 0);             // an hour at once
}

#include "modules/tbc/missile_volley.h"
TEST_CASE("tbc missiles: an AI throws every one, a moment apart") {
  CHECK(MissileSpell("SPWI207") == 2207);
  CHECK(MissileSpell("SPWI405") == 2405);
  CHECK(MissileSpell("SPWI410") == 2410);
  CHECK(MissileSpell("SPWI113") == 0);  // Missile of Patience hovers: another rule
  CHECK(MissileSpell("") == 0);
  // Hezobol, level 10: five knives, four of them ours.
  Volley v;
  CHECK(v.Step(4, true, true, 1) == VolleyStep::None);  // no spell seen yet
  v.Start(2207, 7);
  int left = 4;
  uint32_t ticks = 0;
  while (left > 0 && ticks < 1000) {
    ++ticks;
    const VolleyStep s = v.Step(left, true, true, 1);
    CHECK(s == (ticks % kVolleyGapTicks ? VolleyStep::Wait : VolleyStep::Throw));
    if (s == VolleyStep::Throw) v.Thrown(7), --left;
  }
  CHECK(v.thrown == 4);
  CHECK(ticks == 4 * kVolleyGapTicks);
  CHECK(v.Step(0, true, true, 1) == VolleyStep::None);
  // Nobody left to hit: only once the next one is due. A caster that can't act loses them at once.
  Volley n;
  n.Start(2405, 7);
  CHECK(n.Step(1, true, false, 1) == VolleyStep::Wait);
  CHECK(n.Step(1, true, false, kVolleyGapTicks) == VolleyStep::Drop);
  n.Start(2405, 7);
  CHECK(n.Step(1, false, true, 1) == VolleyStep::Drop);
}

// Globe of Invulnerability at level 20: 1500 ticks = its caster's cast turn and 19 more, gone at the 21st turn start.
TEST_CASE("tbc: Globe of Invulnerability stands for caster rounds") {
  GlobeRounds g;
  CHECK(g.Fresh(7, 1499));  // seen a tick late
  CHECK(!g.Fresh(7, 900));
  CHECK(g.Left(7) == 1499);
  int turns = 1;
  while (g.CasterTurn(7) > 0) ++turns;
  CHECK(turns == 20);
  CHECK(g.Left(7) == 0);
  CHECK(g.Left(8) == 0);
}

// Conflagration's flames, a shield cast on a friend: landed on another's turn, the first turn start takes nothing off.
TEST_CASE("tbc: attached spell objects cover their owner's first turn (D1)") {
  AttachedGrace a;
  a.See(1, {0x10}, false);  // had it before
  const auto fresh = a.See(1, {0x10, 0x20}, true);
  CHECK(fresh.size() == size_t{1});
  CHECK(a.See(1, {0x10, 0x20}, true).empty());
  CHECK(!a.TakeFirstTurn(0x10));
  CHECK(a.TakeFirstTurn(0x20));
  CHECK(!a.TakeFirstTurn(0x20));  // once
  a.See(1, {}, true);
  CHECK(a.See(1, {0x20}, true).size() == size_t{1});  // the same address, a new object
  a.See(2, {0x30}, false);  // its own turn: counts from the cast turn on
  CHECK(!a.TakeFirstTurn(0x30));
}

TEST_CASE("tbc: the Shroud's picture counts its caster's rounds") {
  int32_t c = 255;                                          // Shroud of Shadows, level 4, as its cast turn ends
  for (int i = 0; i < 200; ++i) c = CountAfterShift(c, 1) - 1;  // others' turns: the engine takes one, the clock gives it back
  CHECK(c == 255);
  int turns = 0;
  while (c > 1) c = CountAfterShift(c, -75), ++turns;
  CHECK(turns == 4);  // with its armour class (30 ticks left at the 3rd turn start)
  CHECK(CountAfterShift(1, 1) == 1);  // closing: runs out
  CHECK(CountAfterShift(0, 1) == 0);
}

TEST_CASE("tbc: a leftover tick is no round on an icon") {
  CHECK(RoundsShown(1651, 75) == 22);  // Power Word, Blind: 110 s and a tick
  CHECK(RoundsShown(1650, 75) == 22);
  CHECK(RoundsShown(1654, 75) == 23);
  CHECK(RoundsShown(75, 75) == 1);
  CHECK(RoundsShown(2, 75) == 1);
  CHECK(RoundsShown(0, 75) == 0);
}

TEST_CASE("tbc: 20 s of poison pulse four times, on its owner or on a foe (D6)") {
  for (const bool extra : {false, true}) {  // extra: a foe's hit, D1's first turn takes nothing off
    int32_t left = 300;
    int pulses = 0;
    for (int turn = 1; left > 0; ++turn) {
      if (!(extra && turn == 1)) left -= 75;
      if (!PeriodicEndsUnpulsed(extra, left)) ++pulses;
    }
    CHECK(pulses == 4);
  }
  CHECK(IsPeriodicOpcode(25));
  CHECK(!IsPeriodicOpcode(45));
}

TEST_CASE("tbc: the spell that draws a bystander into the fight covers its first turn (D1)") {
  CHECK(LandedWithTheJoin(1000, 1004));
  CHECK(LandedWithTheJoin(1000, 1075));
  CHECK(LandedWithTheJoin(1000, 1086));  // Howl of Pandemonium: its victim joined once the caster was done
  CHECK(LandedWithTheJoin(1001, 1000));  // a delayed effect at its own tick
  CHECK(!LandedWithTheJoin(1000, 1151));  // an old curse it walked in with
  CHECK(!LandedWithTheJoin(1000, 900));
  CHECK(TimeGivenBack(4170 - 86, 86, false) == 86);  // 56 rounds: one of them was gone
  CHECK(TimeGivenBack(450 - 4, 4, false) == 0);      // still six rounds
  CHECK(TimeGivenBack(300 - 86, 86, true) == 0);     // a poison dealt that time already
  CHECK(TimeGivenBack(0, 86, false) == 0);
}
