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

// Icewind Dale hit VVCs are engine visual-effect objects of their own. Their y comes from the VEF's offset, often above
// the owner's feet, so the engine draws them before the owner's body (behind it). SnapshotHitVvc is called just before
// StartSpriteEffect; AnchorHitVvcs (once per drawn frame before CGameArea::Render) finds the VVC children that appeared
// since and moves their render-list entries to right after the owner's. They stay over the owner and below any sprite
// drawn after it, i.e. in front. Game thread only; no ANGLE/GL work.
void SnapshotHitVvc(int32_t owner);
void AnchorHitVvcs(uint64_t area);
void RestoreHitVvcTypes();  // after CGameArea::Render: put the VEF cells' object type back
void ClearHitVvcs();
// Last AnchorHitVvcs: anchored children, nodes moved, the index gap from the last owner to its VVC (1 = right after;
// -1 = not in the render list), and how many VEF cells were made the sprite type for this world pass.
void HitVvcAnchorStats(int* tracked, uint64_t* moved, int* last_gap, int* deferred);

}  // namespace pstf::engine
