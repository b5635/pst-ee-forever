// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core/config.h"

namespace pstf::worldtext {

// [text] world_size=1: the floating world texts (the description shown when an info point "?" is clicked,
// the script DisplayText messages, the pause notice, the floating combat texts) are drawn at the base size
// the interface texts use (14), so the game's Font Size slider scales them together and they match at every
// position of it. 0 = vanilla: they keep the engine's own world-text size (10), smaller than the interface
// texts at any slider position. Returns true if the hook is in place.
bool InstallWorldText(const IniMap& ini);

// Lua probes PSTF_WorldText() and PSTF_NearestTrigger() (need the Lua bridge).
void RegisterWorldTextProbes();

}  // namespace pstf::worldtext