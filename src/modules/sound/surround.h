// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core/ini.h"

namespace pstf::sound {

bool SurroundOn();  // OpenAL Soft is in place: its filters and echoes can be used
void InstallSurround(const IniMap& ini);  // before anything of ours asks OpenAL for a function

}  // namespace pstf::sound
