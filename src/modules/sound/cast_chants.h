// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core/ini.h"

namespace pstf::sound {

// [sound] cast_chants: BG2's spell chants for casters other than the main characters (cast_chant.h).
// Registers its Lua probes (PSTF_CastChants, PSTF_ChantFor) with the option off too.
void InstallCastChants(const IniMap& ini);

}  // namespace pstf::sound
