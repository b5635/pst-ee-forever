// SPDX-License-Identifier: GPL-2.0-or-later
// A glowing weapon in a multiplayer game (Annah's punch daggers turned all of her pale blue on the other PC). An equipped
// weapon's pulsing colour (opcode 9) lights only the weapon on the PC that runs the creature: Torment's own branch of
// CGameEffectColorGlowPulse::ApplyEffect. The colour list it sends the other PCs (CMessageColorUpdate) says nothing about
// that, and they paint the whole body. We mark such an entry in its range byte, which a Planescape animation does not read,
// and the receiving PC lights the weapon for a marked one.
#pragma once
#include <cstdint>

namespace pstf::engine {

constexpr uint8_t kWeaponGlowRange = 0xFE;  // no IE colour range (location 0..6 in groups 0x00..0x60, 0xFF = all)
inline bool IsWeaponGlow(uint8_t range) { return range == kWeaponGlowRange; }

// `mov edx, 1` (5 bytes) of the weapon branch -> `mov dl, 1` + `mov bpl, kWeaponGlowRange`: bpl is what the list entry gets as
// its range right after. The argument is only tested for zero, and the byte 1 makes it non-zero.
#ifdef PSTF_LINUX_GAME
inline constexpr uint8_t kWeaponGlowMarkNew[] = {0x6A, 0x01, 0x5E, 0xB3, kWeaponGlowRange};  // push 1; pop rsi; mov bl, ..
#else
inline constexpr uint8_t kWeaponGlowMarkNew[] = {0xB2, 0x01, 0x40, 0xB5, kWeaponGlowRange};
#endif

bool InstallWeaponGlow();                         // both halves or none
void WeaponGlow(int set, bool* on, uint64_t* n);  // probe: set 0/1 switches the receiving half (-1 = leave), n = weapons lit

}  // namespace pstf::engine
