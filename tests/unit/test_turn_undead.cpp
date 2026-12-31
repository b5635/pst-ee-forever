// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for Turn Undead (src/modules/tbc/turn_undead.h): who has it, the engine's rule, its cost.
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

TEST_CASE("turn undead: what CGameSprite::TryToTurn makes of its roll") {
  using F = TurnFate;
  // priest's level, undead's level, what each roll 0..3 does
  struct Row {
    int priest, undead;
    F fate[4];
  };
  const Row rows[] = {{1, 1, {F::Turned, F::Stands, F::Stands, F::Stands}},
                      {3, 1, {F::Turned, F::Turned, F::Turned, F::Stands}},
                      {3, 3, {F::Turned, F::Stands, F::Stands, F::Stands}},
                      {3, 4, {F::Stands, F::Stands, F::Stands, F::Stands}},
                      {5, 1, {F::Turned, F::Turned, F::Turned, F::Turned}},
                      {6, 1, {F::Destroyed, F::Turned, F::Turned, F::Turned}},
                      {8, 1, {F::Destroyed, F::Destroyed, F::Destroyed, F::Turned}},
                      {9, 1, {F::Destroyed, F::Destroyed, F::Destroyed, F::Destroyed}}};
  for (const Row& r : rows)
    for (int i = 0; i < 4; ++i) {
      CHECK(FateOf(r.priest, r.undead, i, false) == r.fate[i]);
      CHECK(FateOf(r.priest, r.undead, i, true) == (r.fate[i] == F::Destroyed ? F::Controlled : r.fate[i]));
    }
  CHECK(TurnRollOf(0) == 0 && TurnRollOf(0x1FFF) == 0 && TurnRollOf(0x2000) == 1 && TurnRollOf(0x7FFF) == 3 && TurnRollOf(0x12345678) == 2);
  for (int i = 0; i < 4; ++i) CHECK(TurnRollOf(i << 13) == i);  // a test's forced roll
  CHECK(CanBeTurned(3, 3) && !CanBeTurned(3, 4));  // the rings under the button's hover
}

TEST_CASE("turn undead: evil as the engine asks") {
  // ALIGNMEN.IDS as CGameSprite::TryToTurn asks (0x13, 0x23, 0x33), and every alignment the character maker gives
  for (int i = 0; i < 9; ++i) CHECK(EvilAlignment(pstf::chargen::kAlignments[i]) == (i >= 6));
  CHECK(EvilAlignment(0x13) && EvilAlignment(0x23) && EvilAlignment(0x33) && !EvilAlignment(0) && !EvilAlignment(-1));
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
  const std::string bytes = NetPair{u, p, PackTurn(TurnFate::Destroyed, 9)}.Pack(NetMsg::TurnUndead);
  NetReader r(bytes);
  CHECK(r.type == NetMsg::TurnUndead && o.Read(r) && o.a == u && o.b == p && FateIn(o.arg) == TurnFate::Destroyed && RoundsIn(o.arg) == 9);
  NetPair c;
  const std::string control = NetPair{u, p, PackTurn(TurnFate::Controlled, 200)}.Pack(NetMsg::TurnUndead);
  NetReader q(control);
  CHECK(c.Read(q) && FateIn(c.arg) == TurnFate::Controlled && RoundsIn(c.arg) == 63);
  CHECK(FateIn(0) == TurnFate::Stands && RoundsIn(1) == 1);
  CHECK(NetSoundName("ACT_06") && !NetSoundName("ACT_07"));  // its sound
}

TEST_CASE("turn undead: its light runs out to the edge of the reach, warm, and is gone in time") {
  std::vector<Glow> g;
  TurnUndeadFx(7, 0, 500, 400, 14, &g);
  TurnUndeadFx(7, kTurnFxMs, 500, 400, 14, &g);
  CHECK(g.empty() && kTurnFxMs < 2000);  // DrawManeuverFx drops effects after 2 s
  double far = 0;
  for (double ms = 20; ms < kTurnFxMs; ms += 20) {
    g.clear();
    TurnUndeadFx(7, ms, 500, 400, 14, &g);
    CHECK(!g.empty());
    for (const Glow& q : g) {
      CHECK(WarmColour(q.bgr) && q.alpha > 0 && q.alpha <= 1);
      far = std::max(far, FeetBetween(500, 400, static_cast<int>(q.x1), static_cast<int>(q.y1)));
    }
  }
  CHECK(far > 14 - 1.5 && far <= 14 + 0.5);
}
