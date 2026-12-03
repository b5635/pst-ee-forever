// SPDX-License-Identifier: GPL-2.0-or-later
// Module: HD areas (docs/HIRES_PLAN.md). Ini [hires] areas=1: HD TIS/PVRZ from pst_forever\assets\hires are
// loaded instead of the vanilla ones and drawn at their own resolution. 0 = vanilla: no hooks, folder unused.
#pragma once
#include "core/ini.h"

namespace pstf::hires {

void InstallHires(const IniMap& ini);

}  // namespace pstf::hires
