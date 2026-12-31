// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for Turn Undead (src/modules/tbc/turn_undead.h): who has it, the 2nd Edition table, whom an attempt reaches, its cost.
#include "mini_test.h"
#include "core/net_msg.h"
#include "modules/chargen/chargen_cre.h"
#include "modules/sound/cast_chant.h"
#include "modules/tbc/turn_control.h"
#include "modules/tbc/turn_sync.h"
#include "modules/tbc/turn_undead.h"

using namespace pstf::tbc;

TEST_CASE("turn undead: priests from the character maker, not Fall-from-Grace") {
  const auto may = [](uint8_t cls, const char* script) { return MayTurnUndead(cls, pstf::sound::MadeCharacter(script)); };
  CHECK(may(3, "PFCG_0012AB34"));
  CHECK(!may(3, "Grace") && !may(3, "GraceF"));  // CLASS.IDS CLERIC too
  CHECK(!may(3, "") && !may(3, "None"));
  for (const auto c : {pstf::chargen::Class::Fighter, pstf::chargen::Class::Thief, pstf::chargen::Class::Mage})
    CHECK(!may(pstf::chargen::FactsOf(c).ids, "PFCG_0012AB34"));
  CHECK(may(pstf::chargen::FactsOf(pstf::chargen::Class::Priest).ids, "PFCG_0012AB34"));
}

TEST_CASE("turn undead: the table, every row and column") {
  constexpr int T = kTurnSure, D = kTurnDestroys, M = kTurnDestroysMore, N = kTurnNever;
  const int levels[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 14};  // the priest's, one of each column
  struct Row {
    int undead, needs[12];
  };
  const Row rows[] = {{1, {10, 7, 4, T, T, D, D, M, M, M, M, M}},   {2, {16, 13, 10, 7, 4, T, T, D, D, M, M, M}},
                      {3, {19, 16, 13, 10, 7, 4, T, T, D, D, M, M}}, {4, {19, 16, 13, 10, 7, 4, T, T, D, D, M, M}},
                      {5, {20, 19, 16, 13, 10, 7, 4, T, T, D, D, M}}, {6, {N, N, 20, 19, 16, 13, 10, 7, 4, T, T, D}},
                      {7, {N, N, N, 20, 19, 16, 13, 10, 7, 4, T, T}}, {8, {N, N, N, N, 20, 19, 16, 13, 10, 7, 4, T}},
                      {9, {N, N, N, N, N, 20, 19, 16, 13, 10, 7, 4}}, {10, {N, N, N, N, N, N, 20, 19, 16, 13, 10, 7}},
                      {11, {N, N, N, N, N, N, N, 20, 19, 16, 13, 10}}};
  for (const Row& r : rows)
    for (int i = 0; i < 12; ++i) CHECK(TurnNeeds(levels[i], r.undead) == r.needs[i]);
  CHECK(TurnNeeds(11, 11) == TurnNeeds(10, 11) && TurnNeeds(13, 11) == TurnNeeds(12, 11) && TurnNeeds(30, 11) == TurnNeeds(14, 11));
  CHECK(TurnNeeds(9, 25) == TurnNeeds(9, 11) && TurnNeeds(1, 0) == 10 && TurnNeeds(0, 1) == 10);
}

TEST_CASE("turn undead: one d20 for all, 2d6 of them, the weakest and nearest first") {
  // a priest of level 3: 4 against level 1, 10 against 2, 13 against 3
  const std::vector<UndeadSeen> seen{{30, 3, 5}, {10, 1, 20}, {20, 2, 9}, {11, 1, 8}};
  const auto a = TurnThem(3, seen, 10, 12, 0);
  CHECK(a.size() == 4 && a[0].id == 11 && a[1].id == 10 && a[2].id == 20 && a[3].id == 30);
  CHECK(a[0].fate == TurnFate::Turned && a[1].fate == TurnFate::Turned && a[2].fate == TurnFate::Turned && a[3].fate == TurnFate::Stands);
  const auto b = TurnThem(3, seen, 3, 12, 8);
  for (const auto& t : b) CHECK(t.fate == TurnFate::Stands);
  const auto c = TurnThem(3, seen, 20, 2, 8);  // only two: the 2d4 more are for D* alone
  CHECK(c[0].fate == TurnFate::Turned && c[1].fate == TurnFate::Turned && c[2].fate == TurnFate::Stands && c[3].fate == TurnFate::Stands);
  const auto d = TurnThem(8, {{1, 1, 1}, {2, 1, 2}, {3, 1, 3}, {4, 2, 1}, {5, 9, 1}}, 1, 2, 2);
  CHECK(d[0].fate == TurnFate::Destroyed && d[1].fate == TurnFate::Destroyed);  // D*: the 2d4
  CHECK(d[2].fate == TurnFate::Destroyed && d[3].fate == TurnFate::Destroyed);  // D* and D: the 2d6
  CHECK(d[4].fate == TurnFate::Stands);
  CHECK(TurnThem(1, {{1, 11, 1}}, 20, 12, 8)[0].fate == TurnFate::Stands);  // far beyond the priest
}

