// SPDX-License-Identifier: GPL-2.0-or-later
// Turn order cards (card_fx.h): the death timeline measured from the BG3 reference clip, the grey rule, the row
// that keeps a dead card until it has fallen and its gap has closed.
#include <cmath>

#include "mini_test.h"
#include "modules/tbc/card_fx.h"

using namespace pstf::tbc;

namespace {
bool Near(double a, double b, double eps = 1e-6) { return std::fabs(a - b) < eps; }
}  // namespace

TEST_CASE("card death: red rises, holds, falls and fades, then the gap closes (BG3 clip timings)") {
  // half red before: the fill reaches the top in 0.2 s
  CHECK(Near(DeathLookAt(0, 0.5).red, 0.5));
  CHECK(Near(DeathLookAt(100, 0.5).red, 0.75));
  CHECK(Near(DeathLookAt(200, 0.5).red, 1.0));
  // holds still and whole until 0.4 s
  const DeathLook hold = DeathLookAt(400, 0.0);
  CHECK(Near(hold.fall, 0.0) && Near(hold.alpha, 1.0) && Near(hold.slot, 1.0));
  // falls: accelerating, faded at 0.83 s, 0.95 card heights down
  const DeathLook mid = DeathLookAt(400 + 215, 0.0);
  CHECK(Near(mid.fall, 0.95 * std::pow(0.5, 1.7)));
  CHECK(Near(mid.alpha, 0.5));
  CHECK(mid.fall < 0.95 / 2);  // slower at first (gravity)
  const DeathLook fallen = DeathLookAt(830, 0.0);
  CHECK(Near(fallen.fall, 0.95) && Near(fallen.alpha, 0.0) && Near(fallen.slot, 1.0));
  // the gap waits, then closes from 0.96 s over 0.24 s, fast at first
  CHECK(Near(DeathLookAt(960, 0.0).slot, 1.0));
  CHECK(Near(DeathLookAt(1080, 0.0).slot, 0.25));
  CHECK(Near(DeathLookAt(1200, 0.0).slot, 0.0));
  CHECK(kCardDeathMs == 1200u);
}

TEST_CASE("card red fill: moves a whole card per 0.2 s toward the HP lost") {
  CHECK(Near(RedStep(0.0, 0.5, 100), 0.5));
  CHECK(Near(RedStep(0.0, 0.5, 50), 0.25));
  CHECK(Near(RedStep(0.6, 0.2, 40), 0.4));  // a heal drains it
  CHECK(Near(RedStep(0.3, 0.3, 500), 0.3));
}

TEST_CASE("card grey: turn done or cannot act, never the active one") {
  CHECK(CardGreyWhy(false, true, 0, false) == "turn done");
  CHECK(CardGreyWhy(false, false, 0, false).empty());
  CHECK(CardGreyWhy(false, false, 0x8, false) == "cannot act");   // stunned
  CHECK(CardGreyWhy(false, false, 0x20, false) == "cannot act");  // held / paralysed / asleep (op 39)
  CHECK(CardGreyWhy(false, false, 0x1, false) == "cannot act");
  CHECK(CardGreyWhy(false, false, 0, true) == "knocked down");    // tripped
  CHECK(CardGreyWhy(true, true, 0x20, true).empty());             // its turn: in colour
  CHECK(CardGreyWhy(false, false, 0x800 | 0x20, false).empty());  // dead: the death animation, not grey
  CHECK(CardGreyWhy(false, false, 0x4, false).empty());           // panic acts on its own
  CHECK(CardGreyWhy(false, false, -1, false).empty());
}

TEST_CASE("card row: a dead card stays in its place until it fell and the gap closed") {
  CardRow row;
  auto ids = [](std::initializer_list<int32_t> l) { return std::vector<int32_t>(l); };
  auto v = row.Step(ids({1, 2, 3}), {0.0, 0.5, 0.0}, {false, false, false}, 1000, true);
  CHECK(v.size() == 3 && Near(v[1].red, 0.5));  // the first frame shows what it is
  // 2 reaches 0 HP: dying from now, still in the order
  v = row.Step(ids({1, 2, 3}), {0.0, 1.0, 0.0}, {false, true, false}, 1050, true);
  CHECK(v.size() == 3 && v[1].dying && v[1].dying_ms == 0 && Near(v[1].look.red, 0.5));
  CHECK(row.TakeStarted() == ids({2}));
  // the fight drops it from the order: kept after 1
  v = row.Step(ids({1, 3}), {0.0, 0.0}, {false, false}, 1300, true);
  CHECK(v.size() == 3 && v[1].id == 2 && v[1].src == -1 && v[1].dying_ms == 250);
  CHECK(v[2].id == 3 && v[2].src == 1);
  v = row.Step(ids({1, 3}), {0.0, 0.0}, {false, false}, 1050 + 1199, true);
  CHECK(v.size() == 3 && v[1].look.slot > 0);
  v = row.Step(ids({1, 3}), {0.0, 0.0}, {false, false}, 1050 + 1200, true);
  CHECK(v.size() == 2 && row.Dying() == 0);
  CHECK(row.TakeStarted().empty());
}

