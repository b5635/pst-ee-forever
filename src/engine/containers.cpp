// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/containers.h"

#include "core/log.h"
#include "core/patch.h"
#include "engine/sprite_ptr.h"
#include "engine/sprites.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

using OutlineFn = uint64_t(__fastcall*)(uint64_t infinity, uint64_t pts, uint64_t n, uint64_t rect, uint32_t color);

OutlineFn g_orig = nullptr;
ContainerColorFn g_fn = nullptr;
ContainerOutlineStats g_stats;
bool g_hover = false;                     // a container under the real cursor this frame
int32_t g_hover_id = -1;
int g_hover_items = -1;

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
      // The engine's pick (CGameArea +0x244) holds the id under the real cursor: a container whose id matches it
      // is the one hovered (the comparison CGameContainer::Render itself makes, lin 1CADC0 this+0x48 vs area+0x244).
      const uint64_t areap = R<uint64_t>(box + 0x18);  // CGameObject's area (Render reads *(this+3))
      if (PlausiblePtr(areap) && R<int32_t>(areap + sym::kOffAreaPickId) == id) {
        g_hover = true;
        g_hover_id = id;
        g_hover_items = items;
      }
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

std::string GroundItems() {
  std::string out;
  for (const ObjectInfo& o : AllObjects()) {
    if (o.type != sym::kObjTypeContainer) continue;
    const uint64_t box = LookupObject(o.id);
    if (!PlausiblePtr(box) || R<uint16_t>(box + sym::kOffContainerType) != 4) continue;
    uint64_t node = R<uint64_t>(box + sym::kOffContainerItems);
    for (int guard = 0; PlausiblePtr(node) && guard < 4096; ++guard) {
      if (const uint64_t item = R<uint64_t>(node + 0x10); PlausiblePtr(item)) {
        if (!out.empty()) out += ' ';
        for (int i = 0; i < 8; ++i) {
          const char c = R<char>(item + sym::kOffItemRes + i);
          if (c < 0x21 || c > 0x7E) break;
          out += c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
        }
      }
      node = R<uint64_t>(node);
    }
  }
  return out;
}

bool InstallContainerOutline(ContainerColorFn fn) {
  if (g_orig) {
    g_fn = fn;
    return true;
  }
#ifdef PSTF_LINUX_GAME  // one call for each colour there
  static constexpr uint32_t kCalls[] = {sym::kRvaContainerOutlineCall, sym::kRvaContainerOutlineCall2, sym::kRvaContainerOutlineCall3};
#else
  static constexpr uint32_t kCalls[] = {sym::kRvaContainerOutlineCall};
#endif
  for (const uint32_t rva : kCalls) {
    const sym::Symbol* s = Find(rva);
    if (!s || !CheckSymbol(*s)) return false;
  }
  uint64_t t = 0;
  for (const uint32_t rva : kCalls) {
    t = RedirectCall(*Find(rva), reinterpret_cast<void*>(&Detour));
    if (!t) return false;
  }
  if (t != sym::kVaInfinityOutlinePoly)  // another mod's hook in between: called through
    Log("containers: outline call went to %llX, not CInfinity::OutlinePoly; calling it", static_cast<unsigned long long>(t));
  g_orig = reinterpret_cast<OutlineFn>(t);
  g_fn = fn;
  return true;
}

ContainerOutlineStats ContainerOutline() { return g_stats; }

bool TakeHoveredContainer(int32_t* id, int* items) {
  const bool had = g_hover;
  g_hover = false;
  if (id) *id = g_hover_id;
  if (items) *items = g_hover_items;
  return had;
}

}  // namespace pstf::engine
