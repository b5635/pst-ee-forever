// SPDX-License-Identifier: GPL-2.0-or-later
// [voice] speed: spoken faster at the same pitch (voice_speed_logic.h).
#include <cmath>
#include <cstring>

#include "mini_test.h"
#include "modules/sound/duck_logic.h"
#include "modules/voice/narration_queue.h"
#include "modules/voice/voice_speed_logic.h"

using namespace pstf::voice;

namespace {

constexpr double kPi = 3.14159265358979;

// Something like a vowel: a pitch and its overtones, swelling and fading a few times a second.
std::vector<int16_t> Vowel(double hz, int rate, double seconds, int channels = 1) {
  std::vector<int16_t> v;
  const auto frames = static_cast<size_t>(rate * seconds);
  for (size_t i = 0; i < frames; ++i) {
    const double t = static_cast<double>(i) / rate;
    double s = 0;
    for (int k = 1; k <= 6; ++k) s += std::sin(2 * kPi * hz * k * t) / k;
    const auto x = static_cast<int16_t>(6000 * s * (0.7 + 0.3 * std::sin(2 * kPi * 3 * t)));
    v.push_back(x);
    if (channels == 2) v.push_back(static_cast<int16_t>(-x / 2));
  }
  return v;
}
std::vector<int16_t> Faster(const std::vector<int16_t>& in, const PcmFormat& f, int percent) {
  const std::vector<uint8_t> out = SpeedUp(reinterpret_cast<const uint8_t*>(in.data()), in.size() * 2, f, percent);
  std::vector<int16_t> v(out.size() / 2);
  if (!out.empty()) std::memcpy(v.data(), out.data(), out.size());
  return v;
}
// The pitch: the shift between 60 and 400 Hz at which the middle of it looks most like itself.
double Pitch(const std::vector<int16_t>& v, int rate) {
  const size_t at = v.size() / 3, n = static_cast<size_t>(rate / 10);
  double best = -1;
  int shift = 1;
  for (int s = rate / 400; s <= rate / 60; ++s) {
    double dot = 0, a = 1, b = 1;
    for (size_t i = 0; i < n; ++i) {
      const double x = v[at + i], y = v[at + i + static_cast<size_t>(s)];
      dot += x * y, a += x * x, b += y * y;
    }
    if (dot / std::sqrt(a * b) > best + 0.002) best = dot / std::sqrt(a * b), shift = s;
  }
  return static_cast<double>(rate) / shift;
}
double Loudness(const std::vector<int16_t>& v) {
  double s = 0;
  for (int16_t x : v) s += double(x) * x;
  return std::sqrt(s / static_cast<double>(v.size()));
}
int LargestJump(const std::vector<int16_t>& v) {
  int most = 0;
  for (size_t i = 1; i < v.size(); ++i) most = std::max(most, std::abs(v[i] - v[i - 1]));
  return most;
}

}  // namespace

TEST_CASE("voice speed: 100 is as recorded, and other values are kept in range") {
  CHECK(SpeedPercent(100) == 100 && SpeedPercent(150) == 150 && SpeedPercent(200) == 200);
  CHECK(SpeedPercent(0) == 100);  // every setting at 0 = the plain game
  CHECK(SpeedPercent(60) == 100 && SpeedPercent(900) == 200);
  const auto v = Vowel(120, 22050, 1);
  CHECK(Faster(v, {1, 16, 22050}, 100).empty());  // empty = the line is left alone
  CHECK(Faster(v, {1, 16, 22050}, 0).empty());
}

TEST_CASE("voice speed: a line is shorter by the percent, at the same pitch and loudness, with no clicks") {
  for (const int rate : {11025, 22050, 44100, 48000})
    for (const double hz : {85.0, 130.0, 240.0})
      for (const int percent : {105, 125, 150, 200}) {
        const auto v = Vowel(hz, rate, 2);
        const auto f = Faster(v, {1, 16, rate}, percent);
        const std::string what = std::to_string(rate) + " Hz, voice " + std::to_string(hz) + ", " + std::to_string(percent) + " %";
        const double want = static_cast<double>(v.size()) * 100 / percent;
        CHECK_MSG(std::fabs(static_cast<double>(f.size()) - want) <= rate * 0.03, what.c_str());  // to 30 ms
        CHECK_MSG(std::fabs(Pitch(f, rate) / Pitch(v, rate) - 1) < 0.03, what.c_str());  // played faster it would be 5 to 100 % higher
        CHECK_MSG(std::fabs(Loudness(f) / Loudness(v) - 1) < 0.05, what.c_str());
        CHECK_MSG(LargestJump(f) <= LargestJump(v) * 5 / 4, what.c_str());
      }
}

