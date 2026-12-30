// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/hires_tiles.h"

#include "platform/platform.h"

#include <cstring>
#include <utility>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "core/perf.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"
#include "modules/hires/tile_scale.h"

namespace pstf::engine {
namespace {

template <class T>
T R(uint64_t va) {
  return *reinterpret_cast<const volatile T*>(va);
}

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

// --- override folder ---------------------------------------------------------------------------------
using SectionCb = void(__cdecl*)(const char*, const char*, void*);
using GetSectionFn = uint64_t(__fastcall*)(const char*, SectionCb, void*);
GetSectionFn g_get_section = nullptr;
std::vector<std::pair<std::string, std::string>> g_folders;  // OVERRIDES key, engine path
bool g_folder_added = false;

uint64_t __fastcall GetSectionDetour(const char* section, SectionCb cb, void* batton) {
  const uint64_t r = g_get_section(section, cb, batton);
  if (section && cb && !g_folders.empty() && plat::CompareNoCase(section, "OVERRIDES") == 0) {
    for (const auto& f : g_folders) {
      cb(f.first.c_str(), f.second.c_str(), batton);
      if (!g_folder_added) Log("hires: override folder %s added (after Baldur.lua's OVERRIDES)", f.second.c_str());
    }
    g_folder_added = true;
  }
  return r;
}

// --- file turns ------------------------------------------------------------------------------------------
using ServiceFn = uint64_t(__fastcall*)(void* res);
ServiceFn g_service = nullptr;
std::mutex g_file_mutex;
FileTurnStats g_turns;

FileLoadFn g_file_listeners[4] = {};
int g_file_listener_n = 0;

uint64_t __fastcall ServiceDetour(void* res) {
  ++g_turns.engine_loads;
  if (g_file_listener_n && PlausiblePtr(reinterpret_cast<uint64_t>(res))) {
    const char* name = *reinterpret_cast<const char* const*>(static_cast<const uint8_t*>(res) + 8);
    const int type = *reinterpret_cast<const int*>(static_cast<const uint8_t*>(res) + 0x10);
    if (PlausiblePtr(reinterpret_cast<uint64_t>(name)))
      for (int i = 0; i < g_file_listener_n; ++i) g_file_listeners[i](name, type);
  }
  std::unique_lock<std::mutex> l(g_file_mutex, std::try_to_lock);
  if (!l.owns_lock()) {
    const double from = plat::NowMs();
    l.lock();
    ++g_turns.waits;
    const double ms = plat::NowMs() - from;
    if (ms > g_turns.wait_ms_max) g_turns.wait_ms_max = ms;
  }
  const double from = perf::NowMs();
  const uint64_t r = g_service(res);
  const double ms = perf::NowMs() - from;
  perf::Add("(engine file load)", ms);
  static int slow_logged = 0;
  if (ms > 3.0 && slow_logged < 60 && PlausiblePtr(reinterpret_cast<uint64_t>(res))) {  // which file held the frame
    const char* name = *reinterpret_cast<const char* const*>(static_cast<const uint8_t*>(res) + 8);
    ++slow_logged;
    Log("file: the engine took %.1f ms to load %.8s type 0x%X", ms, PlausiblePtr(reinterpret_cast<uint64_t>(name)) ? name : "?",
        *reinterpret_cast<const int*>(static_cast<const uint8_t*>(res) + 0x10));
  }
  return r;
}

// --- page inflate --------------------------------------------------------------------------------------
UncompressFn g_uncompress = nullptr;
PageTakeFn g_take = nullptr;
PageMissedFn g_missed = nullptr;
PageInflateStats g_inflate;

using plat::NowMs;

int64_t __fastcall PvrUncompressDetour(uint8_t* dst, uint32_t* dst_len, const uint8_t* src, uint32_t src_len) {
  ++g_inflate.calls;
  const double t0 = NowMs();
  uint32_t got = 0;
  if (dst && dst_len && g_take(src, src_len, dst, *dst_len, &got)) {
    *dst_len = got;
    ++g_inflate.taken;
    g_inflate.take_ms += NowMs() - t0;
    return 0;  // Z_OK
  }
  g_missed(src, src_len);
  perf::Scope timed("(engine PVRZ page inflate)");  // the engine's own work: shown, not counted as ours
  const double t1 = NowMs();
  const int64_t r = g_uncompress(dst, dst_len, src, src_len);
  const double ms = NowMs() - t1;
  g_inflate.engine_ms += ms;
  if (ms > g_inflate.engine_ms_max) g_inflate.engine_ms_max = ms;
  return r;
}

}  // namespace

bool InstallPageInflate(PageTakeFn take, PageMissedFn missed) {
  if (g_uncompress) return true;
  if (!take || !missed) return false;
  const sym::Symbol* s = Find(sym::kRvaPvrUncompressCall);
  if (!s || !CheckSymbol(*s)) return false;
  g_take = take;
  g_missed = missed;
  const uint64_t t = RedirectCall(*s, reinterpret_cast<void*>(&PvrUncompressDetour));
  if (!t) return false;
  g_uncompress = reinterpret_cast<UncompressFn>(t);
  return true;
}

PageInflateStats PageInflateState() { return g_inflate; }
UncompressFn EngineUncompress() { return g_uncompress; }

namespace {

// --- tile draw ---------------------------------------------------------------------------------------
using TileRenderFn = uint64_t(__fastcall*)(void*, int32_t, const void*, int32_t, int32_t);
using VoidFn = uint64_t(__fastcall*)();
using IntFn = uint64_t(__fastcall*)(int32_t);
using Int2Fn = uint64_t(__fastcall*)(int32_t, int32_t);
using DemandFn = uint64_t(__fastcall*)(void*);

TileRenderFn g_orig = nullptr;
DemandFn g_demand = nullptr;
IntFn g_bind = nullptr, g_tone = nullptr, g_begin = nullptr;
VoidFn g_push = nullptr, g_end = nullptr, g_pop = nullptr;
Int2Fn g_texcoord = nullptr, g_vertex = nullptr;
HiresTileStats g_stats;
uint64_t g_logged_tileset = 0;

template <class F>
F Fn(uint32_t rva) {
  return reinterpret_cast<F>(sym::kImageBase + rva);
}

// The tileset's HD scale (0 = not HD / unreadable); u, v = this tile's page texel.
int TileScale(void* tile, uint64_t* tileset, int32_t* u, int32_t* v) {
  const uint64_t res = R<uint64_t>(reinterpret_cast<uint64_t>(tile) + sym::kOffTileRes);
  if (!PlausiblePtr(res)) return 0;
  const uint64_t ts = R<uint64_t>(res);
  if (!PlausiblePtr(ts)) return 0;
  const uint64_t hdr = R<uint64_t>(ts + sym::kOffTisHeader);
  if (!PlausiblePtr(hdr)) return 0;  // a BIF tileset: vanilla
  const int scale = hires::ScaleFromTileDim(R<uint32_t>(hdr + sym::kOffTisHdrTileDim));
  if (scale <= 1) return 0;
  if (R<int32_t>(ts + sym::kOffTisRecSize) != 12) return 0;
  const int32_t idx = R<int32_t>(res + sym::kOffTileIndex);
  const uint64_t table = R<uint64_t>(ts + sym::kOffTisTable);
  if (idx < 0 || idx >= R<int32_t>(ts + sym::kOffTisCount) || !PlausiblePtr(table)) return 0;
  *u = R<int32_t>(table + 12ull * idx + 4);
  *v = R<int32_t>(table + 12ull * idx + 8);
  *tileset = ts;
  return scale;
}

uint64_t __fastcall TileRenderDetour(void* tile, int32_t tex, const void* rect, int32_t x, int32_t y) {
  ++g_stats.calls;
  uint64_t ts = 0;
  int32_t u = 0, v = 0;
  // Demand first, as the engine does: the tileset's data may be paged out.
  const uint64_t res = R<uint64_t>(reinterpret_cast<uint64_t>(tile) + sym::kOffTileRes);
  if (PlausiblePtr(res) && PlausiblePtr(R<uint64_t>(res))) g_demand(reinterpret_cast<void*>(R<uint64_t>(res)));
  const int scale = TileScale(tile, &ts, &u, &v);
  if (scale <= 1) return g_orig(tile, tex, rect, x, y);
  if (tex == 0) {  // a black tile (no page): no texture to sample, the engine's own black quad
    ++g_stats.black;
    return g_orig(tile, tex, rect, x, y);
  }
  if (!hires::SpanFits(u, v, scale)) {
    ++g_stats.fallback;
    return g_orig(tile, tex, rect, x, y);
  }
  if (ts != g_logged_tileset) {
    g_logged_tileset = ts;
    Log("hires: drawing an x%d tileset (TIS header tile dimension %d), first tile at page texel %d,%d", scale,
        64 * scale, u, v);
  }
  ++g_stats.hd;
  g_stats.last_scale = scale;
  g_stats.last_tileset = ts;
  const int32_t d = 64 * scale;
  if (tex != -1) g_bind(tex);
  g_push();
  const uint64_t tg = R<uint64_t>(sym::kVaTileToneGlobal);
  g_tone(PlausiblePtr(tg) && R<int32_t>(tg + 0x1D4) != 0 ? 8 : 0);
  g_begin(2);
  const int32_t x1 = x + 64, y1 = y + 64;
  g_texcoord(u, v);
  g_vertex(x, y);
  g_texcoord(u, v + d);
  g_vertex(x, y1);
  g_texcoord(u + d, v);
  g_vertex(x1, y);
  g_texcoord(u + d, v);
  g_vertex(x1, y);
  g_texcoord(u, v + d);
  g_vertex(x, y1);
  g_texcoord(u + d, v + d);
  g_vertex(x1, y1);
  g_end();
  return g_pop();
}

}  // namespace

bool InstallHiresFolder(const std::string& key, const std::string& folder, bool first) {
  if (g_stats.folder) {  // hooked: one more folder for the same list
    g_folders.emplace(first ? g_folders.begin() : g_folders.end(), key, folder);
    return true;
  }
  const sym::Symbol* s = Find(sym::kRvaGetProfileSection);
  if (!s || !CheckSymbol(*s)) {
    Log("hires: BGGetPrivateProfileSection differs from the manifest; %s not added", folder.c_str());
    return false;
  }
  const uint64_t t = InlineHook(*s, sizeof(sym::kGetProfileSectionBytes), reinterpret_cast<void*>(&GetSectionDetour));
  if (!t) return false;
  g_get_section = reinterpret_cast<GetSectionFn>(t);
  g_folders.emplace_back(key, folder);
  g_stats.folder = true;
  return true;
}

bool InstallFileTurns() {
  if (g_service) return true;
  const sym::Symbol* s = Find(sym::kRvaServiceFromFile);
  if (!s || !CheckSymbol(*s)) return false;
  const uint64_t t = InlineHook(*s, sym::kServiceFromFileCopy, reinterpret_cast<void*>(&ServiceDetour));
  if (!t) return false;
  g_service = reinterpret_cast<ServiceFn>(t);
  return true;
}

bool ShareEngineFiles() {
#ifdef PSTF_LINUX_GAME
  return true;  // CFile::Open is fopen here: nobody holds a file for himself
#else
  const sym::Symbol* s = Find(sym::kRvaServiceFromFileMode);
  return s && CheckSymbol(*s) && PatchCode(*s, sym::kServiceFromFileShared, sizeof sym::kServiceFromFileShared);
#endif
}

std::mutex& EngineFileMutex() { return g_file_mutex; }
bool AddFileLoadListener(FileLoadFn fn) {
  if (!fn || g_file_listener_n >= 4 || !InstallFileTurns()) return false;
  g_file_listeners[g_file_listener_n++] = fn;
  return true;
}
FileTurnStats FileTurnState() { return g_turns; }

bool InstallHiresTiles() {
  const uint32_t need[] = {sym::kRvaTileRender, sym::kRvaCResDemand, sym::kRvaDrawBindTexture,
                           sym::kRvaDrawColorTone, sym::kRvaDrawPushState, sym::kRvaDrawBegin,
                           sym::kRvaDrawTexCoord, sym::kRvaDrawVertex, sym::kRvaDrawEnd, sym::kRvaDrawPopState};
  for (uint32_t rva : need) {
    const sym::Symbol* s = Find(rva);
    if (!s || !CheckSymbol(*s)) {
      Log("hires: tile draw functions differ from the manifest; HD tiles off");
      return false;
    }
  }
  g_demand = Fn<DemandFn>(sym::kRvaCResDemand);
  g_bind = Fn<IntFn>(sym::kRvaDrawBindTexture);
  g_tone = Fn<IntFn>(sym::kRvaDrawColorTone);
  g_push = Fn<VoidFn>(sym::kRvaDrawPushState);
  g_begin = Fn<IntFn>(sym::kRvaDrawBegin);
  g_texcoord = Fn<Int2Fn>(sym::kRvaDrawTexCoord);
  g_vertex = Fn<Int2Fn>(sym::kRvaDrawVertex);
  g_end = Fn<VoidFn>(sym::kRvaDrawEnd);
  g_pop = Fn<VoidFn>(sym::kRvaDrawPopState);
  const uint64_t t =
      InlineHook(*Find(sym::kRvaTileRender), sizeof(sym::kTileRenderBytes), reinterpret_cast<void*>(&TileRenderDetour));
  if (!t) return false;
  g_orig = reinterpret_cast<TileRenderFn>(t);
  g_stats.tiles = true;
  return true;
}

HiresTileStats HiresTileState() { return g_stats; }

}  // namespace pstf::engine
