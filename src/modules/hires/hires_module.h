// SPDX-License-Identifier: GPL-2.0-or-later
// Module: HD areas (docs/HIRES_PLAN.md). Ini [hires] areas=1: HD TIS/PVRZ from pst_forever\assets\hires are
// loaded instead of the vanilla ones and drawn at their own resolution. 0 = vanilla: no hooks, folder unused.
#pragma once
#include <string>

#include "core/ini.h"

namespace pstf::hires {

void InstallHires(const IniMap& ini);
// Game thread: this picture of the game (MOS) shows in a moment; its texture pages are read and inflated on threads until then,
// so that frame only uploads them. Nothing without [hires] preload_pages.
void PictureSoon(const std::string& mos);

}  // namespace pstf::hires
