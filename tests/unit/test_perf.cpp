// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/ogg_info.h"
#include "core/perf_logic.h"
#include "mini_test.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using pstf::perf::Costs;
using pstf::perf::Frames;

TEST_CASE("perf: a hitch is judged against the typical iteration") {
  Frames f;
  for (int i = 0; i < 64; ++i) CHECK(!f.Add(6.0));  // [smooth] interpolation: ~6 ms draw-only iterations
  CHECK(f.Median() == 6.0);
  CHECK(!f.Add(19.0));  // under the 20 ms floor
  CHECK(f.Add(21.0));   // over 20 ms and 3 x 6 ms
  CHECK(f.hitches() == 1);
  Frames slow;
  for (int i = 0; i < 64; ++i) slow.Add(33.3);  // a plain 30 fps loop
  CHECK(!slow.Add(90.0));                       // under 3 x 33.3
  CHECK(slow.Add(101.0));
  CHECK(slow.worst() == 101.0);
}

TEST_CASE("perf: the first iterations are never hitches") {
  Frames f;
  for (int i = 0; i < 7; ++i) CHECK(!f.Add(500.0));  // loading the game
}

TEST_CASE("perf: quantiles from the 1 ms histogram") {
  Frames f;
  for (int i = 0; i < 990; ++i) f.Add(6.4);
  for (int i = 0; i < 10; ++i) f.Add(45.0);
  CHECK(f.Quantile(0.5) == 7);
  CHECK(f.Quantile(0.99) == 7);
  CHECK(f.Quantile(0.999) == 46);
  CHECK(int(f.AverageFps()) == 147);  // 1000 frames in 6786 ms
  CHECK(int(f.LowFps()) == 142);
}

TEST_CASE("perf: costs add up by name, waits and spans are not work") {
  Costs c;
  c.Add("hires frame upload", 2.0);
  c.Add("hires frame upload", 3.0);
  c.Add("lighting depth file read", 9.0);
  c.Add("(smooth pacing wait)", 4.0);
  CHECK(c.Total() == 14.0);
  Costs::Row rows[4];
  CHECK(c.Sorted(rows, 4) == 3);
  CHECK(rows[0].ms == 9.0);
  CHECK(rows[1].ms == 5.0 && rows[1].count == 2);
  c.Clear();
  CHECK(c.size() == 0);
  static char names[Costs::kMax + 1][8];
  for (int i = 0; i <= Costs::kMax; ++i) {
    std::snprintf(names[i], sizeof names[i], "n%d", i);
    c.Add(names[i], i == Costs::kMax ? 50.0 : 1.0);
  }
  CHECK(c.Sorted(rows, 1) == 1);
  CHECK(std::string(rows[0].what) == "(more names than rows)");  // never on the 96th handler's account
}

// One Ogg page header (27 bytes + a segment table of one) and the Vorbis identification packet behind it.
static std::vector<uint8_t> OggFile(int channels, uint32_t rate, int64_t samples, uint8_t last_serial = 7) {
  std::vector<uint8_t> f(400, 0);
  auto page = [&f](size_t at, int64_t granule, uint8_t serial) {
    std::memcpy(&f[at], "OggS", 4);
    std::memcpy(&f[at + 6], &granule, 8);
    f[at + 14] = serial;
    f[at + 26] = 1;
  };
  page(0, 0, 7);
  std::memcpy(&f[28], "\x01vorbis", 7);
  f[28 + 11] = uint8_t(channels);
  std::memcpy(&f[28 + 12], &rate, 4);
  page(300, samples, last_serial);
  return f;
}

TEST_CASE("ogg info: how large a voice line is when decoded") {
  pstf::OggInfo i;
  std::vector<uint8_t> f = OggFile(1, 22050, 44100);
  CHECK(pstf::ReadOggInfo(f.data(), f.size(), &i));
  CHECK(i.channels == 1);
  CHECK(i.rate == 22050);
  CHECK(i.PcmBytes() == 88200);
  f = OggFile(2, 44100, 1000);
  CHECK(pstf::ReadOggInfo(f.data(), f.size(), &i));
  CHECK(i.PcmBytes() == 4000);
  f = OggFile(1, 22050, 44100, 8);  // two files in a row: the engine's own business
  CHECK(!pstf::ReadOggInfo(f.data(), f.size(), &i));
  f = OggFile(1, 22050, 0);
  CHECK(!pstf::ReadOggInfo(f.data(), f.size(), &i));
  CHECK(!pstf::ReadOggInfo(f.data(), 40, &i));
  f[0] = 'R';  // a plain WAV
  CHECK(!pstf::ReadOggInfo(f.data(), f.size(), &i));
}

TEST_CASE("ogg info: a file's mark tells files apart") {
  std::vector<uint8_t> a = OggFile(1, 22050, 44100), b = a;
  CHECK(pstf::FileMark(a.data(), a.size()) == pstf::FileMark(b.data(), b.size()));
  b[399] ^= 1;
  CHECK(pstf::FileMark(a.data(), a.size()) != pstf::FileMark(b.data(), b.size()));
  CHECK(pstf::FileMark(a.data(), 100) == 0);
}
