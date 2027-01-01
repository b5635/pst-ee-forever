// SPDX-License-Identifier: GPL-2.0-or-later
// Numbers for the engine's objects (CGameObjectArray). An object's id is its place in the array << 16 | a running number.
// Two faults of the engine's there (both games):
//  - The running number is 16 bits with a sign and never starts again. After 32767 objects in one session it turns negative,
//    every lookup of every object fails, and the next one that is asked for closes the game (CGameArea::SortLists, +1A172B).
//  - Delete keeps the free places in a list, but Add reads the next one from the wrong field, so only the place freed last is
//    used again. All others are lost, and the array has 32767 of them as well.
// Here: the running number starts again at 0, and a freed place is looked for once the array is half full.
#pragma once
#include <cstdint>

namespace pstf::engine {

constexpr int kObjectNumbers = 0x7FFF;   // 0..0x7FFE are good: a lookup wants number < counter, and the counter ends at 0x7FFF
constexpr int kReusePlacesFrom = 0x4000;  // below this the engine's own way
constexpr int16_t kNoPlace = -1;          // a free place's number, and "no free place" in the list's head

// The engine's counter is also its "no such number yet" test, so once all numbers were used it stays at the top, except
// while Add itself takes the next number from it.
class ObjectNumbers {
 public:
  // What the counter must say as Add starts. `counter` = what it says now: another value than we left = the engine began again.
  int16_t Before(int16_t counter) {
    if (counter != left_) next_ = counter, all_used_ = false;
    if (next_ < 0 || next_ >= kObjectNumbers) next_ = 0, all_used_ = true, ++rounds_;
    return static_cast<int16_t>(next_);
  }
  // What it must say once Add is done.
  int16_t After() {
    ++next_;
    left_ = static_cast<int16_t>(all_used_ ? kObjectNumbers : next_);
    return left_;
  }
  int Next() const { return next_; }
  int Rounds() const { return rounds_; }

 private:
  int next_ = 0, rounds_ = 0;
  bool all_used_ = false;
  int16_t left_ = 0;
};

// The next free place after `from`, going round; number(i) = the number in place i. -1 = all taken.
template <typename Number>
int FreePlace(int from, int top, Number number) {
  for (int k = 1; k <= top + 1; ++k) {
    const int i = (from + k) % (top + 1);
    if (number(i) == kNoPlace) return i;
  }
  return -1;
}

}  // namespace pstf::engine
