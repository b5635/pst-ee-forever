// SPDX-License-Identifier: GPL-2.0-or-later
// Module: how a body looks as it dies ([deaths]): torn to pieces by a blow far past its hit points (BG2's rule and art), turned to
// stone, frozen, burnt, struck by lightning or eaten by acid. Pictures only: corpse, loot, scripts and rules are the engine's.
#pragma once
#include "core/ini.h"

namespace pstf::deaths {

void InstallDeaths(const IniMap& ini);

}  // namespace pstf::deaths
