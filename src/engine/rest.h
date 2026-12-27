// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: the game's own answer to the Rest button, and hours that pass without a rest. Game thread only.
#pragma once
#include <cstdint>

namespace pstf::engine {

// Listens to CInfGame::CanRestParty, which every Rest button (and an inn's room) asks. False: the bytes differ.
bool InstallRestWatch();
// The refusal since the last call: the strref the engine shows for it, 0 = none.
uint32_t TakeRestRefusal();
// World time goes on by that much at once, as the script action AdvanceTime does it (day and night, the other PCs of a
// multiplayer game). Nobody rests. False: not possible now.
bool PassWorldTime(uint32_t ticks);
bool PassTimeAvailable();

}  // namespace pstf::engine
