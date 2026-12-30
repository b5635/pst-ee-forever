// SPDX-License-Identifier: GPL-2.0-or-later
// Frame-time bookkeeping, pure (no Windows, no engine): which main-loop iterations were hitches, and what of ours
// ran in them. core/perf.cpp feeds it from the frame tick; tests/unit/test_perf.cpp checks the rules.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

namespace pstf::perf {

// A hitch = an iteration much longer than the recent typical one. The median of the last kWindow iterations is the
// typical one (draw-only iterations of [smooth] interpolation are ~6 ms, a plain 30 fps loop 33 ms), so a hitch is
// relative; kMinHitchMs keeps a steady slow loop from reporting every frame.
constexpr int kWindow = 64;
constexpr double kMinHitchMs = 20.0;
constexpr double kHitchFactor = 3.0;
constexpr int kBins = 256;  // 1 ms histogram bins, the last one holds everything longer

class Frames {
 public:
  // One iteration took ms. Returns true when it is a hitch (judged against the iterations before it).
  bool Add(double ms) {
    const double med = Median();
    const bool hitch = n_ >= 8 && ms > std::max(kMinHitchMs, kHitchFactor * med);
    ring_[size_t(pos_)] = ms;
    pos_ = (pos_ + 1) % kWindow;
    if (n_ < kWindow) ++n_;
    ++frames_;
    total_ += ms;
    ++hist_[size_t(std::min(kBins - 1, std::max(0, int(ms))))];
    if (ms > worst_) worst_ = ms;
    if (hitch) ++hitches_;
    return hitch;
  }
  double Median() const {
    if (!n_) return 0.0;
    std::array<double, kWindow> s{};
    std::copy(ring_.begin(), ring_.begin() + n_, s.begin());
    std::nth_element(s.begin(), s.begin() + n_ / 2, s.begin() + n_);
    return s[size_t(n_ / 2)];
  }
  // The smallest whole ms that q (0..1) of all iterations stayed under.
  int Quantile(double q) const {
    if (!frames_) return 0;
    const uint64_t want = uint64_t(q * double(frames_) + 0.5);
    uint64_t sum = 0;
    for (int i = 0; i < kBins; ++i) {
      sum += hist_[size_t(i)];
      if (sum >= want) return i + 1;
    }
    return kBins;
  }
  // Average frames a second, and the "1% low": the frame rate of the slowest hundredth of the iterations by count.
  double AverageFps() const { return total_ > 0.0 ? 1000.0 * double(frames_) / total_ : 0.0; }
  double LowFps() const { const int ms = Quantile(0.99); return ms ? 1000.0 / ms : 0.0; }
  uint64_t frames() const { return frames_; }
  uint64_t hitches() const { return hitches_; }
  double worst() const { return worst_; }

 private:
  std::array<double, kWindow> ring_{};
  std::array<uint64_t, kBins> hist_{};
  int pos_ = 0, n_ = 0;
  uint64_t frames_ = 0, hitches_ = 0;
  double worst_ = 0.0, total_ = 0.0;
};

// What of ours ran in one iteration: up to kMax named costs (static strings). Names past that share the last row under a
// name of its own: added to somebody else's row they once made the rain look like it cost the whole pacing wait.
class Costs {
 public:
  static constexpr int kMax = 96;
  struct Row {
    const char* what;
    double ms;
    int count;
  };
  void Add(const char* what, double ms) {
    for (int i = 0; i < n_; ++i)
      if (rows_[size_t(i)].what == what || std::strcmp(rows_[size_t(i)].what, what) == 0) {
        rows_[size_t(i)].ms += ms;
        ++rows_[size_t(i)].count;
        return;
      }
    if (n_ == kMax) {
      rows_[kMax - 1].what = "(more names than rows)";
      rows_[kMax - 1].ms += ms;
      ++rows_[kMax - 1].count;
      return;
    }
    rows_[size_t(n_++)] = {what, ms, 1};
  }
  // Rows named "(...)" are waits (frame pacing) or spans that hold other rows: shown, not counted as work.
  double Total() const {
    double t = 0;
    for (int i = 0; i < n_; ++i)
      if (rows_[size_t(i)].what[0] != '(') t += rows_[size_t(i)].ms;
    return t;
  }
  // The rows by cost, largest first.
  int Sorted(Row* out, int max) const {
    std::array<Row, kMax> s{};
    std::copy(rows_.begin(), rows_.begin() + n_, s.begin());
    std::sort(s.begin(), s.begin() + n_, [](const Row& a, const Row& b) { return a.ms > b.ms; });
    const int k = std::min(n_, max);
    std::copy(s.begin(), s.begin() + k, out);
    return k;
  }
  void Clear() { n_ = 0; }
  int size() const { return n_; }

 private:
  std::array<Row, kMax> rows_{};
  int n_ = 0;
};

}  // namespace pstf::perf
