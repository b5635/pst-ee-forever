// SPDX-License-Identifier: GPL-2.0-or-later
// A plain PCM .wav (pure): what the mod's own sound files are.
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

namespace pstf {

struct WavPcm {
  int channels = 0, bits = 0, rate = 0;
  const uint8_t* data = nullptr;  // inside the file's bytes
  uint32_t size = 0;              // whole frames
};

// False when the bytes are not PCM with one or two channels of 8 or 16 bits.
inline bool ParseWav(const std::vector<uint8_t>& f, WavPcm* out) {
  auto u16 = [&](size_t at) { uint16_t v; std::memcpy(&v, f.data() + at, 2); return v; };
  auto u32 = [&](size_t at) { uint32_t v; std::memcpy(&v, f.data() + at, 4); return v; };
  if (f.size() < 12 || std::memcmp(f.data(), "RIFF", 4) != 0 || std::memcmp(f.data() + 8, "WAVE", 4) != 0) return false;
  WavPcm w;
  bool pcm = false;
  for (size_t at = 12; at + 8 <= f.size();) {
    const uint32_t n = u32(at + 4);
    const size_t body = at + 8, room = f.size() - body;
    if (std::memcmp(f.data() + at, "fmt ", 4) == 0 && n >= 16 && room >= 16) {
      const uint16_t tag = u16(body);
      pcm = tag == 1 || (tag == 0xFFFE && n >= 26 && room >= 26 && u16(body + 24) == 1);
      w.channels = u16(body + 2), w.rate = static_cast<int>(u32(body + 4)), w.bits = u16(body + 14);
    } else if (std::memcmp(f.data() + at, "data", 4) == 0) {
      w.data = f.data() + body;
      w.size = static_cast<uint32_t>(n < room ? n : room);
      break;
    }
    if (n >= room) break;
    at = body + n + (n & 1);
  }
  if (!pcm || !w.data || w.rate <= 0 || w.channels < 1 || w.channels > 2 || (w.bits != 8 && w.bits != 16)) return false;
  w.size -= w.size % static_cast<uint32_t>(w.channels * w.bits / 8);
  *out = w;
  return w.size > 0;
}

}  // namespace pstf
