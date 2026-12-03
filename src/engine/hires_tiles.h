// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: HD area tiles (symbols.h "HD area tiles", docs/HIRES_PLAN.md phase 1).
// 1. Our folder (pst_forever\assets\hires) becomes an engine override folder: BGGetPrivateProfileSection is
//    hooked and, for the OVERRIDES section, also hands the folder to the engine's own callback. HD TIS/PVRZ
//    there replace the vanilla ones by name; nothing is written to Baldur.lua.
// 2. CVidTile::RenderTexture is hooked: a tile whose TIS header declares a tile dimension of 64 * scale is
//    drawn with the same 64x64 world quad and UVs spanning 64 * scale texels. Every other tile is the
//    engine's own draw. Game thread only.
#pragma once
#include <cstdint>
#include <string>

namespace pstf::engine {

// Must run before the engine starts (dimmInit): from PSTF_Init. folder = engine path ("install:/..."), key = its name in
// the OVERRIDES list. Call once per folder.
bool InstallHiresFolder(const std::string& key, const std::string& folder);
bool InstallHiresTiles();

struct HiresTileStats {
  bool folder = false, tiles = false;
  uint64_t calls = 0;       // RenderTexture calls seen
  uint64_t hd = 0;          // drawn by us (HD tileset)
  uint64_t black = 0;       // HD tileset, black tile (texId 0): the engine's untextured quad, as vanilla
  uint64_t fallback = 0;    // HD tileset but drawn by the engine (span out of int16 range)
  int last_scale = 0;       // scale of the last HD tile
  uint64_t last_tileset = 0;
};
HiresTileStats HiresTileState();

}  // namespace pstf::engine
