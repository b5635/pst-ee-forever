// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core/ini.h"

namespace pstf {

// Loads <game>/pst_forever/pst_forever.ini. A missing file is written with the embedded defaults, an older
// one gets this build's new keys (values kept, old file .bak). Unreadable and unwritable = every module off.
const IniMap& Config();

// Before the modules install (and before Config()): the start choice window (core/start_choice.h) when the ini asks for
// it, waited for. Writes the ini first, so an older one comes in answered and a fresh install asks.
void AskStartChoice();

// The ini as it is on disk now (the options window or the in-game panel may have changed it since the start).
IniMap ConfigOnDisk();
// Writes id ("section.key") = value into pst_forever.ini in the shipped layout (comments kept, the other
// values as they are on disk). Config() keeps the values the game started with.
bool SaveConfigValue(const std::string& id, const std::string& value);
// The shipped ini embedded in the DLL ("" if the resource is missing): the schema of every key.
std::string EmbeddedIni();

}  // namespace pstf
