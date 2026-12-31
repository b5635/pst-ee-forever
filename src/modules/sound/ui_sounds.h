// SPDX-License-Identifier: GPL-2.0-or-later
// The mod's own interface sounds (ui_sound_logic.h) through the game's sound mixer, on the interface channel: the game's
// volume sliders reach them as they reach the game's own button clicks. Shared by the Windows and the Linux library.
#pragma once
#include <cstdint>

#include "modules/sound/ui_sound_logic.h"

namespace pstf::sound {

// Starts the sound and returns at once. One plays at a time in each slot (UiSoundSlot): a new one stops the one still
// playing there (a skipped roll's sound replaces the full one). False = it did not play: the engine's sound functions differ from the manifest, the resource is
// missing from override\ (logged once per sound), or every voice is busy with something more important.
bool PlayUiSound(UiSound s);

struct UiSoundStats {
  uint64_t played = 0, failed = 0;
  char last[9] = {};   // resref of the last one asked for
  float gain = -1;     // the volume the game gave the last one that played (its sliders included)
};
UiSoundStats UiSoundState();

void RegisterUiSoundProbes();  // PSTF_UiSound, PSTF_ChannelGain

}  // namespace pstf::sound
