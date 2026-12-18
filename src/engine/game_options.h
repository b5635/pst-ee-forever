// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: Baldur.lua engine options the game keeps in CInfGame, for the in-game options panel. Each one is
// read at the start (CInfGame::LoadOptions) and then used from its CInfGame field, so writing the field applies it
// at once; Infinity_SetINIValue puts it in the engine's Baldur.lua store, which the game writes when it closes.
// Game thread only.
#pragma once
#include <string_view>

namespace pstf::engine {

// id = "lua:Section/Key". False = not an option this adapter knows, or no game yet.
bool GetGameOption(std::string_view id, int* value);
bool SetGameOption(std::string_view id, int value);

}  // namespace pstf::engine
