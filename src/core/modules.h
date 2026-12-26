// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core/ini.h"

namespace pstf {

// Installs every module the ini asks for. Once, before the game's own code runs.
void InstallModules(const IniMap& ini);

}  // namespace pstf
