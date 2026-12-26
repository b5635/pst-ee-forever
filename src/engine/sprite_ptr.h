// SPDX-License-Identifier: GPL-2.0-or-later
// Adapter-internal: raw engine pointers for files under src/engine only (never for modules).
#pragma once
#include <cstdint>

namespace pstf::engine {
uint64_t LookupSprite(int32_t id);  // CGameSprite* by id, 0 if none
uint64_t GameObject();              // CInfGame*, 0 if none
uint64_t LookupObject(int32_t id);  // any CGameObject* by id (projectiles too), 0 if none
// User-mode heap pointer (free object slots hold -1).
inline bool PlausiblePtr(uint64_t p) { return p >= 0x10000 && p < 0x00007FFFFFFF0000ull && (p & 7) == 0; }
}  // namespace pstf::engine
