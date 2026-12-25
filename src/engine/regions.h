// SPDX-License-Identifier: GPL-2.0-or-later
// Trigger regions (traps, info points, travel regions) of an area, read live (symbols.h CGameTrigger offsets), and
// the engine's cutscene mode. Values only: no engine pointers leave the adapter. Game thread.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace pstf::engine {

struct RegionInfo {
  int32_t id = -1;
  int kind = 0;            // 0 trap, 1 info, 2 travel
  uint32_t flags = 0;      // ARE region flags (0x900 = off/hidden)
  bool trapped = false, detected = false;
  std::string name;        // its script name (ARE region name)
  std::string script;      // its region script resref
  int l = 0, t = 0, r = 0, b = 0;  // bounding box, r/b exclusive
  std::vector<int> xy;     // polygon vertices x0,y0,x1,y1,...
};
// Every trigger region in the area of creature `actor` (any CGameObject id in that area).
std::vector<RegionInfo> RegionsNear(int32_t actor);
// Test probe: sets region or container `id`'s trapped / detected words (CGameTrigger +0x598/+0x59A, CGameContainer
// +0x95C/+0x95E) and returns its flags (-1 = no such trigger or container). Game thread.
int64_t SetRegionTrap(int32_t id, bool trapped, bool detected);
// A container's trapped / detected words (false, false when `id` is not a container).
bool ContainerTrap(int32_t id, bool* trapped, bool* detected);
// The area resref (CGameArea +0, as area-scoped variables name it) of `actor`'s area; "" if none.
std::string ActorAreaRes(int32_t actor);
// CBaldurChitin::CutsceneModeActive.
bool CutsceneMode();
uint32_t InputMode();  // CInfGame +0xB558: 0x1016E cutscene, 0x182 / 0x502 dialogue, -1 play

}  // namespace pstf::engine
