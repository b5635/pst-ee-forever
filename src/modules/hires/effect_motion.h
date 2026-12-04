// SPDX-License-Identifier: GPL-2.0-or-later
// Live in-between pictures for spell effects ([smooth] effects). Pure logic (tests/unit/test_hires.cpp).
//
// <BAM>.HDM (tools/hires/effects.py motion), little endian: char[4] "HDM1", u16 version 1, u16 pair count, u32 CRC-32 of the BAM,
// u32 0; then per pair of frame entries that follow each other in a cycle (24 bytes, sorted by a, b): u16 a, u16 b, i16 x, i16 y
// (the map's top left from the anchor, x1 px), u16 w, u16 h, u16 scale (1/16 px), u16 0, u32 offset, u32 size of a zstd or zlib stream.
// A stream is w * h RGBA8 texels, one per x1 pixel, 128 = 0, +-127 = +-scale px. At time t (0 = a, 1 = b) the picture at p is
// (1 - t) * a(p + t * rg) + t * b(p + (1 - t) * ba).
//
// The engine steps an effect's picture once every tick or two. What is drawn is the way from the last picture to the new one, so
// one step late, like the walkers' positions (smooth_logic.h). Nothing the game decides depends on it.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace pstf::hires {

struct MotionPair {
  uint16_t a = 0, b = 0;
  int16_t x = 0, y = 0;
  uint16_t w = 0, h = 0, scale = 0, zero = 0;
  uint32_t offset = 0, size = 0;
};
static_assert(sizeof(MotionPair) == 24, "as in the file");
constexpr size_t kHdmHeader = 16;

// Bytes of the header and the table; 0 = not a motion file. `n` >= kHdmHeader.
inline size_t HdmTableSize(const uint8_t* b, size_t n) {
  uint16_t v[2];
  if (n < kHdmHeader || std::memcmp(b, "HDM1", 4) != 0) return 0;
  std::memcpy(v, b + 4, 4);
  return v[0] == 1 ? kHdmHeader + size_t(v[1]) * sizeof(MotionPair) : 0;
}

inline bool ParseHdm(const std::vector<uint8_t>& b, uint64_t file_size, std::vector<MotionPair>* out) {
  const size_t need = HdmTableSize(b.data(), b.size());
  if (!need || b.size() < need) return false;
  std::vector<MotionPair> p((need - kHdmHeader) / sizeof(MotionPair));
  if (!p.empty()) std::memcpy(p.data(), b.data() + kHdmHeader, need - kHdmHeader);
  for (size_t i = 0; i < p.size(); ++i) {
    if (!p[i].w || !p[i].h || p[i].w > 1024 || p[i].h > 1024 || uint64_t(p[i].offset) + p[i].size > file_size) return false;
    if (i && !(p[i - 1].a < p[i].a || (p[i - 1].a == p[i].a && p[i - 1].b < p[i].b))) return false;
  }
  *out = std::move(p);
  return true;
}

inline int FindPair(const std::vector<MotionPair>& p, int a, int b) {
  const auto it = std::lower_bound(p.begin(), p.end(), a * 65536 + b, [](const MotionPair& m, int k) { return m.a * 65536 + m.b < k; });
  return it != p.end() && it->a == a && it->b == b ? int(it - p.begin()) : -1;
}

// One effect on screen (one engine cell): which two of its pictures are shown, and where between them. The engine steps some
// effects unevenly (Spiritual Hammer: a picture after 1, 3, 1, 3 .. ticks), so every picture gets a place on an even clock, and
// the clock is read as far behind as the next picture can be late.
class EffectClock {
 public:
  struct Pos {
    int from = -1, to = -1;  // frame entries; from -1 = just the engine's picture
    float t = 1;             // 0 = from, 1 = to
  };
  // frame = its frame entry now, tick + alpha = world updates so far and the part of the next one, draw = drawn-frame counter.
  Pos Step(int frame, uint64_t tick, float alpha, uint64_t draw) {
    if (frame != frame_) {
      if (frame_ >= 0 && draw == draw_) shared_ = true;  // one cell draws several pictures a frame: no single motion
      const uint64_t gap = tick - at_;
      if (frame_ < 0 || gap > kMaxSpan) {  // the first one, or it stood: a pause, not a slow motion
        n_ = gaps_ = 0;
        delay_ = late_ = shown_ = 0;
        Add(frame, double(tick));
      } else {
        gap_[gaps_++ % 4] = int(gap);
        const int k = gaps_ >= 4 ? 4 : gaps_ >= 2 ? 2 : 1;  // an even number: short and long steps alternate
        double step = 0;
        for (int i = 1; i <= k; ++i) step += gap_[(gaps_ - i) % 4];
        step = std::max(step / k, 1.0);
        const double even = time_[(n_ - 1) % kKeep] + step, at = even + 0.25 * (double(tick) - even);
        Add(frame, at);
        late_ = std::max(0.98 * late_, double(tick) - at);
        delay_ = step + late_;
      }
      frame_ = frame;
      at_ = tick;
    }
    draw_ = draw;
    if (shared_ || n_ < 2) return {};
    const double x = double(tick) + double(alpha) - delay_;
    const int first = std::max(0, n_ - kKeep);
    int k = n_ - 1;
    while (k > first && time_[k % kKeep] > x) --k;
    double pos = k;
    if (k < n_ - 1) pos += std::clamp((x - time_[k % kKeep]) / std::max(time_[(k + 1) % kKeep] - time_[k % kKeep], 0.25), 0.0, 1.0);
    shown_ = pos = std::max(pos, shown_);  // never back
    k = int(pos);
    if (k >= n_ - 1) return {};
    return {entry_[k % kKeep], entry_[(k + 1) % kKeep], float(pos - k)};
  }
  uint64_t last_draw() const { return draw_; }
  int frame() const { return frame_; }
  double delay() const { return delay_; }
  double shown() const { return shown_; }  // pictures since it started

 private:
  static constexpr uint64_t kMaxSpan = 6;
  static constexpr int kKeep = 8;
  void Add(int frame, double at) {
    entry_[n_ % kKeep] = frame;
    time_[n_++ % kKeep] = at;
  }
  int frame_ = -1, n_ = 0, gaps_ = 0, gap_[4] = {}, entry_[kKeep] = {};
  double time_[kKeep] = {}, delay_ = 0, late_ = 0, shown_ = 0;
  uint64_t at_ = 0, draw_ = ~0ull;
  bool shared_ = false;
};

}  // namespace pstf::hires
