// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/turning.h"

#include "core/log.h"
#include "core/patch.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

using RandFn = int(__cdecl*)();
using TurnFn = int(__fastcall*)(uint64_t priest, uint64_t undead);
RandFn g_rand = nullptr;
int g_force = -1, g_given = 0;

int __cdecl RandDetour() { return g_given = g_force >= 0 ? g_force : g_rand(); }

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

}  // namespace

bool InstallTurning() {
  if (g_rand) return true;
  for (uint32_t r : {sym::kRvaTryToTurn, sym::kRvaTurnRandCall}) {
    const sym::Symbol* s = Find(r);
    if (!s || !CheckSymbol(*s)) return false;
  }
  g_rand = reinterpret_cast<RandFn>(RedirectCall(*Find(sym::kRvaTurnRandCall), reinterpret_cast<void*>(&RandDetour)));
  if (!g_rand) Log("turning: the roll inside TryToTurn could not be redirected");
  return g_rand != nullptr;
}

bool TryToTurn(int32_t priest, int32_t undead, int force, int* rand) {
  const uint64_t p = g_rand ? LookupSprite(priest) : 0, u = p ? LookupSprite(undead) : 0;
  if (!u) return false;
  g_force = force;
  const bool done = reinterpret_cast<TurnFn>(sym::kImageBase + sym::kRvaTryToTurn)(p, u) != 0;
  g_force = -1;
  *rand = g_given;
  return done;
}

int TurnReachPx(int32_t priest) {
  const uint64_t p = LookupSprite(priest);
  return p ? *reinterpret_cast<const volatile uint8_t*>(p + sym::kOffSpriteVisualRange) * 16 : 0;
}

}  // namespace pstf::engine
