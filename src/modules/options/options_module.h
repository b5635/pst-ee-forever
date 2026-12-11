// SPDX-License-Identifier: GPL-2.0-or-later
// The in-game options panel ([menu] ingame_options): a PST Forever button on the game's options screen and in the
// main menu's Options list opens PSTF_OPTIONS, which lists the options window's features (options_logic.h) and
// saves each change to pst_forever.ini at once. A key a module registered as live (core/live_options.h) applies
// at once; the rest are marked * and apply at the next start.
#pragma once
#include "core/config.h"

namespace pstf::options {
// From PSTF_Init, after every other module (they register their live keys while they install).
void InstallOptions(const IniMap& ini);
bool OptionsInstalled();
}  // namespace pstf::options
