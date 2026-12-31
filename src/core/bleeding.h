// SPDX-License-Identifier: GPL-2.0-or-later
// Who has an open wound (Lacerate and Rend, modules/tbc/weapon_actions.inl): the blood drips ask here (modules/gore). And the
// blood such a hit throws. Game thread.
#pragma once
#include <cstdint>
#include <set>

namespace pstf {

inline std::set<int32_t>& OpenWounds() {
  static std::set<int32_t> ids;
  return ids;
}
// A spray of blood out of a creature, thrown the way `angle` (radians, screen: 0 = right, pi/2 = down) points. false: it has none
// (bone, stone, metal, spirits), or the blood effects are off. Set by modules/gore.
inline bool (*g_spray_blood)(int32_t id, float angle) = nullptr;

inline bool HasOpenWound(int32_t id) { return OpenWounds().count(id) != 0; }

}  // namespace pstf
