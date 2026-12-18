// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/containers.h"

#include "core/log.h"
#include "core/patch.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

using OutlineFn = uint64_t(__fastcall*)(uint64_t infinity, uint64_t pts, uint64_t n, uint64_t rect, uint32_t color);

OutlineFn g_orig = nullptr;
ContainerColorFn g_fn = nullptr;
ContainerOutlineStats g_stats;

template <class T>
T R(uint64_t a) {
  return *reinterpret_cast<const volatile T*>(a);
}

int CountItems(uint64_t box) {
  int n = 0;
  uint64_t node = R<uint64_t>(box + sym::kOffContainerItems);
  for (int guard = 0; node && guard < 4096; ++guard) {
    if (!PlausiblePtr(node)) return -1;
    if (R<uint64_t>(node + 0x10)) ++n;  // a node with an item (GetNumTrueItems)
    node = R<uint64_t>(node);
  }
  return n;
}

// r9 at this call site is lea [container + 0x538]: the container itself is rect - 0x538.
uint64_t __fastcall Detour(uint64_t infinity, uint64_t pts, uint64_t n, uint64_t rect, uint32_t color) {
  const uint64_t box = rect - sym::kOffContainerOutlineRect;
  uint32_t want = color;
  if (g_fn && PlausiblePtr(box)) {
    const int items = CountItems(box);
    if (items >= 0) {
      const int32_t id = R<int32_t>(box + 0x48);  // CGameObject id (Render compares this+0x48 with the hovered id)
      want = g_fn(id, color, items, R<uint16_t>(box + sym::kOffContainerType) == 4);
      ++g_stats.calls;
      if (want != color) ++g_stats.changed;
      g_stats.last_id = id;
      g_stats.last_items = items;
      g_stats.last_engine = color;
      g_stats.last_color = want;
    }
  }
  return g_orig(infinity, pts, n, rect, want);
}

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

}  // namespace

bool InstallContainerOutline(ContainerColorFn fn) {
  if (g_orig) {
    g_fn = fn;
    return true;
  }
  const sym::Symbol* s = Find(sym::kRvaContainerOutlineCall);
  if (!s || !CheckSymbol(*s)) return false;
  const uint64_t t = RedirectCall(*s, reinterpret_cast<void*>(&Detour));
  if (!t) return false;
  if (t != sym::kVaInfinityOutlinePoly)  // another mod's hook in between: called through
    Log("containers: outline call went to %llX, not CInfinity::OutlinePoly; calling it", static_cast<unsigned long long>(t));
  g_orig = reinterpret_cast<OutlineFn>(t);
  g_fn = fn;
  return true;
}

ContainerOutlineStats ContainerOutline() { return g_stats; }

}  // namespace pstf::engine
