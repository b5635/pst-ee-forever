// SPDX-License-Identifier: GPL-2.0-or-later
// Module: big party. Ini [party] enabled=1, size=7..9 (0 / 6 = vanilla: nothing patched, but for [mp] enabled=1).
#pragma once
#include "core/ini.h"

namespace pstf::party {

// Runs first in PSTF_Init: it rewrites engine code other modules may check.
void InstallParty(const IniMap& ini);
// The classic bottom bar with nine portraits. After InstallTbc: its BG3 layout takes the bar's portraits first.
void InstallPartyBar();

}  // namespace pstf::party
