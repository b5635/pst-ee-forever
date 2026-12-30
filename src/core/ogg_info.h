// SPDX-License-Identifier: GPL-2.0-or-later
// How much sound an Ogg Vorbis file holds, from its first and last page (no decoding), and a fingerprint of a file.
// Pure: tests/unit/test_perf.cpp.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace pstf {

struct OggInfo {
  int channels = 0;
  uint32_t rate = 0;
  uint64_t samples = 0;  // per channel
  uint64_t PcmBytes() const { return samples * uint64_t(channels) * 2; }  // 16 bit, as the engine decodes it
};

// False when it is not one plain Ogg Vorbis stream.
inline bool ReadOggInfo(const uint8_t* d, size_t n, OggInfo* out) {
  if (!d || n < 58 || std::memcmp(d, "OggS", 4) != 0) return false;
  const size_t head = 27 + size_t(d[26]);  // the page header and its segment table
  if (head + 30 > n || std::memcmp(d + head, "\x01vorbis", 7) != 0) return false;
  out->channels = d[head + 11];
  std::memcpy(&out->rate, d + head + 12, 4);
  for (size_t i = n - 27 + 1; i-- > 0;) {
    if (d[i] != 'O' || std::memcmp(d + i, "OggS", 4) != 0) continue;
    if (std::memcmp(d + i + 14, d + 14, 4) != 0) return false;  // another stream's page: chained files are left alone
    int64_t samples = 0;
    std::memcpy(&samples, d + i + 6, 8);
    if (samples <= 0) return false;
    out->samples = uint64_t(samples);
    return out->channels >= 1 && out->channels <= 2 && out->rate > 0;
  }
  return false;
}

// Length and 64 bytes each from the start, the middle and the end (the last page's checksum is among them).
inline uint64_t FileMark(const uint8_t* d, size_t n) {
  if (!d || n < 192) return 0;
  uint64_t h = 1469598103934665603ull ^ n;
  for (const uint8_t* p : {d, d + n / 2, d + n - 64})
    for (int i = 0; i < 64; ++i) h = (h ^ p[i]) * 1099511628211ull;
  return h ? h : 1;
}

}  // namespace pstf
