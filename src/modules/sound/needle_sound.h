// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core/ini.h"

namespace pstf::sound {

void InstallNeedleSound(const IniMap& ini);  // before the engine starts: the folder is read once

}  // namespace pstf::sound
