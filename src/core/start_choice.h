// SPDX-License-Identifier: GPL-2.0-or-later
// The start choice (pure): the first time the game starts with the mod, a small window (pst_forever_config
// --start-choice) asks how to play before the game opens: Vanilla with enhanced graphics or Recommended (two of the
// presets, core/presets.h), and the bigger party on or off with either. [menu] start_choice=1 asks; the window sets
// it to 0 when the player picks or closes it, and an older pst_forever.ini gets 0 when it is updated (ini_doc.cpp
// UpgradeValues), so only a fresh install asks. It runs before the modules install because some of what it sets
// (turn-based combat, the party) only switches at startup.
#pragma once
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/ini.h"
#include "core/ini_doc.h"

namespace pstf {

inline constexpr char kStartChoiceId[] = "menu.start_choice";

enum class StartPick : unsigned char { Graphics, Recommended };

const char* StartPickName(StartPick p);  // log name: graphics, recommended

// The party switch a card starts with, until the player touches it: on with Recommended, off with the graphics one.
bool StartPartyDefault(StartPick p);

// Every key the pick sets: the preset's values (in the ini's order), then every [party] key at its shipped default
// (party on) or its vanilla value (off), and start_choice = 0.
std::vector<std::pair<std::string, std::string>> StartChoiceValues(StartPick p, bool party,
                                                                   const std::vector<IniEntry>& entries);

// Should the window open at this start? `ini` = the file as this build wrote it; autoload = env PSTF_AUTOLOAD (tests
// and the dev scripts start the game straight into a save); env = PSTF_START_CHOICE ("0" never, "1" always).
bool StartChoiceWanted(const IniMap& ini, std::string_view autoload, std::string_view env);

}  // namespace pstf
