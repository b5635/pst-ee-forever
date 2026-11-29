// SPDX-License-Identifier: GPL-2.0-or-later
// Module: spell cinematics ([cinematic], cinematic_logic.h). PST's big spells (Ax of Torment, Rune of Torment, Celestial
// Host, ...) freeze the world, hide the UI, zoom the camera in and flash the screen solid. keep_ui shows the UI during
// the freeze (still no input), no_zoom skips the spells' zoom, soft_flash draws the flashes see-through at
// flash_strength %. All off = vanilla (no hooks). Presentation only.
#pragma once
#include "core/ini.h"

namespace pstf::cinematic {

void InstallCinematic(const IniMap& ini);

}  // namespace pstf::cinematic
