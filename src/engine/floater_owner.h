// SPDX-License-Identifier: GPL-2.0-or-later
// Overhead text whose owner is not a creature (a script's DisplayStringPoint / DisplayStringPointLog run by an area,
// a trigger or a door). CFloatMessage::Render looks the owner up and reads "can be seen" (+0x3910) as if it were always a
// CGameSprite. Other objects are far smaller: the read lands past their end, so the text showed or hid at random and
// sometimes crashed the game (Torment.exe+161F0A). We answer "no such object" for them, which the engine already
// handles: the text is drawn at its point, under the usual fog and view checks.
#pragma once
#include <cstdint>

namespace pstf::engine {

// What Render's owner lookup returns: the engine's own code (0 = found), or 1 when the object found is no creature.
inline uint8_t FloaterOwnerCode(uint8_t code, uint64_t vtable, uint64_t sprite_vtable) {
  return code == 0 && vtable != sprite_vtable ? 1 : code;
}

bool InstallFloaterOwnerFix();
uint64_t FloaterOwnersSkipped();  // draws whose owner was not a creature, so far. Probe.

}  // namespace pstf::engine
