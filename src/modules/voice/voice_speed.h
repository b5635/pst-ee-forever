// SPDX-License-Identifier: GPL-2.0-or-later
// [voice] speed: voice lines are spoken faster at the same pitch, in percent (100 = as recorded, up to 200). Which lines and how:
// voice_speed_logic.h; where it gets at the samples: engine/voice_speed.h.
#pragma once
#include "core/ini.h"

namespace pstf::voice {

void InstallVoiceSpeed(const IniMap& ini);

}  // namespace pstf::voice
