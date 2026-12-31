// SPDX-License-Identifier: GPL-2.0-or-later
// CGameSprite::TryToTurn, the engine's own Turn Undead against one creature.
#pragma once
#include <cstdint>

namespace pstf::engine {

// Puts the redirected rand() call inside TryToTurn in (once): how we learn its roll. False: the bytes differ from the manifest.
bool InstallTurning();
// Turns `undead` as `priest`. `force` = what rand() gives it, -1 = its own; *rand = what it was given. False: immune, or not possible.
bool TryToTurn(int32_t priest, int32_t undead, int force, int* rand);
// How far it reaches (area px, 3/4 of it up and down): half the visual range, as CGameSprite::CheckModal looks.
int TurnReachPx(int32_t priest);

}  // namespace pstf::engine
