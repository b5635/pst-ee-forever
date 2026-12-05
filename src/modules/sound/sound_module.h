// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core/ini.h"

namespace pstf::sound {

// [sound] max_voices: how many sounds play at once. Registers the Lua probes too (they work with the option off).
void InstallSound(const IniMap& ini);

}  // namespace pstf::sound
