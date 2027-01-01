// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdint>
#include <string>
#include <vector>

#include "engine/object_ids_logic.h"
#include "mini_test.h"

using namespace pstf::engine;

namespace {
// The engine's Add and its lookup's test of the number.
int16_t EngineAdd(int16_t& counter) { return counter++; }
bool Found(int16_t number, int16_t counter) { return number >= 0 && number < counter; }
}  // namespace

TEST_CASE("object ids: the engine alone loses every object after 32767") {
  int16_t counter = 0x7FFF;
  const int16_t n = EngineAdd(counter);
  CHECK(n == 0x7FFF && counter == -32768);  // the crash of 2026-12-31: counter 8000, last number 7FFF
  CHECK(!Found(n, counter) && !Found(5, counter));
}

TEST_CASE("object ids: numbers start again and every object is still found") {
  ObjectNumbers ids;
  int16_t counter = 0;
  for (int k = 0; k < 100000; ++k) {
    counter = ids.Before(counter);
    const int16_t n = EngineAdd(counter);
    counter = ids.After();
    if (n != k % kObjectNumbers || !Found(n, counter)) {
      CHECK_MSG(false, "number " + std::to_string(n) + " of object " + std::to_string(k));
      return;
    }
    const bool old_found = k < kObjectNumbers || Found(0x7FFE, counter);
    if (!old_found) {
      CHECK(old_found);
      return;
    }
  }
  CHECK(ids.Rounds() == 3);
}

TEST_CASE("object ids: the engine's own start over is kept") {
  ObjectNumbers ids;
  int16_t counter = 0x7FFE;
  counter = ids.Before(counter);
  CHECK(EngineAdd(counter) == 0x7FFE);
  counter = ids.After();
  CHECK(counter == 0x7FFF && ids.Rounds() == 0);
  counter = ids.Before(counter);
  CHECK(EngineAdd(counter) == 0 && ids.Rounds() == 1);
  counter = ids.After();
  CHECK(counter == 0x7FFF);
  counter = 0;  // a game loaded: the array is emptied
  counter = ids.Before(counter);
  CHECK(EngineAdd(counter) == 0);
  CHECK(ids.After() == 1);
  counter = -32768;  // switched on too late: from the next object on
  CHECK(ids.Before(counter) == 0);
}

TEST_CASE("object ids: free places are found again") {
  std::vector<int16_t> a = {4, kNoPlace, 7, kNoPlace, 9};
  const auto number = [&](int i) { return a[static_cast<size_t>(i)]; };
  CHECK(FreePlace(-1, 4, number) == 1);
  CHECK(FreePlace(1, 4, number) == 3);
  CHECK(FreePlace(3, 4, number) == 1);
  a[1] = a[3] = 2;
  CHECK(FreePlace(0, 4, number) == -1);
  CHECK(FreePlace(-1, -1, number) == -1);
}
