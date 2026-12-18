// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/cast_sound.h"

#include <cstring>

#include "core/log.h"
#include "core/patch.h"
#include "engine/sprite_ptr.h"
#include "engine/sprites.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

template <class T>
T R(uint64_t va) {
  return *reinterpret_cast<const volatile T*>(va);
}

using ApplyCastingFn = uint64_t(__fastcall*)(uint64_t sprite, uint64_t spell, uint64_t ability, uint64_t point,
                                             uint64_t target);
using ApplyPostFn = uint64_t(__fastcall*)(uint64_t sprite, uint64_t spell, uint64_t ability);
using CastingTimeFn = int16_t(__fastcall*)(uint64_t stats, int speed);
using SpellWordFn = uint16_t(__fastcall*)(uint64_t spell);

ApplyCastingFn g_apply = nullptr;
ApplyPostFn g_post = nullptr;
CastStartFn g_start = nullptr;
CastPlayedFn g_played = nullptr;
CastReleaseFn g_released = nullptr;

// The ability points into the SPL resource's data (extended headers at 0x72 + 0x28 n: 2-byte aligned), so the
// 8-aligned heap test of PlausiblePtr does not fit it.
bool UserPtr(uint64_t p) { return p >= 0x10000 && p < 0x00007FFFFFFF0000ull; }

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

// The 5th argument (the target sprite) is on the stack: a 5-argument detour passes it on unchanged.
uint64_t __fastcall ApplyCastingDetour(uint64_t sprite, uint64_t spell, uint64_t ability, uint64_t point,
                                       uint64_t target) {
  const uint64_t r = g_apply(sprite, spell, ability, point, target);
  if (!g_start || !PlausiblePtr(sprite) || !PlausiblePtr(spell) || !UserPtr(ability)) return r;
  CastStart c;
  c.id = SpriteIdOf(reinterpret_cast<const void*>(sprite));
  for (int i = 0; i < 8; ++i) {
    const char ch = R<char>(spell + sym::kOffSpellResRef + i);
    if (!ch) break;
    c.spell[i] = ch;
  }
  c.graphic = reinterpret_cast<SpellWordFn>(Va(sym::kRvaSpellAnimType))(spell);
  c.caster_type = reinterpret_cast<SpellWordFn>(Va(sym::kRvaSpellCasterType))(spell);
  // the engine's own pick of the derived stats (win 1403FB715..1403FB734)
  const uint64_t stats =
      sprite + (R<int32_t>(sprite + sym::kOffSpriteStatsSel) != 0 ? sym::kOffSpriteStatsA : sym::kOffSpriteStatsB);
  c.casting_time =
      reinterpret_cast<CastingTimeFn>(Va(sym::kRvaGetCastingTime))(stats, R<int16_t>(ability + sym::kOffAbilitySpeed));
  c.gender = R<uint8_t>(sprite + sym::kOffSpriteGender);
  for (int i = 0; i < 3; ++i) c.voices[i] = R<int32_t>(sprite + sym::kOffSpriteCastVoices + 4 * i);
  char chant[9] = {};
  if (!g_start(c, chant) || !chant[0]) return r;
  const int xyz[3] = {R<int32_t>(sprite + sym::kOffSpritePos), R<int32_t>(sprite + sym::kOffSpritePos + 4),
                      R<int32_t>(sprite + sym::kOffSpritePos + 8)};
  SoundHandle h;
  const uint32_t ms = PlaySoundFileAt(chant, sym::kChannelCasting, R<uint64_t>(sprite + sym::kOffSpriteArea), xyz, &h);
  if (g_played) g_played(c, chant, h, ms);
  return r;
}

uint64_t __fastcall ApplyPostDetour(uint64_t sprite, uint64_t spell, uint64_t ability) {
  if (g_released && PlausiblePtr(sprite) && UserPtr(spell) && UserPtr(ability)) g_released(SpriteIdOf(reinterpret_cast<const void*>(sprite)));
  return g_post(sprite, spell, ability);
}

}  // namespace

bool InstallCastHooks(CastStartFn start, CastPlayedFn played, CastReleaseFn released) {
  g_start = start, g_played = played, g_released = released;
  if (g_apply && g_post) return true;
  for (uint32_t rva : {sym::kRvaGetCastingTime, sym::kRvaSpellAnimType, sym::kRvaSpellCasterType}) {
    const sym::Symbol* s = Find(rva);
    if (!s || !CheckSymbol(*s)) return false;
  }
  if (!PlayAtAvailable()) return false;
  const sym::Symbol* a = Find(sym::kRvaApplyCasting);
  const sym::Symbol* p = Find(sym::kRvaApplyCastingPost);
  if (!a || !p || !CheckSymbol(*a) || !CheckSymbol(*p)) return false;
  const uint64_t ta = InlineHook(*a, sym::kApplyCastingCopy, reinterpret_cast<void*>(&ApplyCastingDetour));
  if (!ta) return false;
  g_apply = reinterpret_cast<ApplyCastingFn>(ta);
  const uint64_t tp = InlineHook(*p, sym::kApplyCastingPostCopy, reinterpret_cast<void*>(&ApplyPostDetour));
  if (!tp) {
    Log("sound: ApplyCastingEffectPost hook failed: chants would not stop when the spell goes off");
    g_start = nullptr;  // the start hook stays in place but plays nothing
    return false;
  }
  g_post = reinterpret_cast<ApplyPostFn>(tp);
  return true;
}

}  // namespace pstf::engine
