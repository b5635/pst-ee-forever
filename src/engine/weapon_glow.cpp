// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/weapon_glow.h"

#include "core/log.h"
#include "core/patch.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

using ApplyFn = void(__fastcall*)(uint64_t list, uint64_t sprite);
using ClearFn = void(__fastcall*)(uint64_t anim);
using EffectFn = void(__fastcall*)(uint64_t anim, uint8_t type, uint8_t range, uint32_t colour, uint8_t period);
using WeaponFn = void(__fastcall*)(uint64_t anim, int32_t on);

ApplyFn g_apply = nullptr;
bool g_on = true;
uint64_t g_lit = 0;

template <typename T>
T At(uint64_t p, uint32_t off) { return *reinterpret_cast<const T*>(p + off); }
template <typename F>
F Virtual(uint64_t obj, uint32_t slot) { return reinterpret_cast<F>(At<uint64_t>(At<uint64_t>(obj, 0), slot)); }

// CColorEffects::Apply (win 14015AB80) with the marked entries told apart.
void __fastcall ApplyDetour(uint64_t list, uint64_t sprite) {
  const uint64_t anim = PlausiblePtr(sprite) ? At<uint64_t>(sprite, sym::kOffSpriteAnim) : 0;
  if (!g_on || !PlausiblePtr(anim)) return g_apply(list, sprite);
  Virtual<ClearFn>(anim, sym::kVtAnimClearColours)(anim);
  for (uint64_t node = At<uint64_t>(list, 8); PlausiblePtr(node); node = At<uint64_t>(node, 0)) {
    const uint64_t e = At<uint64_t>(node, 0x10);
    if (!PlausiblePtr(e)) continue;
    if (IsWeaponGlow(At<uint8_t>(e, 1))) {
      Virtual<WeaponFn>(anim, sym::kVtAnimWeaponGlow)(anim, 1);
      if (g_lit++ == 0) Log("mp: another player's creature carries a glowing weapon: only the weapon is lit");
    } else {
      Virtual<EffectFn>(anim, sym::kVtAnimColourEffect)(anim, At<uint8_t>(e, 0), At<uint8_t>(e, 1), At<uint32_t>(e, 4), At<uint8_t>(e, 8));
    }
  }
}

}  // namespace

bool InstallWeaponGlow() {
  const sym::Symbol *mark = nullptr, *call = nullptr;
  for (const auto& s : sym::kAll) {
    if (s.rva == sym::kRvaWeaponGlowMark) mark = &s;
    if (s.rva == sym::kRvaColourListApply) call = &s;
  }
  if (g_apply) return true;
  if (mark && call && CheckSymbol(*mark)) g_apply = reinterpret_cast<ApplyFn>(RedirectCall(*call, reinterpret_cast<void*>(&ApplyDetour)));
  const bool ok = g_apply && PatchCode(*mark, kWeaponGlowMarkNew, sizeof(kWeaponGlowMarkNew));
  Log("mp: glowing weapons of other players' creatures %s", ok ? "installed" : "not installed (the engine's code differs)");
  return ok;
}

void WeaponGlow(int set, bool* on, uint64_t* n) {
  if (set >= 0) g_on = set != 0;
  *on = g_on && g_apply, *n = g_lit;
}

}  // namespace pstf::engine
