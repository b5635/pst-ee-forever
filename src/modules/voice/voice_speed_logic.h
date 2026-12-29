// SPDX-License-Identifier: GPL-2.0-or-later
// Pure rules for [voice] speed (unit-tested, no engine or OpenAL access): a voice line's samples are made shorter before it
// plays, so it is spoken faster at the same pitch. Playing them faster (AL_PITCH) would raise the voice: 150 % = 7 semitones.
//
// The method is WSOLA (overlap-add of similar waveforms), what web browsers use for a video at 1.5x: the output is put
// together from short pieces of the input, each `percent` further on than the last. Where the next piece would start too far
// from where the last one ends, the best-matching spot near it is taken and the two are crossfaded, so whole periods of the
// voice drop out and the rest is left as it was recorded.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace pstf::voice {

constexpr int kSpeedNormal = 100, kSpeedFastest = 200;  // percent; 100 = as recorded, nothing is touched
inline int SpeedPercent(int v) { return std::clamp(v, kSpeedNormal, kSpeedFastest); }

// How long a line of `ms` is at that speed.
inline uint32_t SpedUpMs(uint32_t ms, int percent) {
  return static_cast<uint32_t>(uint64_t{ms} * 100 / static_cast<uint32_t>(SpeedPercent(percent)));
}

// The same spot in a line whose length changed (the speed was moved while the line was held).
inline uint32_t SameSpot(uint32_t at_ms, uint32_t old_length_ms, uint32_t new_length_ms) {
  if (!old_length_ms || old_length_ms == new_length_ms) return at_ms;
  return static_cast<uint32_t>(uint64_t{at_ms} * new_length_ms / old_length_ms);
}

// Which sounds are spoken faster: NARRATIO (0: examine lines, the journal, quest, bestiary, item, spell and biography readings, the
// read-aloud panel) and, of the dialogue channel (7), only what a dialogue says: out of one it carries creatures' cries.
inline bool SpeedsUp(int channel, bool in_dialogue) { return channel == 0 || (channel == 7 && in_dialogue); }

// Uncompressed samples as OpenAL takes them: 8 bit unsigned or 16 bit signed, channels interleaved.
struct PcmFormat {
  int channels = 0, bits = 0, rate = 0;
  bool Known() const { return (channels == 1 || channels == 2) && (bits == 8 || bits == 16) && rate >= 4000 && rate <= 192000; }
  size_t FrameBytes() const { return static_cast<size_t>(channels) * static_cast<size_t>(bits) / 8; }
  uint32_t Ms(size_t bytes) const { return Known() ? static_cast<uint32_t>(bytes / FrameBytes() * uint64_t{1000} / static_cast<uint32_t>(rate)) : 0; }
};
// AL_FORMAT_MONO8 0x1100, MONO16, STEREO8, STEREO16; anything else is not Known().
inline PcmFormat FormatOf(int al_format, int rate) {
  if (al_format < 0x1100 || al_format > 0x1103) return {};
  return {al_format >= 0x1102 ? 2 : 1, (al_format & 1) ? 16 : 8, rate};
}

namespace stretch {

constexpr int kStepMs = 10;    // one piece of the output, and one crossfade
constexpr int kSearchMs = 15;  // how far either way from its place a piece may start: a period of a deep voice fits in the 30 ms
constexpr int kCoarseHz = 5500;  // the search runs on a copy at about this rate, then to the sample around the best spot

inline float Dot(const float* a, const float* b, size_t n) {
  float s[4] = {};
  size_t i = 0;
  for (; i + 4 <= n; i += 4)
    for (size_t k = 0; k < 4; ++k) s[k] += a[i + k] * b[i + k];
  for (; i < n; ++i) s[0] += a[i] * b[i];
  return s[0] + s[1] + s[2] + s[3];
}

// Where in [lo, hi] the `n` samples look most like the ones at `like` (normalised correlation; the first of equals).
// Everything read must lie inside x.
inline size_t BestMatch(const std::vector<float>& x, size_t like, size_t lo, size_t hi, size_t n) {
  size_t best = lo;
  float best_score = -1e30f;
  float energy = Dot(&x[lo], &x[lo], n);
  for (size_t p = lo; p <= hi; ++p) {
    const float dot = Dot(&x[like], &x[p], n);
    const float score = dot / std::sqrt(std::max(energy, 0.0f) + 1e-6f);
    if (score > best_score) best_score = score, best = p;
    if (p < hi) energy += x[p + n] * x[p + n] - x[p] * x[p];
  }
  return best;
}

}  // namespace stretch

