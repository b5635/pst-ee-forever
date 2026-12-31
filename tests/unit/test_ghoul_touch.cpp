// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for [gameplay] ghoul_paralysis (src/modules/gameplay/ghoul_touch.h): who paralyzes whom, how often, how long.
#include "mini_test.h"
#include "modules/gameplay/ghoul_touch.h"
#include "modules/tbc/conditions.h"
#include "modules/tbc/round_rules.h"

using namespace pstf::gameplay;

namespace {
Touch GhoulHitsHuman() {
  Touch t;
  t.race = 27, t.anim = 0xF01A, t.victim_general = 1, t.victim_alive = true;
  return t;
}
}  // namespace

TEST_CASE("ghoul touch: a ghoul is the race or the body, not the stone golem in its shape") {
  CHECK(IsGhoul(27, 0xF01A) && IsGhoul(27, -1));
  CHECK(IsGhoul(0, 0xF019) && IsGhoul(0, 0xF01A) && IsGhoul(0, 0xF01C));  // female, male, Acaste
  CHECK(!IsGhoul(0, 0xF01B));   // Ghoul Male Stone Golem
  CHECK(!IsGhoul(56, 0xF03C));  // skeleton
  CHECK(!IsGhoul(1, 0xF061));   // the Nameless One
  CHECK(!IsGhoul(-1, -1));      // gone
  CHECK(!IsGhoul(0, 0xE01A));   // another animation family with the same low byte
}

TEST_CASE("ghoul touch: the living can be paralyzed, not the undead, the dead or by the party's own ghoul") {
  CHECK(CanParalyze(GhoulHitsHuman()));
  Touch t = GhoulHitsHuman();
  t.victim_general = 4;
  CHECK(!CanParalyze(t));
  t = GhoulHitsHuman(), t.victim_alive = false;  // that very hit killed it
  CHECK(!CanParalyze(t));
  t = GhoulHitsHuman(), t.attacker_party = true;
  CHECK(!CanParalyze(t));
  t = GhoulHitsHuman(), t.race = 56, t.anim = 0xF03C;
  CHECK(!CanParalyze(t));
  CHECK(!CanParalyze(Touch{}));
}

TEST_CASE("ghoul touch: 25 of 100 hits ask for the save") {
  int n = 0;
  for (int d = 1; d <= 100; ++d) n += AsksForSave(d, kGhoulChance);
  CHECK(n == 25);
  CHECK(!AsksForSave(1, 0) && AsksForSave(100, 100));
}

TEST_CASE("ghoul touch: a hold with a save vs death that the rest of the mod knows as Paralyzed") {
  CHECK(kSaveVsDeath == 4);  // feature block bits: 1 spell, 2 breath, 4 death
  CHECK(pstf::tbc::IsParalysisOpcode(kOpParalyze));
}

TEST_CASE("ghoul touch: 5 s are 1 lost turn on the round clock, and 5 s in real time") {
  CHECK(kParalyzeSeconds == 5);
  // each of the victim's turn starts takes a round off, then the turn is lost if the hold is still there; the first start
  // takes nothing off a hold that landed in somebody else's turn (the ghoul's)
  int left = static_cast<int>(kParalyzeSeconds) * 15, lost = 0;
  bool grace = pstf::tbc::EffectCoversFirstTurn(true, 4096, left, pstf::tbc::IsPresentationOpcode(kOpParalyze));
  for (int turn = 0; turn < 20; ++turn) {
    if (!grace) left -= pstf::tbc::kRoundTicks5s;
    grace = false;
    if (left <= 0) break;
    ++lost;
  }
  CHECK(lost == 1);
}
