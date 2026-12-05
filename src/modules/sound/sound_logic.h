// SPDX-License-Identifier: GPL-2.0-or-later
// Pure rules for the sound voice limit (unit-tested, no engine access).
#pragma once
#include <array>
#include <cstdint>

namespace pstf::sound {

// The most we ask for: OpenAL on Windows hands out 256 sources, and the music and the movies need theirs too.
constexpr int kMaxVoices = 240;

// [sound] max_voices -> the number the mixer starts with; 0 = leave the engine's 12 (8 after world map travel).
constexpr int VoiceLimit(int ini) { return ini <= 0 ? 0 : ini > kMaxVoices ? kMaxVoices : ini; }

// mov edx, imm32: the voice count both callers pass to CSoundMixer::Initialize.
constexpr std::array<uint8_t, 5> MovEdx(uint32_t v) {
  return {0xBA, static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v >> 16),
          static_cast<uint8_t>(v >> 24)};
}

}  // namespace pstf::sound