// The line at `percent` of its speed (over 100). Empty = leave the line as it is (100 %, a format we don't know, or too short to cut).
inline std::vector<uint8_t> SpeedUp(const uint8_t* data, size_t bytes, const PcmFormat& f, int percent) {
  percent = SpeedPercent(percent);
  if (percent == kSpeedNormal || !data || !f.Known()) return {};
  const size_t frames = bytes / f.FrameBytes(), ch = static_cast<size_t>(f.channels);
  const size_t step = static_cast<size_t>(f.rate * stretch::kStepMs / 1000), reach = static_cast<size_t>(f.rate * stretch::kSearchMs / 1000);
  const size_t window = 2 * step, pad = 2 * (window + reach) + 64;
  if (frames < 4 * window) return {};

  // the samples as numbers, silence after the end, and one voice of all channels for the search
  std::vector<float> in((frames + pad) * ch, 0.0f);
  if (f.bits == 16) {
    for (size_t i = 0; i < frames * ch; ++i) {
      int16_t s;
      std::memcpy(&s, data + 2 * i, 2);
      in[i] = static_cast<float>(s);
    }
  } else {
    for (size_t i = 0; i < frames * ch; ++i) in[i] = (static_cast<float>(data[i]) - 128.0f) * 256.0f;
  }
  std::vector<float> mixed;
  if (ch == 2) {
    mixed.resize(frames + pad);
    for (size_t i = 0; i < mixed.size(); ++i) mixed[i] = 0.5f * (in[2 * i] + in[2 * i + 1]);
  }
  const std::vector<float>& x = ch == 2 ? mixed : in;
  const size_t d = std::max<size_t>(1, static_cast<size_t>(f.rate / stretch::kCoarseHz));
  std::vector<float> coarse(x.size() / d, 0.0f);
  for (size_t i = 0; i < coarse.size(); ++i) {
    float s = 0;
    for (size_t k = 0; k < d; ++k) s += x[i * d + k];
    coarse[i] = s / static_cast<float>(d);
  }

  std::vector<float> fade(step);
  for (size_t i = 0; i < step; ++i) fade[i] = 0.5f - 0.5f * std::cos(3.14159265f * (static_cast<float>(i) + 0.5f) / static_cast<float>(step));

  std::vector<uint8_t> out;
  out.reserve((frames * 100 / static_cast<size_t>(percent) + window + reach) * f.FrameBytes());
  const auto put = [&](float v) {
    if (f.bits == 16) {
      const auto s = static_cast<int16_t>(std::lrint(std::clamp(v, -32768.0f, 32767.0f)));
      uint8_t b[2];
      std::memcpy(b, &s, 2);
      out.push_back(b[0]), out.push_back(b[1]);
    } else {
      out.push_back(static_cast<uint8_t>(std::lrint(std::clamp(v / 256.0f + 128.0f, 0.0f, 255.0f))));
    }
  };
  size_t next = 0;  // where the piece just written goes on in the input
  for (size_t k = 0; next < frames; ++k) {
    const size_t place = k * step * static_cast<size_t>(percent) / 100;
    size_t from = next;
    const size_t lo = place > reach ? place - reach : 0, hi = std::min(place + reach, frames);
    if (place < frames && (next < lo || next > hi)) {
      const size_t like = std::min(next / d, coarse.size() - 1), off = next % d;
      const size_t spot = stretch::BestMatch(coarse, like, lo / d, hi / d, window / d) * d + off;
      from = stretch::BestMatch(x, next, spot > lo + d ? spot - d : lo, std::max(lo, std::min(spot + d, hi)), window);
    }
    const size_t n = std::min(step, frames - std::min(frames, from));  // the last piece may be shorter
    if (from == next) {
      for (size_t i = 0; i < n * ch; ++i) put(in[from * ch + i]);
    } else {
      for (size_t i = 0; i < n; ++i)
        for (size_t c = 0; c < ch; ++c) put(in[(next + i) * ch + c] * (1 - fade[i]) + in[(from + i) * ch + c] * fade[i]);
    }
    next = from + step;
  }
  return out;
}

}  // namespace pstf::voice
