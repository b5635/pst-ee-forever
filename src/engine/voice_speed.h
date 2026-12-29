// SPDX-License-Identifier: GPL-2.0-or-later
// [voice] speed: a voice line's samples are made shorter right before it plays (rules and method: modules/voice/voice_speed_logic.h).
// The engine decodes a sound, hands OpenAL the samples (alBufferData) and calls CSoundMixerImp::AddSound right before
// alSourcePlay, all in CSoundImp::ExclusivePlay (win 140494765..140494829). We keep a copy of the samples of the last
// upload, and in AddSound, where the sound's channel is known, a voice line's buffer gets the shorter ones. The buffer and
// the source stay the engine's own, so everything that follows a sound (the mixer, its end, cuts, ducking, a held line) sees an
// ordinary sound that is shorter. No engine code is changed but the AddSound hook; alBufferData is taken in the import table.
#pragma once
#include <cstdint>

namespace pstf::engine {

bool InstallVoiceSpeed();       // hooks, once; false = something differs, nothing is sped up
void SetVoiceSpeed(int percent);  // 100 = as recorded: nothing is read or changed. Counts from the next line on
int VoiceSpeed();                 // the speed lines get now: 100 while the hooks are not in

struct VoiceSpeedStats {
  bool installed = false;
  uint64_t sped = 0;    // lines made shorter
  uint64_t unseen = 0;  // voice lines whose samples we did not see: played as recorded
  uint64_t failed = 0;  // OpenAL refused the shorter ones: played as recorded
  uint32_t from_ms = 0, to_ms = 0;  // the last line's length, before and after
  double work_ms = 0;               // time the last one took
};
VoiceSpeedStats VoiceSpeedState();

}  // namespace pstf::engine
