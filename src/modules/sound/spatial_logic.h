// SPDX-License-Identifier: GPL-2.0-or-later
// Pure rules for speaker setups ([sound] surround, speakers, surround_depth): unit-tested, no engine or OpenAL access.
// The numbers are OpenAL's (AL/alc.h, AL/alext.h: ALC_SOFT_output_mode, ALC_SOFT_HRTF).
#pragma once
#include <array>
#include <cmath>
#include <vector>

namespace pstf::sound {

// [sound] speakers
enum class Speakers : int { Auto = 0, Headphones, Stereo, Quad, Surround51, Surround61, Surround71 };
constexpr int kSpeakersMax = 6;
constexpr Speakers SpeakersFrom(int ini) { return ini < 0 || ini > kSpeakersMax ? Speakers::Auto : static_cast<Speakers>(ini); }

constexpr int kAlcOutputMode = 0x19AC, kAlcHrtf = 0x1992, kAlcDontCare = 2;
constexpr int kModeAny = 0x19AD, kModeMono = 0x1500, kModeStereo = 0x1501, kModeStereoBasic = 0x19AE, kModeStereoUhj = 0x19AF,
              kModeHrtf = 0x19B2, kModeQuad = 0x1503, kMode51 = 0x1504, kMode61 = 0x1505, kMode71 = 0x1506;

constexpr int ModeFor(Speakers s) {
  switch (s) {
    case Speakers::Headphones: return kModeHrtf;
    case Speakers::Stereo: return kModeStereoBasic;
    case Speakers::Quad: return kModeQuad;
    case Speakers::Surround51: return kMode51;
    case Speakers::Surround61: return kMode61;
    case Speakers::Surround71: return kMode71;
    default: return kModeAny;
  }
}

// What the device is asked for, ending with 0. An OpenAL Soft before 1.22 (`has_mode` false, an old Linux) only knows
// headphones or not.
inline std::vector<int> DeviceAttributes(Speakers s, bool has_mode) {
  const int hrtf = s == Speakers::Auto ? kAlcDontCare : s == Speakers::Headphones ? 1 : 0;
  if (!has_mode) return {kAlcHrtf, hrtf, 0};
  return {kAlcOutputMode, ModeFor(s), kAlcHrtf, hrtf, 0};
}

// Did the device give what was asked for? (Windows decides: a stereo device stays stereo.)
constexpr bool GotSpeakers(Speakers asked, int mode) {
  if (asked == Speakers::Auto) return true;
  if (asked == Speakers::Stereo) return mode == kModeStereo || mode == kModeStereoBasic || mode == kModeStereoUhj;
  return mode == ModeFor(asked);
}

// The [sound] speakers number a mode belongs to; 0 for one that is on no list (mono, unknown).
constexpr int SpeakersOf(int mode) {
  switch (mode) {
    case kModeHrtf: return 1;
    case kModeStereo: case kModeStereoBasic: case kModeStereoUhj: return 2;
    case kModeQuad: return 3;
    case kMode51: return 4;
    case kMode61: return 5;
    case kMode71: return 6;
    default: return 0;
  }
}

// Where the listener looks (at x y z, up x y z). The map is x to the right and y down the screen; the engine puts the
// listener 200 above it (z = -200) and has it look along -z, away from the map (win 14065CA40): with more than two
// speakers OpenAL Soft then plays every sound of the area behind you (the game's own OpenAL of 2009 never shows it: it uses
// the two front speakers only; both measured with tools/speakers_measure.ps1). Ours looks at the map. depth 0 = straight down at it: all in
// front; 100 = level, toward the top of the screen: what is lower on the screen is behind. Right stays right.
using Orientation = std::array<float, 6>;
inline constexpr Orientation kEngineListener = {0, 0, -1, 0, 1, 0};

inline Orientation ListenerOrientation(int depth) {
  const int d = depth < 0 ? 0 : depth > 100 ? 100 : depth;
  const double a = (100 - d) / 100.0 * 1.57079632679489662;
  const float c = static_cast<float>(std::cos(a)), s = static_cast<float>(std::sin(a));
  return {0, -c, s, 0, -s, -c};
}

inline bool SameOrientation(const Orientation& a, const Orientation& b) {
  for (size_t i = 0; i < a.size(); ++i)
    if (std::fabs(a[i] - b[i]) > 0.001f) return false;
  return true;
}

}  // namespace pstf::sound
