// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

namespace pstf::rolls {
// The PSTF_ROLL menu with its Lua chunk. use3d = PSTF_DIE3D's start value ([rolls] die_3d).
std::string RollPanelMenu(bool use3d);
}  // namespace pstf::rolls
