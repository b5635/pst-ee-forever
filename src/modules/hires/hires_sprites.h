// SPDX-License-Identifier: GPL-2.0-or-later
// HD creature sprites ([hires] sprites=1): a creature draw whose BAM has an .HDS file in
// pst_forever\assets\hires\sprites is taken over. The engine's quad goes into our own buffer instead of the
// world, and the x4 image is drawn in its place with the engine's colours: tints, night, glows, fades and wall
// clipping all come from that buffer, only the fine detail and the outline come from the file.
#pragma once
#include "core/ini.h"

namespace pstf::hires {

void InstallHiresSprites(const IniMap& ini, bool live);  // live = the options panel may switch them while the game runs

}  // namespace pstf::hires
