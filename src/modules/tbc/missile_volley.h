// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Ice Knife, Force Missiles and Elemental Strike throw one missile with the cast and leave the rest for the player's clicks,
// so a creature outside the party never throws them. [tbc] ai_missiles: on its turn it throws them itself. Pure logic.
#include <cstdint>
#include <string_view>

namespace pstf::tbc {

constexpr uint32_t kVolleyGapTicks = 12;  // 0.8 s from one missile to the next: its throw can be seen
constexpr double kVolleyFeet = 50.0;      // a new target is looked for this far (Ice Knife's own range)

// The engine's number of a spell with missiles to aim, 0 for every other one.
inline int MissileSpell(std::string_view res) {
  if (res == "SPWI207") return 2207;
  if (res == "SPWI405") return 2405;
  if (res == "SPWI410") return 2410;
  return 0;
}

enum class VolleyStep : uint8_t {
  None,   // nothing left to throw
  Wait,   // the next one is not due yet: the turn stays open
  Throw,  // now
  Drop,   // nobody can throw or be hit any more: the rest are lost
};
struct Volley {
  int spell = 0;         // 2207, 2405 or 2410; 0: none seen this turn
  int32_t target = -1;   // whom the last one flew at
  uint32_t since = 0;    // ticks since then
  int thrown = 0;        // by us, after the cast's own
  void Start(int number, int32_t at) { spell = number, target = at, since = 0, thrown = 0; }
  // `left`: missiles the engine still has for it. `able`: it lives and can act. `has_target`: somebody to throw at.
  VolleyStep Step(int left, bool able, bool has_target, uint32_t dt) {
    if (!spell || left <= 0) return VolleyStep::None;
    if (!able) return VolleyStep::Drop;
    since += dt;
    if (since < kVolleyGapTicks) return VolleyStep::Wait;
    return has_target ? VolleyStep::Throw : VolleyStep::Drop;
  }
  void Thrown(int32_t at) { target = at, since = 0, ++thrown; }
};

}  // namespace pstf::tbc
