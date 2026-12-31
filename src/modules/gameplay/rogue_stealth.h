// SPDX-License-Identifier: GPL-2.0-or-later
// [gameplay] rogue_stealth: the party's rogues try to hide as a fight starts, as if it were dark and nobody watched them. Pure
// rules; the roll is the engine's own (engine/stealth.*), the rest is in gameplay_module.cpp.
#pragma once
#include <cstdint>

namespace pstf::gameplay {

// CLASS.IDS with a thief in it: 4 thief, 9 fighter-thief, 10 fighter-mage-thief, 13 mage-thief, 15 cleric-thief.
constexpr bool IsRogue(int cls) { return cls == 4 || cls == 9 || cls == 10 || cls == 13 || cls == 15; }

constexpr uint32_t kInvisible = 0x10 | 0x400000;  // STATE_INVISIBLE, STATE_IMPROVEDINVISIBILITY

struct Sneak {
  int cls = -1;
  bool alive = false, here = false;  // here: in the area on screen
  bool able = false;                 // it can act: not held, asleep, stunned, confused ..
  uint32_t state = 0;
  int modal = 0;
};
// nullptr = it tries; else why not ("" = not worth a word: no rogue).
constexpr const char* WhyNotHide(const Sneak& s) {
  if (!IsRogue(s.cls)) return "";
  if (!s.alive) return "dead";
  if (!s.here) return "in another area";
  if (!s.able) return "can't act";
  if ((s.state & kInvisible) || s.modal == 3) return "hidden already";
  return nullptr;
}

// When does a fight start? In real time: the area's battle counter leaves 0 (what starts the battle music). In turn-based mode: the
// fight itself says so. A fight the player switches from one mode to the other is still the same one.
class FightWatch {
 public:
  struct Now {
    bool turn_based = false;  // the mode the player chose
    bool running = false;     // a turn-based fight is on
    int battle = 0;           // the battle counter
    bool new_world = false;   // another area, or a game was loaded
  };
  // Every world tick. True: a real-time fight starts now.
  bool Step(const Now& n) {
    if (n.new_world) real_ = was_running_ = false;
    if (n.running) {
      was_running_ = true;
      return false;
    }
    const bool handed_back = was_running_ && !n.turn_based;
    was_running_ = false;
    if (n.battle <= 0) return real_ = false;
    if (n.turn_based) return false;
    const bool starts = !real_ && !handed_back;
    real_ = true;
    return starts;
  }
  // A turn-based fight opens: true unless it goes on from real time.
  bool Opens() {
    was_running_ = true;
    return !real_;
  }

 private:
  bool real_ = false;         // a real-time fight is on
  bool was_running_ = false;  // a turn-based one was, at the last tick
};

}  // namespace pstf::gameplay
