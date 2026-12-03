// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/patch_math.h"

#include <cstring>

namespace pstf {

std::optional<uint64_t> Rel32Target(uint64_t site, const uint8_t insn[5]) {
  if (insn[0] != 0xE8 && insn[0] != 0xE9) return std::nullopt;
  int32_t rel;
  std::memcpy(&rel, insn + 1, 4);
  return site + 5 + static_cast<int64_t>(rel);
}

std::optional<int32_t> Rel32For(uint64_t site, uint64_t target) {
  const int64_t d = static_cast<int64_t>(target - (site + 5));
  if (d < INT32_MIN || d > INT32_MAX) return std::nullopt;
  return static_cast<int32_t>(d);
}

void WriteAbsJmp(uint8_t out[kAbsJmpLen], uint64_t target) {
  out[0] = 0xFF;
  out[1] = 0x25;
  out[2] = out[3] = out[4] = out[5] = 0;
  std::memcpy(out + 6, &target, 8);
}

bool BytesEqual(const uint8_t* a, const uint8_t* b, size_t n) { return std::memcmp(a, b, n) == 0; }

int ForeignJump(uint64_t va, const uint8_t* code, const uint8_t* want, size_t n, uint64_t* target) {
  size_t k = 0;
  while (k < n && code[k] == want[k]) ++k;
  // The jump's own bytes may start like the manifest's: look back over a jump's length too.
  for (size_t at = k > 11 ? k - 11 : 0; at <= k && at < n; ++at) {
    const uint8_t* p = code + at;
    int32_t rel = 0;
    uint64_t to = 0;
    size_t len = 0;
    if (p[0] == 0xE9) {
      std::memcpy(&rel, p + 1, 4);
      to = va + at + 5 + static_cast<int64_t>(rel), len = 5;
    } else if (p[0] == 0xFF && p[1] == 0x25) {
      std::memcpy(&rel, p + 2, 4);
      to = va + at + 6 + static_cast<int64_t>(rel), len = 6;
    } else if (p[0] == 0x48 && p[1] == 0xB8 && p[10] == 0xFF && p[11] == 0xE0) {
      std::memcpy(&to, p + 2, 8);
      len = 12;
    }
    if (len && at + len > k) {  // it covers the byte that differs
      if (target) *target = to;
      return static_cast<int>(at);
    }
  }
  return -1;
}

}  // namespace pstf
