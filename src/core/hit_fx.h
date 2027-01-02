// SPDX-License-Identifier: GPL-2.0-or-later
// Looks one module has and another asks for: the weapon actions' hits (modules/tbc/strike_fx.h) throw the gore module's blood and burn
// with the statusfx module's fire. Each answers false when it shows nothing (switched off, or not for this creature). Game thread.
#pragma once
#include <cstdint>

namespace pstf {

// Blood out of `cuts` wounds, thrown the way `angle` (radians, screen: 0 = right, pi/2 = down) points. `strength` scales the
// spray (1 = full, 0.5 = the save held and the effect did not land). Set by modules/gore. false also for a body that has none
// (bone, stone, metal, spirits).
inline bool (*g_spray_blood)(int32_t id, float angle, int cuts, float strength) = nullptr;
// Fire on a creature: blast = a fireball bursts on it, else flames flare up its body. `strength` as above. Set by modules/statusfx.
inline bool (*g_show_fire)(int32_t id, bool blast, float strength) = nullptr;
// A creature that is dying right now does not bleed as usual: stone, ice, char, or torn to pieces (the pieces bleed). Set by
// modules/deaths, asked by modules/gore for the blood of the death.
inline bool (*g_bloodless_death)(int32_t id) = nullptr;
// A drop off a flying piece of `owner`'s body (z px above the floor point x, y), or the splash where the piece comes down. Set by modules/gore.
inline void (*g_piece_blood)(int32_t owner, float x, float y, float z, bool landed) = nullptr;
// A blow of cold on `id` knocks lumps of ice off it (BG2's, drawn by modules/deaths); false = it could not. `power` as DamagePower.
inline bool (*g_ice_chips)(int32_t id, float power) = nullptr;
// The HD spell effects are shown ([hires] effects, its files installed): modules/deaths then draws its pieces in HD too.
inline bool g_hd_effects = false;

}  // namespace pstf
