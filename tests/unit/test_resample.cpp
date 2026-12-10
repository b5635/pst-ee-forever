// SPDX-License-Identifier: GPL-2.0-or-later
// The options window's clip scaler: area average when shrinking, bilinear when growing, weights always sum to one.
#include <vector>

#include "core/resample.h"
#include "mini_test.h"

using namespace pstf;

TEST_CASE("resample: taps sum to one, area spans cover the source") {
  for (int s : {480, 1280, 270, 720})
    for (int d : {1, 169, 300, 450, 600, 1100}) {
      const ResampleTaps t = MakeTaps(s, d);
      for (int i = 0; i < d; ++i) {
        uint32_t sum = 0;
        for (int k = 0; k < t.count[i]; ++k) sum += t.w[t.first[i] + k];
        CHECK(sum == 65536u);
      }
    }
  const ResampleTaps half = MakeTaps(4, 2);  // 2:1 = two pixels at one half each
  CHECK(half.count[0] == 2 && half.src[0] == 0 && half.src[1] == 1 && half.w[0] == 32768u);
  const ResampleTaps third = MakeTaps(480, 300);  // 1.6: target 1 = 0.4 of source 1 + 1.0 of 2 + 0.2 of 3
  CHECK(third.count[1] == 3 && third.src[third.first[1]] == 1);
  CHECK(third.w[third.first[1]] == 16384u && third.w[third.first[1] + 1] == 40960u);
}

TEST_CASE("resample: flat stays flat, a 2:1 shrink averages, output is opaque") {
  std::vector<uint32_t> src(480 * 270, 0x00336699u), dst(300 * 169, 0);
  Resample(src.data(), 480, 270, 480, dst.data(), 300, 169, 300);
  CHECK(dst[0] == 0xFF336699u && dst[300 * 169 - 1] == 0xFF336699u);

  const uint32_t two[4] = {0xFF000000u, 0xFFFFFFFFu, 0xFF000000u, 0xFFFFFFFFu};  // 2x2 checker columns
  uint32_t one = 0;
  Resample(two, 2, 2, 2, &one, 1, 1, 1);
  CHECK(one == 0xFF808080u);

  const uint32_t pair[2] = {0xFF000000u, 0xFFC8C8C8u};  // grow 2 -> 4: ends keep their colour, middle blends
  uint32_t four[4] = {};
  Resample(pair, 2, 1, 2, four, 4, 1, 4);
  CHECK(four[0] == 0xFF000000u && four[3] == 0xFFC8C8C8u);
  CHECK(four[1] == 0xFF323232u && four[2] == 0xFF969696u);
}

TEST_CASE("resample: a kept Resampler gives the same picture and follows a size change") {
  std::vector<uint32_t> src(64 * 36);
  for (size_t i = 0; i < src.size(); ++i) src[i] = static_cast<uint32_t>(i * 2654435761u) | 0xFF000000u;
  std::vector<uint32_t> a(40 * 23), b(40 * 23), c(80 * 45), d(80 * 45);
  Resampler rs;
  Resample(rs, src.data(), 64, 36, 64, a.data(), 40, 23, 40);
  Resample(rs, src.data(), 64, 36, 64, b.data(), 40, 23, 40);
  Resample(src.data(), 64, 36, 64, c.data(), 80, 45, 80);
  Resample(rs, src.data(), 64, 36, 64, d.data(), 80, 45, 80);
  CHECK(a == b);
  CHECK(c == d);
}
