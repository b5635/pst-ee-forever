// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for [gameplay] rogue_stealth (src/modules/gameplay/rogue_stealth.h): who hides, and at which moment.
#include <string>

#include "mini_test.h"
#include "modules/gameplay/rogue_stealth.h"
#include "modules/tbc/round_rules.h"
#include "modules/tbc/save_banner.h"

using namespace pstf::gameplay;

namespace {
Sneak Annah() {
  Sneak s;
  s.cls = 9, s.alive = s.here = s.able = true;
  return s;
}
FightWatch::Now At(int battle, bool turn_based = false, bool running = false, bool new_world = false) {
  FightWatch::Now n;
  n.battle = battle, n.turn_based = turn_based, n.running = running, n.new_world = new_world;
  return n;
}
}  // namespace

TEST_CASE("rogue stealth: everyone with a thief class, nobody else") {
  for (int cls = 1; cls <= 21; ++cls)
    CHECK_MSG(IsRogue(cls) == (cls == 4 || cls == 9 || cls == 10 || cls == 13 || cls == 15), std::to_string(cls).c_str());
  CHECK(!IsRogue(255) && !IsRogue(-1));
}

TEST_CASE("rogue stealth: not when dead, away, helpless or hidden already") {
  CHECK(WhyNotHide(Annah()) == nullptr);
  Sneak s = Annah();
  s.cls = 2;
  CHECK(WhyNotHide(s) != nullptr && !*WhyNotHide(s));
  s = Annah(), s.alive = false;
  CHECK(WhyNotHide(s) == std::string("dead"));
  s = Annah(), s.here = false;
  CHECK(WhyNotHide(s) == std::string("in another area"));
  s = Annah(), s.able = false;
  CHECK(WhyNotHide(s) == std::string("can't act"));
  for (uint32_t state : {0x10u, 0x400000u}) {
    s = Annah(), s.state = state;
    CHECK(WhyNotHide(s) == std::string("hidden already"));
  }
  s = Annah(), s.modal = 3;
  CHECK(WhyNotHide(s) == std::string("hidden already"));
  s = Annah(), s.modal = 2, s.state = 0x8000;  // looking for traps
  CHECK(WhyNotHide(s) == nullptr);
}

TEST_CASE("rogue stealth: a real-time fight starts once, and again after it is over") {
  FightWatch w;
  CHECK(!w.Step(At(0)));
  CHECK(w.Step(At(150)));
  CHECK(!w.Step(At(149)) && !w.Step(At(150)));
  CHECK(!w.Step(At(0)));
  CHECK(w.Step(At(150)));
  CHECK(w.Step(At(150, false, false, true)));  // travelled into another fight, or loaded
}

TEST_CASE("rogue stealth: a turn-based fight says itself when it opens; the battle counter before it doesn't count") {
  FightWatch w;
  CHECK(!w.Step(At(150, true)));  // the first blow, a tick before the fight opens
  CHECK(w.Opens());
  for (int i = 0; i < 5; ++i) CHECK(!w.Step(At(150, true, true)));
  CHECK(!w.Step(At(140, true)));  // over; the counter still runs down
  CHECK(w.Opens());               // the next one is a new fight
}

TEST_CASE("rogue stealth: switching the mode in a fight doesn't start it again") {
  FightWatch w;
  CHECK(w.Step(At(150)));                // real time
  CHECK(!w.Step(At(150, true)));         // switched to turn-based
  CHECK(!w.Opens());
  CHECK(!w.Step(At(150, true, true)));
  CHECK(!w.Step(At(150, false)));        // and back
  CHECK(!w.Step(At(150, false)));
  CHECK(!w.Step(At(0)) && w.Step(At(150)));
  FightWatch t;
  CHECK(t.Opens());                      // turn-based from the start, then real time
  CHECK(!t.Step(At(150, true, true)) && !t.Step(At(150)) && !t.Step(At(150)));
}

TEST_CASE("rogue stealth: in turns the engine's next roll is due once the invisibility is gone, a few ticks into the turn") {
  using namespace pstf::tbc;
  CHECK(!StealthRollDue(true, true, 50));   // still inside its 3 rounds
  CHECK(!StealthRollDue(true, false, 2));   // the spent effect may still be on
  CHECK(StealthRollDue(true, false, 3));
  CHECK(!StealthRollDue(false, false, 50));  // it attacked, or never hid
}

TEST_CASE("rogue stealth: a try to hide has the game's own words on its banner, no number") {
  CHECK(pstf::tbc::HideBannerText(true) == "Hide Succeeded");
  CHECK(pstf::tbc::HideBannerText(false) == "Hide Failed");
}
