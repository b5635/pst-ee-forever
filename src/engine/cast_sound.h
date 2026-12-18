// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: a creature starts and releases a spell (CGameSprite::ApplyCastingEffect / ApplyCastingEffectPost,
// symbols.h "spell chants"). Game thread only; callers get ids and plain values.
#pragma once
#include <cstdint>

#include "engine/sound.h"

namespace pstf::engine {

struct CastStart {
  int32_t id = -1;
  char spell[9] = {};    // SPL resref
  int graphic = 0;       // SPL casting graphic (+0x22)
  int caster_type = 0;   // SPL type (+0x1C): 1 wizard, 2 priest, 4 innate
  int casting_time = 0;  // CDerivedStats::GetCastingTime of the ability's speed, as the engine reckons it
  int gender = 0;        // GENDER.IDS (CRE 0x275, what the Gender() trigger tests: sprite +0x45)
  int32_t voices[3] = {};  // its own casting lines (soundset strrefs the engine plays at a cast start, +0x630)
};

// After the engine's own ApplyCastingEffect: fill `chant` (a WAV resref) and return true to play it at the caster on
// the casting channel; `played` then gets its handle (ms 0 = it did not play). `released` runs when the spell goes off,
// before the engine's ApplyCastingEffectPost.
using CastStartFn = bool (*)(const CastStart& c, char chant[9]);
using CastPlayedFn = void (*)(const CastStart& c, const char* chant, const SoundHandle& h, uint32_t ms);
using CastReleaseFn = void (*)(int32_t id);
bool InstallCastHooks(CastStartFn start, CastPlayedFn played, CastReleaseFn released);

}  // namespace pstf::engine