TEST_CASE("turn undead: an evil priest controls what a good one destroys") {
  // ALIGNMEN.IDS as CGameSprite::TryToTurn asks (0x13, 0x23, 0x33), and every alignment the character maker gives
  for (int i = 0; i < 9; ++i) CHECK(EvilAlignment(pstf::chargen::kAlignments[i]) == (i >= 6));
  CHECK(EvilAlignment(0x13) && EvilAlignment(0x23) && EvilAlignment(0x33) && !EvilAlignment(0) && !EvilAlignment(-1));
  const std::vector<UndeadSeen> seen{{1, 1, 1}, {2, 3, 1}, {3, 5, 1}, {4, 11, 1}};  // level 8: D*, T, 4, 20
  const auto good = TurnThem(8, seen, 10, 12, 8, false), evil = TurnThem(8, seen, 10, 12, 8, true);
  CHECK(good[0].fate == TurnFate::Destroyed && evil[0].fate == TurnFate::Controlled);
  for (int i : {1, 2}) CHECK(good[i].fate == TurnFate::Turned && evil[i].fate == TurnFate::Turned);  // the others run from both
  CHECK(good[3].fate == TurnFate::Stands && evil[3].fate == TurnFate::Stands);
  CHECK(kControlSeconds == 60);  // TryToTurn's opcode 241
}

TEST_CASE("turn undead: needs the action and spends it, also when it fails; free with nobody in reach") {
  Economy e(31.0, 51, true);
  Stance s;
  s.act = WeaponAct::Cleave;
  CHECK(!ApplyTurnUndead(&e, &s, false, 3) && !ApplyTurnUndead(&e, &s, true, 0) && !e.action_used);
  CHECK(ApplyTurnUndead(&e, &s, true, 1));
  CHECK(e.action_used && e.move_ft == 31.0 && !s.Armed());  // the movement stays, a weapon action picked before is off
  CHECK(!ApplyTurnUndead(&e, &s, true, 1));   // one action
  CHECK(!CanRun(e) && !CanBlock(e, s, true, 1));
  Economy busy(31.0, 51, true);
  busy.acting = true;
  CHECK(!CanTurnUndead(busy, s, true, 1));
  Economy ran(31.0, 51, true);
  Stance r;
  CHECK(ApplyRun(&ran, &r) && !CanTurnUndead(ran, r, true, 1));
  Economy f(31.0, 51, true);
  Stance prone;
  prone.prone = true;
  CHECK(!CanTurnUndead(f, prone, true, 1));
  // it is over at once, as Block is ([tbc] attack_ends_turn)
  e.since_act = kAfterAttackTicks;
  CHECK(ActionOver(true, e, Control::Player, Hold::None, false, false));
  CHECK(IsOwnAction(kBlockAction) && IsOwnAction(kTurnUndeadAction) && !IsOwnAction(3) && kBlockAction != kTurnUndeadAction);
}

TEST_CASE("turn undead: to the PC that runs the undead creature") {
  const pstf::net::NetId u{1, 77}, p{2, 5};
  NetPair o;
  const std::string bytes = NetPair{u, p, static_cast<uint32_t>(TurnFate::Destroyed)}.Pack(NetMsg::TurnUndead);
  NetReader r(bytes);
  CHECK(r.type == NetMsg::TurnUndead && o.Read(r) && o.a == u && o.b == p && o.arg == 2);
  NetPair c;
  const std::string control = NetPair{u, p, static_cast<uint32_t>(TurnFate::Controlled)}.Pack(NetMsg::TurnUndead);
  NetReader q(control);
  CHECK(c.Read(q) && c.arg == 3);
  CHECK(NetSoundName("ACT_06") && !NetSoundName("ACT_07"));  // its sound
}

TEST_CASE("turn undead: its light runs out to the edge of the reach, warm, and is gone in time") {
  std::vector<Glow> g;
  TurnUndeadFx(7, 0, 500, 400, &g);
  TurnUndeadFx(7, kTurnFxMs, 500, 400, &g);
  CHECK(g.empty() && kTurnFxMs < 2000);  // DrawManeuverFx drops effects after 2 s
  double far = 0;
  for (double ms = 20; ms < kTurnFxMs; ms += 20) {
    g.clear();
    TurnUndeadFx(7, ms, 500, 400, &g);
    CHECK(!g.empty());
    for (const Glow& q : g) {
      CHECK(WarmColour(q.bgr) && q.alpha > 0 && q.alpha <= 1);
      far = std::max(far, FeetBetween(500, 400, static_cast<int>(q.x1), static_cast<int>(q.y1)));
    }
  }
  CHECK(far > kTurnFeet - 1.5 && far <= kTurnFeet + 0.5);
}
