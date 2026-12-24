// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core/ini.h"

namespace pstf::sound {

// [sound] container_sounds: BG2:EE's container open/close sounds (tools/container_sounds.py). The engine plays them from
// CONTAINR.2DA, which it reads once at start, so the switch takes effect at the next start. From PSTF_Init (before the
// engine scans its resource folders). Registers the probe PSTF_ContainerSounds with the option off too.
void InstallContainerSounds(const IniMap& ini);

}  // namespace pstf::sound
