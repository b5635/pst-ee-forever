// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/rest.h"

#include "core/log.h"
#include "core/patch.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

using CanRestFn = int64_t(__fastcall*)(void* game, uint32_t* strref, char a3);
CanRestFn g_can_rest = nullptr;
uint32_t g_refused = 0;

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

int64_t __fastcall HookCanRest(void* game, uint32_t* strref, char a3) {
  const int64_t r = g_can_rest(game, strref, a3);
  g_refused = static_cast<int32_t>(r) == 0 && strref ? *strref : 0;
  return r;
}

}  // namespace

bool InstallRestWatch() {
  if (g_can_rest) return true;
  const sym::Symbol* s = Find(sym::kRvaCanRestParty);
  if (!s || !CheckSymbol(*s) || !PassTimeAvailable()) return false;
  const uint64_t a = InlineHook(*s, sym::kCanRestCopy, reinterpret_cast<void*>(&HookCanRest));
  if (!a) return false;
  g_can_rest = reinterpret_cast<CanRestFn>(a);
  return true;
}

uint32_t TakeRestRefusal() {
  const uint32_t r = g_refused;
  g_refused = 0;
  return r;
}

bool PassTimeAvailable() {
  static const bool ok = [] {
    const sym::Symbol* s = Find(sym::kRvaAddCurrentTime);
    return s && CheckSymbol(*s);
  }();
  return ok;
}

bool PassWorldTime(uint32_t ticks) {
  const uint64_t g = PassTimeAvailable() ? GameObject() : 0;
  if (!g || ticks <= sym::kAddTimeMin) return false;  // the engine ignores less
  using AddFn = void(__fastcall*)(uint64_t, uint32_t);
  reinterpret_cast<AddFn>(sym::kImageBase + sym::kRvaAddCurrentTime)(g + sym::kOffGameWorldTimer, ticks);
  return true;
}

}  // namespace pstf::engine
