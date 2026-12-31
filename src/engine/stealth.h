// SPDX-License-Identifier: GPL-2.0-or-later
// CGameSprite::Hide (the script action Hide) in the best conditions: as if it were dark and nobody watched.
#pragma once
#include <cstdint>

namespace pstf::engine {

// Puts the two redirected calls inside Hide in (once). False: the bytes differ from the manifest.
bool InstallStealth();

enum class HideResult : uint8_t {
  Hidden,   // the engine's roll succeeded: stealth mode is on and the invisibility is on its way
  Failed,   // the engine's roll failed, and it said so
  Barred,   // the stealth button is disabled for this creature (opcode 144): not tried
  Busy,     // it leads the selection while the player is aiming something: the engine does nothing then
  Gone,     // no such creature, or not installed
};
HideResult HideUnseen(int32_t id);

// The creature's modal state: 0 none, 1 battle song, 2 find traps, 3 stealth, 4 turn undead. -1 unknown.
int ModalState(int32_t id);
constexpr int kModalStealth = 3;

// The engine rolls a creature's stealth again every 3rd round, but counts rounds in ticks of the creature's own AI
// (CGameSprite::CheckModal). For a caller that lets the AI run in turns only:
bool HoldStealthRoll(int32_t id);                  // starts that count again: no roll of the engine's own for the next 2 rounds
bool RollStealth(int32_t id, uint32_t round_ticks);  // makes the due roll now, the engine's own code and its normal rules

}  // namespace pstf::engine
