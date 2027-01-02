// SPDX-License-Identifier: GPL-2.0-or-later
// Engine sprite VVCs (visual-effect objects that follow a creature). Presentation only: no game effect is
// added and no script, save or rules state changes. Game thread only.
#pragma once
#include <cstdint>

namespace pstf::engine {

// Add or remove a VVC (CResRef, type 1019) on a creature's sprite. Add is a no-op while that VVC
// is already there (the engine's CVisualEffect::CheckAndAdd). False = no such creature or hook.
bool AddSpriteVVC(int32_t id, const char* res);
bool RemoveSpriteVVC(int32_t id, const char* res);

}  // namespace pstf::engine
