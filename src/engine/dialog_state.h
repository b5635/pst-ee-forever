// SPDX-License-Identifier: GPL-2.0-or-later
// Adapter-internal: where the running dialogue is (raw engine pointers, for files under src/engine only). Reads
// only, so it works on every system the mod has addresses for; dialog.cpp has the reply hooks (Windows so far).
#pragma once
#include <cstdint>

namespace pstf::engine {
uint64_t WorldScreen();          // CScreenWorld*, 0 if none
uint64_t DialogSprite();         // the world screen's CGameDialogSprite* while a dialogue runs, else 0
uint64_t DialogEntryOnScreen();  // its current CGameDialogEntry*, 0 without one
}  // namespace pstf::engine
