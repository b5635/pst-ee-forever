// SPDX-License-Identifier: GPL-2.0-or-later
// Module: multiplayer (prototype; docs/MULTIPLAYER_PLAN.md). PST:EE still carries Baldur's Gate EE's multiplayer
// engine (lobby, CBaldurMessage, CMultiplayerSettings) with no screens. With [mp] enabled=1 this module
//  - writes the engine fixes a joining player needs (modules/mp/mp_patches.h, ported from PSTEE-PassCoop), and
//  - when pst_forever\mp\mp_ui.menu is there (tools/mp/build_mp_menu.ps1), appends PassCoop's multiplayer screens
//    and makes their edits in PST's UI.MENU in memory (modules/mp/mp_menu.h).
// It stays off with the 8-member party on (party8 rewrites CMultiplayerSettings' slot getters for single player).
// Turn-based combat reads [mp] enabled itself and stays in real time (tbc runs per machine: it would desync).
#pragma once
#include "core/ini.h"

namespace pstf::mp {

bool InstallMultiplayer(const IniMap& ini);
bool Installed();

}  // namespace pstf::mp
