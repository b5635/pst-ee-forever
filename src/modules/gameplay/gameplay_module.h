// SPDX-License-Identifier: GPL-2.0-or-later
// [gameplay]: small changes to the game's own rules that count in real-time and in turn-based fights.
#pragma once
#include <cstdint>

#include "core/ini.h"

namespace pstf::gameplay {

void InstallGameplay(const IniMap& ini);
// A turn-based fight begins ([gameplay] rogue_stealth: the rogues hide before the first turn).
void TurnFightOpens();
// In stealth, with [gameplay] rogue_stealth on: no attack of opportunity gives it away, the player says when it strikes.
bool LiesInWait(int32_t id);
// This creature's hits can paralyze ([gameplay] ghoul_paralysis on and it is a ghoul): the party AI counts it as dangerous.
bool HitsParalyze(int32_t id);

}  // namespace pstf::gameplay
