// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core/ini.h"

namespace pstf {

// Loads <game>/pst_forever/pst_forever.ini. A missing file is written with the embedded defaults, an older
// one gets this build's new keys (values kept, old file .bak). Unreadable and unwritable = every module off.
const IniMap& Config();

}  // namespace pstf
