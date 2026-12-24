// SPDX-License-Identifier: GPL-2.0-or-later
// Pure rules for the sound voice limit and for one copy (or a few) of each sound (unit-tested, no engine access).
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace pstf::sound {

// The most we ask for: OpenAL on Windows hands out 256 sources, and the music and the movies need theirs too.
constexpr int kMaxVoices = 240;

// [sound] max_voices -> the number the mixer starts with; 0 = leave the engine's 12 (8 after world map travel).
constexpr int VoiceLimit(int ini) { return ini <= 0 ? 0 : ini > kMaxVoices ? kMaxVoices : ini; }

// mov edx, imm32: the voice count both callers pass to CSoundMixer::Initialize.
constexpr std::array<uint8_t, 5> MovEdx(uint32_t v) {
  return {0xBA, static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v >> 16),
          static_cast<uint8_t>(v >> 24)};
}

// [sound] same_sound_once. A sound the mixer plays: its WAV name (CResRef: 8 bytes, zero padded) and its looping flag.
struct PlayingSound {
  std::array<char, 8> res{};
  bool looping = false;
};

constexpr char UpperAscii(char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; }

constexpr PlayingSound NamedSound(const char* name, bool looping = false) {
  PlayingSound p;
  p.looping = looping;
  for (size_t i = 0; i < p.res.size() && name[i]; ++i) p.res[i] = name[i];
  return p;
}

// The same file. No name = no file: two of those are not the same sound. Bytes after the first zero do not count.
constexpr bool SameFile(const PlayingSound& a, const PlayingSound& b) {
  if (!a.res[0]) return false;
  for (size_t i = 0; i < a.res.size(); ++i) {
    if (UpperAscii(a.res[i]) != UpperAscii(b.res[i])) return false;
    if (!a.res[i]) break;
  }
  return true;
}

// Does `now`, about to play, stop `earlier`? Only the exact same file. Looping sounds (two torches or fountains in one
// area) belong to their place and stay.
constexpr bool CutsEarlierCopy(const PlayingSound& now, const PlayingSound& earlier) {
  return !now.looping && !earlier.looping && SameFile(now, earlier);
}

// [sound] same_sound_copies: how many copies of one file may play together with same_sound_once on (1 to 3).
constexpr int kMaxSameCopies = 3;
constexpr int SameSoundCopies(int ini) { return ini < 1 ? 1 : ini > kMaxSameCopies ? kMaxSameCopies : ini; }

// A sound is about to start and `earlier_playing` copies of its file still play: how many of them stop, oldest first,
// so that the new one plus those left stay within the limit (ini value; clamped as SameSoundCopies).
constexpr size_t CopiesToCut(size_t earlier_playing, int limit) {
  const size_t keep = static_cast<size_t>(SameSoundCopies(limit) - 1);
  return earlier_playing > keep ? earlier_playing - keep : 0;
}

// Which file each playing voice is: the engine forgets the name of a fire-and-forget sound once it plays and keeps only
// the OpenAL source and buffer. Every new voice comes through Add, so an id OpenAL hands out again is renamed there.
struct Voice {
  PlayingSound sound;
  uint32_t source = 0, buffer = 0;
};

class SoundLedger {
 public:
  // `v` is about to play. Voices that lost their source (owned(voice) false) are forgotten. Returns the earlier
  // copies of `v`'s file (CutsEarlierCopy), oldest first; the caller stops as many as CopiesToCut says. They stay
  // listed until they lose their source, as the engine may play the same voice again.
  template <class Owned>
  std::vector<Voice> Add(const Voice& v, Owned owned) {
    std::vector<Voice> cut;
    std::vector<Voice> keep;
    keep.reserve(voices_.size() + 1);
    for (const Voice& o : voices_) {
      if (o.source == v.source || !owned(o)) continue;
      if (CutsEarlierCopy(v.sound, o.sound)) cut.push_back(o);
      keep.push_back(o);
    }
    keep.push_back(v);
    voices_.swap(keep);
    return cut;
  }
  const std::vector<Voice>& voices() const { return voices_; }

 private:
  std::vector<Voice> voices_;
};

}  // namespace pstf::sound
