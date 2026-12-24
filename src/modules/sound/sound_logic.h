// SPDX-License-Identifier: GPL-2.0-or-later
// Pure rules for the sound voice limit and for one copy (or a few) of each sound (unit-tested, no engine access).
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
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

// [sound] container_sounds. Our CONTAINR.2DA (tools/container_sounds.py) sits in pst_forever\assets\containers, an
// engine override folder handed to the engine only while the switch is on. 0.2.8 to 0.3.0 shipped it in override\, where
// the engine always finds it (the sounds could not be turned off). True for that file: a 2DA V1.0 whose SOUND and CLOSE
// columns name only our PFCS sounds or *, at least one PFCS. It is taken out at start; any other CONTAINR.2DA (another
// mod's, or ours edited to name other sounds) is left alone.
inline bool IsOurContainerTable(std::string_view text) {
  const auto is_space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
  const auto next_line = [&](size_t* at) {
    const size_t s = *at;
    size_t e = text.find('\n', s);
    if (e == std::string_view::npos) e = text.size();
    *at = e < text.size() ? e + 1 : e;
    return text.substr(s, e - s);
  };
  const auto tokens = [&](std::string_view line) {
    std::vector<std::string_view> t;
    size_t i = 0;
    while (i < line.size()) {
      while (i < line.size() && is_space(line[i])) ++i;
      const size_t s = i;
      while (i < line.size() && !is_space(line[i])) ++i;
      if (i > s) t.push_back(line.substr(s, i - s));
    }
    return t;
  };
  const auto ours = [](std::string_view v) {
    if (v == "*") return true;
    if (v.size() != 6 || v.substr(0, 4) != "PFCS") return false;
    return v[4] >= '0' && v[4] <= '9' && v[5] >= '0' && v[5] <= '9';
  };
  size_t at = 0;
  const std::vector<std::string_view> first = tokens(next_line(&at));
  if (first.size() != 2 || first[0] != "2DA" || first[1] != "V1.0") return false;
  int sound_col = -1, close_col = -1;
  while (at < text.size() && sound_col < 0) {  // the default-value line, then the column names
    const std::vector<std::string_view> t = tokens(next_line(&at));
    for (size_t i = 0; i < t.size(); ++i) {
      if (t[i] == "SOUND") sound_col = static_cast<int>(i) + 1;  // + 1: rows start with their key
      if (t[i] == "CLOSE") close_col = static_cast<int>(i) + 1;
    }
  }
  if (sound_col < 0 || close_col < 0) return false;
  bool pfcs = false;
  while (at < text.size()) {
    const std::vector<std::string_view> t = tokens(next_line(&at));
    if (t.empty()) continue;
    for (int c : {sound_col, close_col}) {
      if (c >= static_cast<int>(t.size())) continue;  // a short row: the default value
      if (!ours(t[c])) return false;
      if (t[c] != "*") pfcs = true;
    }
  }
  return pfcs;
}

}  // namespace pstf::sound
