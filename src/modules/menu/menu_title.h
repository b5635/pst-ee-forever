// SPDX-License-Identifier: GPL-2.0-or-later
// Main menu title ([menu] title): FOREVER under TORMENT. Art only: STARTBG.MOS and one PVRZ page of ours
// (tools/make_menu_title.py) in an engine override folder, no drawing code.
#pragma once
#include "core/config.h"

namespace pstf::menu {
// From PSTF_Init: the engine reads its override folders at start.
void InstallMenuTitle(const IniMap& ini);
// [menu] reveal_button: the Reveal details button above the bottom bar (modules/menu/reveal_menu.h).
void InstallRevealButton(const IniMap& ini);
// [menu] bio_picture: the companion's bestiary picture beside the Biography window (modules/menu/bio_picture.h).
void InstallBioPicture(const IniMap& ini);
// [menu] level_up_corner: the level-up icon on the portrait instead of in the health bar (modules/menu/level_icon.h).
// After the bar layouts (tbc, party).
void InstallLevelIcon(const IniMap& ini);
// [menu] save_search: a search box and a sort switch on the Load and Save screens (modules/menu/save_search.h).
// After the party module: its extra portraits are rows of the list this rewrites.
void InstallSaveSearch(const IniMap& ini);
// [menu] wait_instead: hours to wait when the game refuses a rest (modules/menu/wait_menu.h, wait.cpp).
void InstallWait(const IniMap& ini);
}  // namespace pstf::menu
