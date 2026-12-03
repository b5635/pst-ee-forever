// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/hires/sprite_file.h"

#include <algorithm>
#include <cstring>

namespace pstf::hires {
namespace {
template <class T>
T Rd(const uint8_t* b, size_t o) {
  T v;
  std::memcpy(&v, b + o, sizeof v);
  return v;
}
}  // namespace

size_t HdsTablesSize(const uint8_t* b, size_t n) {
  if (n < kHdsHeader || std::memcmp(b, "HDS1", 4) != 0) return 0;
  if (Rd<uint16_t>(b, 4) != 1 && Rd<uint16_t>(b, 4) != 2) return 0;
  const uint64_t nf = Rd<uint16_t>(b, 8), nc = Rd<uint16_t>(b, 10);
  const uint64_t ends[3] = {Rd<uint32_t>(b, 12) + nf * 16, Rd<uint32_t>(b, 16) + nc * 4,
                            Rd<uint32_t>(b, 20) + uint64_t(Rd<uint32_t>(b, 24)) * 2};
  const uint64_t end = std::max({ends[0], ends[1], ends[2], uint64_t(kHdsHeader)});
  return end > (4u << 20) ? 0 : size_t(end);  // 65535 frames + cycles + lookup stay far below 4 MB
}

bool ParseHds(const std::vector<uint8_t>& b, uint64_t file_size, HdsFile* out) {
  const size_t need = HdsTablesSize(b.data(), b.size());
  if (!need || b.size() < need) return false;
  HdsFile f;
  f.scale = b[6];
  f.margin = b[7];
  f.regions = b[4] == 2;
  if (f.scale < 2 || f.scale > 8 || f.margin > 8) return false;
  const size_t nf = Rd<uint16_t>(b.data(), 8), nc = Rd<uint16_t>(b.data(), 10), of = Rd<uint32_t>(b.data(), 12),
               oc = Rd<uint32_t>(b.data(), 16), ol = Rd<uint32_t>(b.data(), 20), nl = Rd<uint32_t>(b.data(), 24);
  for (size_t i = 0; i < nf; ++i) {
    const size_t o = of + i * 16;
    HdsFrame r;
    r.w = Rd<uint16_t>(b.data(), o);
    r.h = Rd<uint16_t>(b.data(), o + 2);
    r.cx = Rd<int16_t>(b.data(), o + 4);
    r.cy = Rd<int16_t>(b.data(), o + 6);
    r.offset = Rd<uint32_t>(b.data(), o + 8);
    r.size = Rd<uint32_t>(b.data(), o + 12);
    if (r.w > 1024 || r.h > 1024 || (r.size && uint64_t(r.offset) + r.size > file_size)) return false;
    f.frames.push_back(r);
  }
  for (size_t i = 0; i < nc; ++i) {
    f.cycle_count.push_back(Rd<uint16_t>(b.data(), oc + i * 4));
    f.cycle_first.push_back(Rd<uint16_t>(b.data(), oc + i * 4 + 2));
  }
  for (size_t i = 0; i < nl; ++i) f.lookup.push_back(Rd<uint16_t>(b.data(), ol + i * 2));
  *out = std::move(f);
  return true;
}

int HdsFile::FrameIndex(int cycle, int frame) const {
  if (cycle < 0 || size_t(cycle) >= cycle_count.size() || frame < 0 || frame >= cycle_count[size_t(cycle)]) return -1;
  const size_t li = size_t(cycle_first[size_t(cycle)]) + size_t(frame);
  if (li >= lookup.size() || lookup[li] >= frames.size()) return -1;
  return lookup[li];
}

}  // namespace pstf::hires
