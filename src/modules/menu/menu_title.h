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
}  // namespace pstf::menu
