// SPDX-License-Identifier: GPL-2.0-or-later
// Who has an open wound (Lacerate and Rend, modules/tbc/weapon_actions.inl): the blood drips ask here (modules/gore). Game thread.
#pragma once
#include <cstdint>
#include <set>

namespace pstf {

inline std::set<int32_t>& OpenWounds() {
  static std::set<int32_t> ids;
  return ids;
}
inline bool HasOpenWound(int32_t id) { return OpenWounds().count(id) != 0; }

}  // namespace pstf
