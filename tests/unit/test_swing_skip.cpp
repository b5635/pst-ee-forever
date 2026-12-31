// SPDX-License-Identifier: GPL-2.0-or-later
#include <string>

#include "mini_test.h"
#include "modules/tbc/swing_skip.h"

using namespace pstf::tbc;

namespace {
// Rows of the game's own tables (RNDBASE1..3.BMP: attacks per round; the row = weapon speed 0..10), '.' = 0.
const std::string kOneFast = "......A777777798888888..........6888888888888888...F";   // RNDBASE1 row 0
const std::string kOneSlow = "........6888888888888888..........A777777798888888.F";   // RNDBASE1 row 6
const std::string kOneSlowest = ".........6888888888888888..........A777777798888888F";  // RNDBASE1 row 10
const std::string kTwo = "........A777777798888888..........A777777798888888.F";       // RNDBASE2 row 6
const std::string kThree = "..A777777798888888B777777798888888C777777798888888.F";     // RNDBASE3 row 6

int Cell(const std::string& row, int p) {
  const char c = row[static_cast<size_t>(p)];
  return c == '.' ? 0 : c >= 'A' ? c - 'A' + 10 : c - '0';
}
int Skip(const std::string& row, int pos) {
  return SkipToSwing(pos, static_cast<int>(row.size()), [&](int p) { return Cell(row, p); });
}
// Ticks from an attack order (position 0) to the n-th hit, as the engine counts: +1, then the cell is read. A hit counts
// only when its swing's first cell was read (it arms the roll). -1 = none in this round.
int TicksToHit(const std::string& row, bool skip, int n = 1, int pos = 0) {
  bool armed = StartsSwing(Cell(row, pos));
  int showing = 0;  // ticks its attack animation still shows: no skip then
  for (int t = 1; t < 200; ++t) {
    if (skip && showing <= 0) pos = Skip(row, pos);
    --showing;
    if (pos < 0 || ++pos >= static_cast<int>(row.size())) return -1;
    const int c = Cell(row, pos);
    if (StartsSwing(c)) armed = true, showing = 15;
    if (c == 9 && armed && --n == 0) return t;
    if (c == 9) armed = false;
  }
  return -1;
}
}  // namespace

TEST_CASE("tbc swing skip: a slow weapon hits as soon after the order as a fast one") {
  CHECK(TicksToHit(kOneFast, false) == 14);
  CHECK(TicksToHit(kOneSlow, false) == 42);  // after a cosmetic swing: the two seconds of standing about
  CHECK(TicksToHit(kOneSlowest, false) == 43);
  CHECK(TicksToHit(kOneFast, true) == 9);
  CHECK(TicksToHit(kOneSlow, true) == 9);
  CHECK(TicksToHit(kOneSlowest, true) == 9);
}

TEST_CASE("tbc swing skip: the next attack of the round follows, and is armed too") {
  CHECK(TicksToHit(kTwo, false, 2) == 42);
  CHECK(TicksToHit(kTwo, true, 2) == 9 + 16);
  CHECK(TicksToHit(kThree, true, 3) > 0);
}

TEST_CASE("tbc swing skip: a swing a turn's end cut off is not played on: it has no hit left") {
  CHECK(TicksToHit(kTwo, false, 1, 11) == 31);
  CHECK(TicksToHit(kTwo, true, 1, 11) == 9);
  CHECK(MidSwing(7, 7));
  CHECK(MidSwing(7, 9));
  CHECK(!MidSwing(10, 7));
  CHECK(!MidSwing(0, 10));
}

TEST_CASE("tbc swing skip: a swing about to begin or just begun is left alone") {
  CHECK(Skip(kTwo, 7) == 7);
  CHECK(Skip(kTwo, 8) == 8);
  CHECK(Skip(kTwo, 0) == 7);
  CHECK(Skip(kTwo, 16) == 33);
}

TEST_CASE("tbc swing skip: past the last swing a new round, with no swing at all nothing") {
  CHECK(Skip(kOneFast, 15) == kNewAttackRound);
  CHECK(Skip(kOneFast, 51) == kNewAttackRound);
  CHECK(Skip("..........", 5) == 5);
  CHECK(Skip(kOneSlow, -1) == -1);  // the engine starts its round itself
  CHECK(Skip(kOneSlow, kNewAttackRound) == kNewAttackRound);
}

TEST_CASE("swing skip: an armed swing begins with the engine's own, not with what is left of the last turn's") {
  const int row[] = {0, 0, 0, 0, 0, 0, 10, 7, 7, 9, 8, 8, 0, 0, 0, 0};
  const auto code = [&](int p) { return p >= 0 && p < 16 ? row[p] : 0; };
  CHECK(!SwingBegan(2, 5, code) && SwingBegan(2, 6, code) && SwingBegan(5, 9, code) && SwingBegan(kNewAttackRound, 6, code));
  CHECK(!SwingBegan(6, 6, code) && !SwingBegan(6, 7, code) && !SwingBegan(8, 15, code));  // it began in the turn before
  CHECK(!SwingBegan(12, 3, code) && SwingBegan(12, 7, code));                              // a new attack round
  CHECK(!SwingBegan(0, kNewAttackRound, code));
}