TEST_CASE("card row: a finished dead card still in the order stays hidden; a revived one comes back") {
  CardRow row;
  std::vector<int32_t> ids{5, 6};
  row.Step(ids, {0.0, 1.0}, {false, true}, 0, true);
  auto v = row.Step(ids, {0.0, 1.0}, {false, true}, 1300, true);
  CHECK(v.size() == 1 && v[0].id == 5);
  v = row.Step(ids, {0.0, 1.0}, {false, true}, 1400, true);
  CHECK(v.size() == 1);
  v = row.Step(ids, {0.0, 0.2}, {false, false}, 1500, true);  // raised from the dead
  CHECK(v.size() == 2 && !v[1].dying && Near(v[1].red, 0.2));
}

TEST_CASE("card row: one that leaves alive vanishes at once; animate off = the old row") {
  CardRow row;
  row.Step({1, 2, 3}, {0, 0, 0}, {false, false, false}, 0, true);
  auto v = row.Step({1, 3}, {0, 0}, {false, false}, 16, true);  // fled
  CHECK(v.size() == 2);
  CardRow off;
  v = off.Step({1, 2}, {0.0, 1.0}, {false, true}, 0, false);
  CHECK(v.size() == 2 && !v[1].dying && Near(v[1].red, 1.0));
  v = off.Step({1}, {0.0}, {false}, 16, false);
  CHECK(v.size() == 1);
}

TEST_CASE("card row: one that left the order dead before a frame saw it falls from its place") {
  CardRow row;
  row.Step({1, 2, 3}, {0, 0.3, 0}, {false, false, false}, 0, true);
  row.Died(2, 16);
  row.Died(9, 16);  // never shown: nothing
  auto v = row.Step({1, 3}, {0, 0}, {false, false}, 16, true);
  CHECK(v.size() == 3 && v[1].id == 2 && v[1].dying && Near(v[1].look.red, 0.3));
  CHECK(row.TakeStarted() == std::vector<int32_t>{2});
}

TEST_CASE("card row: two deaths at once keep their own places") {
  CardRow row;
  row.Step({1, 2, 3, 4}, {0, 0, 0, 0}, {false, false, false, false}, 0, true);
  row.Step({1, 2, 3, 4}, {0, 1, 0, 1}, {false, true, false, true}, 10, true);
  auto v = row.Step({1, 3}, {0, 0}, {false, false}, 20, true);
  CHECK(v.size() == 4 && v[0].id == 1 && v[1].id == 2 && v[2].id == 3 && v[3].id == 4);
}

TEST_CASE("card grow: the new turn's card grows over 130 ms slowing down, the old one is small within 40 ms") {
  CHECK(Near(GrowEase(0), 0) && Near(GrowEase(1), 1) && Near(GrowEase(0.5), 0.75));  // ease-out
  CHECK(Near(GrowStep(0, true, 65), 0.5) && Near(GrowStep(0.5, true, 100), 1.0));
  CHECK(Near(GrowStep(1, false, 20), 0.5) && Near(GrowStep(1, false, kCardShrinkMs), 0.0));
  CardRow row;
  auto v = row.Step({1, 2}, {0, 0}, {false, false}, 0, true, {true, false});  // first sight: its size at once
  CHECK(Near(v[0].big, 1) && Near(v[1].big, 0));
  v = row.Step({1, 2}, {0, 0}, {false, false}, 20, true, {false, true});  // the turn passes to 2
  CHECK(Near(v[0].big, GrowEase(0.5)) && Near(v[1].big, GrowEase(20.0 / kCardGrowMs)));
  v = row.Step({1, 2}, {0, 0}, {false, false}, 60, true, {false, true});
  CHECK(Near(v[0].big, 0) && v[1].big > 0.6 && v[1].big < 1);
  v = row.Step({1, 2}, {0, 0}, {false, false}, 20 + kCardGrowMs, true, {false, true});
  CHECK(Near(v[1].big, 1));
  // a card that dies keeps the size it had while it falls
  v = row.Step({1, 2}, {0, 1}, {false, true}, 200, true, {false, false});
  CHECK(v[1].dying && Near(v[1].big, 1));
  // no active list (older callers): every card small
  CardRow plain;
  v = plain.Step({1}, {0}, {false}, 0, true);
  CHECK(Near(v[0].big, 0));
}

TEST_CASE("card entrance: one new face a frame from the left, known ones stay, a new fight starts over") {
  using V = std::vector<bool>;
  CardEntrance e;
  CHECK((e.Step({1, 2, 3}, 1) == V{true, false, false}));
  CHECK((e.Step({1, 2, 3}, 1) == V{true, true, false}));
  CHECK((e.Step({3, 1, 9, 2}, 1) == V{true, true, false, true}));  // the order changed and one joined
  CHECK((e.Step({3, 1, 9, 2}, 1) == V{true, true, true, true}));
  e.Reset();
  CHECK((e.Step({3, 1}, 1) == V{true, false}));
  CHECK((e.Step({3, 1, 9}, 0) == V{true, true, true}));  // 0 = all at once
}
