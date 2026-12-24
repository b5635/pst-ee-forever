// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

#include "core/ini.h"

namespace pstf::tbc {

// Turn-based combat ([tbc] enabled=1). Off = no hooks installed, vanilla real time.
bool InstallTbc(const IniMap& ini);

// Multiplayer: a creature another PC runs is held, as that PC last said (its effects are not here to ask).
bool RemoteParalyzed(int32_t id);

}  // namespace pstf::tbc
