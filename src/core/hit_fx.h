// SPDX-License-Identifier: GPL-2.0-or-later
// Looks one module has and another asks for: the weapon actions' hits (modules/tbc/strike_fx.h) throw the gore module's blood and burn
// with the statusfx module's fire. Each answers false when it shows nothing (switched off, or not for this creature). Game thread.
#pragma once
#include <cstdint>

namespace pstf {

// Blood out of `cuts` wounds, thrown the way `angle` (radians, screen: 0 = right, pi/2 = down) points. Set by modules/gore. false also
// for a body that has none (bone, stone, metal, spirits).
inline bool (*g_spray_blood)(int32_t id, float angle, int cuts) = nullptr;
// Fire on a creature: blast = a fireball bursts on it, else flames flare up its body. Set by modules/statusfx.
inline bool (*g_show_fire)(int32_t id, bool blast) = nullptr;

}  // namespace pstf
