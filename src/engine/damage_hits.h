// SPDX-License-Identifier: GPL-2.0-or-later
// Damage-type hit art: the CInfGame DMGTYPES ANIMATION1/2 CResRef arrays, and the engine's own
// CGameSprite::StartSpriteEffect, which plays the hit VVC and the lingering BAM from them.
#pragma once
#include <cstdint>

namespace pstf::engine {

// The 16 DMGTYPES rows, in file order (0 fire, 5 electricity, 6 cold, 8 acid).
inline constexpr int kDamageRows = 16;
bool DamageHitArtAvailable();
// Each name is at most 8 characters; the destination out must hold 9 bytes.
bool ReadDamageAnimations(int row, char first[9], char second[9]);
bool WriteDamageAnimations(int row, const char* first, const char* second);
// effect = CGameSprite::EFFECT_* (1 flames, 2 sparks, 3 cold, 4 acid), intensity 0 low, duration in ticks.
bool PlayDamageHitEffect(int32_t id, uint8_t effect, uint8_t intensity, uint8_t duration);

}  // namespace pstf::engine
