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
#include <mutex>
#include <string>

#include "platform/abi.h"

namespace pstf::engine {

// Must run before the engine starts (dimmInit): from PSTF_Init. folder = engine path ("install:/..."), key = its name in
// the OVERRIDES list. Call once per folder.
// Of two folders with the same file the engine takes the one added last (seen in game: the original-size hero portraits hid the
// HD ones, tests\ingame\hires_heroes.lua). first = put it in front of ours, so every other folder of ours goes over it.
bool InstallHiresFolder(const std::string& key, const std::string& folder, bool first = false);
bool InstallHiresTiles();

// The engine opens loose resource files exclusively (dimmServiceFromFile, share mode 0): any other open handle makes
// its load fail. InstallFileTurns hooks it to hold EngineFileMutex() while it loads; a thread of ours that opens files
// the engine may load (the HD page read-ahead) holds the same mutex while its handle is open. False = not hooked: such
// a thread must not run.
bool InstallFileTurns();
// The engine opens those files so that another program may read them at the same time: a second game on this PC.
bool ShareEngineFiles();
std::mutex& EngineFileMutex();
struct FileTurnStats {
  uint64_t engine_loads = 0, waits = 0;  // engine file loads; loads that had to wait for our reader
  double wait_ms_max = 0;                 // the longest such wait
};
FileTurnStats FileTurnState();
// Called on the game thread for every loose file the engine loads, before it opens it: the resource name (CRes +8) and
// type (CRes +0x10; TIS 0x3EB). An area's TIS loads when the engine starts loading the area (CInfinity::AttachWED ->
// CInfTileSet::SetResID), well before its first frame: the HD page read-ahead starts there.
using FileLoadFn = void (*)(const char* name, int type);
// Adds one (at most 4); installs the dimmServiceFromFile hook (InstallFileTurns) if it is not in yet. False = no hook.
bool AddFileLoadListener(FileLoadFn fn);

// Redirects CResPVR::Demand's inflate of a page (sym::kRvaPvrUncompressCall). take(z, n, dst, cap, got) runs first:
// true = it filled dst with the decoded page (*got bytes); false = the engine inflates it as before, after
// missed(z, n). Game thread. False = not hooked.
using PageTakeFn = bool (*)(const uint8_t* z, uint32_t n, uint8_t* dst, uint32_t cap, uint32_t* got);
using PageMissedFn = void (*)(const uint8_t* z, uint32_t n);
bool InstallPageInflate(PageTakeFn take, PageMissedFn missed);
struct PageInflateStats {
  uint64_t calls = 0, taken = 0;   // pages CResPVR::Demand decoded; of them, copied from ours
  double engine_ms = 0, engine_ms_max = 0;  // the engine's own inflates: all, the longest
  double take_ms = 0;              // our copies, all
};
PageInflateStats PageInflateState();
// The game's CUtil::Uncompress (zlib, pure: any thread), once InstallPageInflate has run; nullptr before.
using UncompressFn = int64_t(__fastcall*)(uint8_t* dst, uint32_t* dst_len, const uint8_t* src, uint32_t src_len);
UncompressFn EngineUncompress();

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
