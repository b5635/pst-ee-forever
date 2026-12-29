// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: the outline CGameContainer::Render draws round a container under the cursor or while the
// highlight is on (Tab, or the Reveal details button). Its one OutlinePoly call (symbols.h "Container outline
// colour") is redirected; the module picks the colour from the container's item count. Game thread only.
#pragma once
#include <cstdint>
#include <string>

namespace pstf::engine {

// id = the container's object id; engine_color = what the engine would draw (0x00BBGGRR: cyan 0xFFFF00, or green
// 0xFF00 under the thieving cursor); items = items in it; pile = a ground pile (type 4). Returns the colour to draw.
using ContainerColorFn = uint32_t (*)(int32_t id, uint32_t engine_color, int items, bool pile);

// False = the call site differs from the manifest. A second call only replaces the function.
bool InstallContainerOutline(ContainerColorFn fn);

struct ContainerOutlineStats {
  uint64_t calls = 0, changed = 0;  // outlines drawn; ones drawn in another colour than the engine's
  int32_t last_id = -1;             // the last outlined container's object id
  int last_items = -1;
  uint32_t last_engine = 0, last_color = 0;
};
ContainerOutlineStats ContainerOutline();

// The container under the real cursor this frame (the engine's pick, CGameArea +0x244, compared with the
// container's id the way CGameContainer::Render does), emptied by it; false when nothing was hovered.
bool TakeHoveredContainer(int32_t* id, int* items);

// Probe: the ITMs lying in the ground piles of every loaded area, "RES RES ...".
std::string GroundItems();

}  // namespace pstf::engine
