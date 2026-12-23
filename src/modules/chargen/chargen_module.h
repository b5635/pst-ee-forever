// SPDX-License-Identifier: GPL-2.0-or-later
// Character maker (docs/MULTIPLAYER_PLAN.md): panel, creature file, spawn and join. Ini: [mp] character_maker.
#pragma once
#include "core/config.h"

namespace pstf::chargen {

// After mp::InstallMultiplayer; does nothing unless multiplayer is installed.
bool InstallChargen(const IniMap& ini);

}  // namespace pstf::chargen
