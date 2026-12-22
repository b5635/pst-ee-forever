// SPDX-License-Identifier: GPL-2.0-or-later
// [spellarea]: while a spell or item is aimed, the ground it will cover and the creatures it will reach.
#pragma once
#include "core/config.h"

namespace pstf::spellarea {

bool InstallSpellArea(const IniMap& ini);
void RegisterSpellAreaProbes();

}  // namespace pstf::spellarea
