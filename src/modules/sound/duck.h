// SPDX-License-Identifier: GPL-2.0-or-later
// [sound] duck: music and background sounds go down while a voice line plays (rules in duck_logic.h).
#pragma once
#include "core/ini.h"

namespace pstf::sound {

void InstallDuck(const IniMap& ini);
// The level background sounds play at now (1 = full). Sounds the mod keeps itself (the rain) multiply their volume by it.
float AmbientDuck();

}  // namespace pstf::sound