TEST_CASE("voice speed: the start is the recording's own and nothing said at the end is lost") {
  const int rate = 22050;
  std::vector<int16_t> v = Vowel(150, rate, 1);
  std::vector<int16_t> silence(static_cast<size_t>(rate / 2), 0);
  std::vector<int16_t> line = silence;  // half a second of nothing, a word, half a second of nothing, a word right at the end
  line.insert(line.end(), v.begin(), v.end());
  line.insert(line.end(), silence.begin(), silence.end());
  line.insert(line.end(), v.begin(), v.end());
  const auto f = Faster(line, {1, 16, rate}, 150);
  for (size_t i = 0; i < static_cast<size_t>(rate / 100); ++i) CHECK(f[i] == line[i]);
  for (size_t i = 1; i <= 20; ++i) CHECK(f[f.size() - i] == line[line.size() - i]);
  const auto quiet = static_cast<size_t>(0.25 * rate);  // inside the first silence (now 333 ms)
  CHECK(f[quiet] == 0);
  const auto pause = static_cast<size_t>((1.5 + 0.25) / 1.5 * rate);  // the middle of the second one
  CHECK(f[pause] == 0);
}

TEST_CASE("voice speed: both sides of a stereo line stay together, and 8 bit works") {
  const auto v = Vowel(140, 22050, 1.5, 2);
  const auto f = Faster(v, {2, 16, 22050}, 150);
  CHECK(f.size() % 2 == 0 && !f.empty());
  for (size_t i = 0; i + 1 < f.size(); i += 2) CHECK(std::abs(f[i] + 2 * f[i + 1]) <= 4);  // the right side is minus half the left

  const auto mono = Vowel(140, 22050, 1.5);
  std::vector<uint8_t> small;
  for (int16_t s : mono) small.push_back(static_cast<uint8_t>(s / 256 + 128));
  const auto out = SpeedUp(small.data(), small.size(), {1, 8, 22050}, 150);
  CHECK(std::fabs(static_cast<double>(out.size()) - static_cast<double>(small.size()) / 1.5) <= 22050 * 0.03);
  std::vector<int16_t> wide;
  for (uint8_t b : out) wide.push_back(static_cast<int16_t>((b - 128) * 256));
  CHECK(std::fabs(Pitch(wide, 22050) / 140 - 1) < 0.03);
}

TEST_CASE("voice speed: silence, a very short sound and unknown samples") {
  const std::vector<int16_t> none(22050, 0);
  const auto f = Faster(none, {1, 16, 22050}, 150);
  CHECK(!f.empty());
  for (int16_t s : f) CHECK(s == 0);
  CHECK(Faster(std::vector<int16_t>(500, 1000), {1, 16, 22050}, 150).empty());  // 23 ms: left alone
  CHECK(SpeedUp(nullptr, 100, {1, 16, 22050}, 150).empty());
  CHECK(!FormatOf(0x1100, 22050).Known() == false && FormatOf(0x1100, 22050).bits == 8);
  CHECK(FormatOf(0x1101, 44100).bits == 16 && FormatOf(0x1101, 44100).channels == 1);
  CHECK(FormatOf(0x1102, 44100).channels == 2 && FormatOf(0x1103, 44100).bits == 16);
  CHECK(!FormatOf(0x1010, 44100).Known());  // a float format
  CHECK(!FormatOf(0x1101, 0).Known());
  CHECK(FormatOf(0x1103, 22050).Ms(88200) == 1000);
}

TEST_CASE("voice speed: which sounds are voice lines") {
  CHECK(SpeedsUp(0, false) && SpeedsUp(0, true));   // examine lines and every reading
  CHECK(SpeedsUp(7, true) && !SpeedsUp(7, false));  // a dialogue's lines, not the cries of a fight
  for (int channel : {1, 2, 3, 4, 5, 6, 8, 9, 13, 17}) CHECK(!SpeedsUp(channel, true));
  for (int channel = 0; channel < 20; ++channel)  // the lines that lower the music are the ones that speed up
    for (bool dialogue : {false, true}) CHECK(SpeedsUp(channel, dialogue) == pstf::sound::LowersMusic(channel, dialogue));
}

TEST_CASE("voice speed: how long a line takes, and the same spot in it after a change") {
  CHECK(SpedUpMs(6000, 150) == 4000 && SpedUpMs(6000, 100) == 6000 && SpedUpMs(6000, 200) == 3000);
  CHECK(SpedUpMs(6000, 0) == 6000);
  CHECK(SameSpot(2000, 6000, 4000) == 1333);
  CHECK(SameSpot(2000, 6000, 6000) == 2000);
  CHECK(SameSpot(0, 0, 4000) == 0);
}

TEST_CASE("voice speed: a held reading goes on at the same word after the speed was moved") {
  NarrQueue q;
  NarrItem i;
  i.text = 100;
  q.Add(i, 0);
  CHECK(q.Step(3000, 0, false).op == NarrCommand::kPlay);
  q.Started(6000, 3000);
  CHECK(q.Step(6000, kHoldDialogue, true).op == NarrCommand::kStop);  // half read
  q.Step(7000, kHoldDialogue, false);
  const NarrCommand c = q.Step(8000, 0, false);
  CHECK(c.op == NarrCommand::kPlay && c.offset_ms == 3000);
  CHECK(SameSpot(c.offset_ms, q.LengthMs(), 4000) == 2000);  // what narration.cpp seeks to
  q.Started(4000, 8000);  // 150 % now
  CHECK(q.Pos(8000) == 2000);
  CHECK(q.Step(9900, 0, true).op == NarrCommand::kNone);
  CHECK(q.HasCurrent());
  q.Step(10000, 0, true);
  CHECK(!q.HasCurrent());  // the second half took 2 s
}
