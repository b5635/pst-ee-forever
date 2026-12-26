// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core/ini.h"

namespace pstf {
void InstallModules(const IniMap& ini);  // hooks and probes, as the ini has them
void Start();                            // log, version check, modules: once, before the game's main()
}  // namespace pstf
