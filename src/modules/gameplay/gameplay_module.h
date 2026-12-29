// SPDX-License-Identifier: GPL-2.0-or-later
// [gameplay]: small changes to the game's own rules that count in real-time and in turn-based fights.
#pragma once
#include <cstdint>

#include "core/ini.h"

namespace pstf::gameplay {

void InstallGameplay(const IniMap& ini);
// This creature's hits can paralyze ([gameplay] ghoul_paralysis on and it is a ghoul): the party AI counts it as dangerous.
bool HitsParalyze(int32_t id);

}  // namespace pstf::gameplay
