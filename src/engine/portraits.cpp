// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/portraits.h"

#include <windows.h>

#include "core/log.h"
#include "core/patch.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"
#include "modules/smooth/portrait_anim.h"

namespace pstf::engine {
namespace {

using RenderFn = uint64_t(__fastcall*)(uint64_t, const void*, const void*, int32_t, int32_t, int32_t, const void*);
using DemandFn = uint64_t(__fastcall*)(uint64_t);
RenderFn g_orig = nullptr;
DemandFn g_demand = nullptr;
FaceStats g_stats;

struct Face {
  uint64_t sprite = 0;
  uint32_t id = 0;
  int seq = -1, frame = -1;
  uint64_t used = 0;
  smooth::FaceAnim anim;
};
Face g_faces[16];

template <class T>
T& At(uint64_t p) {
  return *reinterpret_cast<T*>(p);
}

Face& FaceOf(uint64_t sprite, uint32_t id) {
  Face* oldest = g_faces;
  for (Face& f : g_faces) {
    if (f.sprite == sprite && f.id == id) return f;
    if (f.used < oldest->used) oldest = &f;
  }
  *oldest = Face{};
  oldest->sprite = sprite;
  oldest->id = id;
  return *oldest;
}

double NowMs() {
  static LARGE_INTEGER freq{};
  if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  return 1000.0 * static_cast<double>(t.QuadPart) / static_cast<double>(freq.QuadPart);
}

// The cell's BAM V2 header and cycle table, 0 when it is not one of ours (twenty cycles).
bool TwentyCycles(uint64_t cell, const uint16_t** table) {
  const uint64_t res = At<uint64_t>(cell + sym::kOffCellRes);
  if (!PlausiblePtr(res) || !g_demand(res)) return false;
  const uint64_t hdr = At<uint64_t>(res + sym::kOffBamV2Header);
  if (!PlausiblePtr(hdr) || At<uint32_t>(hdr + 12) != 2 * smooth::kFaceCycles) return false;
  *table = reinterpret_cast<const uint16_t*>(hdr + At<uint32_t>(hdr + 24));
  return true;
}

uint64_t __fastcall RenderDetour(uint64_t sprite, const void* pt, const void* size, int32_t a4, int32_t a5, int32_t a6,
                                 const void* rect) {
  ++g_stats.draws;
  const uint64_t cell = sprite + sym::kOffSpriteFaceCell;
  const uint16_t* cycles = nullptr;
  if (!g_stats.on || !TwentyCycles(cell, &cycles)) return g_orig(sprite, pt, size, a4, a5, a6, rect);
  uint16_t& frame = At<uint16_t>(cell + sym::kOffCellFrame);
  uint16_t& seq = At<uint16_t>(cell + sym::kOffCellSeq);
  const uint16_t frame0 = frame, seq0 = seq;
  if (seq0 >= smooth::kFaceCycles) return g_orig(sprite, pt, size, a4, a5, a6, rect);
  Face& f = FaceOf(sprite, At<uint32_t>(sprite + sym::kOffSpriteId));
  f.used = g_stats.draws;
  if (f.seq != seq0 || f.frame != frame0) ++g_stats.steps;
  f.seq = seq0, f.frame = frame0;
  const smooth::FacePos p = f.anim.Step(seq0, frame0, cycles[2 * seq0], NowMs());
  if (p.cycle < 0 || p.frame < 0 || p.frame >= cycles[2 * p.cycle]) return g_orig(sprite, pt, size, a4, a5, a6, rect);
  ++g_stats.smooth;
  if (p.frame % smooth::kTween) ++g_stats.between;
  g_stats.step_ms = f.anim.step_ms();
  seq = static_cast<uint16_t>(p.cycle);
  frame = static_cast<uint16_t>(p.frame);
  At<uint64_t>(cell + sym::kOffCellCurFrame) = 0;  // the draw looks its frame up again
  const uint64_t r = g_orig(sprite, pt, size, a4, a5, a6, rect);
  At<uint64_t>(cell + sym::kOffCellCurFrame) = 0;
  seq = seq0;
  frame = frame0;
  return r;
}

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

}  // namespace

bool InstallFaceTween() {
  const sym::Symbol* demand = Find(sym::kRvaCResDemand);
  const sym::Symbol* render = Find(sym::kRvaRenderPortraitPst);
  if (!demand || !render || !CheckSymbol(*demand) || !CheckSymbol(*render)) {
    Log("smooth: portrait draw differs from the manifest; faces stay as they are");
    return false;
  }
  g_demand = reinterpret_cast<DemandFn>(sym::kImageBase + sym::kRvaCResDemand);
  const uint64_t t = InlineHook(*render, sizeof(sym::kRenderPortraitPstBytes), reinterpret_cast<void*>(&RenderDetour));
  if (!t) return false;
  g_orig = reinterpret_cast<RenderFn>(t);
  g_stats.installed = true;
  return true;
}

void SetFaceTweenOn(bool on) { g_stats.on = on; }
FaceStats FaceTweenState() { return g_stats; }

}  // namespace pstf::engine
