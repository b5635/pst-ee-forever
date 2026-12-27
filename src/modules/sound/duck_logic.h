// SPDX-License-Identifier: GPL-2.0-or-later
// Pure rules for [sound] duck (unit-tested, no engine or OpenAL access): while a voice line plays (a dialogue, an examine,
// a journal, bestiary, quest or biography reading), music and background sounds go down by `duck` percent, and come
// back up a moment after the last line ends.
#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace pstf::sound {

constexpr int kDuckDefault = 60;     // the shipped [sound] duck: music and background sounds at 40 % (about -8 dB)
constexpr double kDuckDownMs = 300;  // from full to the lowest level
constexpr double kDuckHoldMs = 600;  // the quiet between two lines of a dialogue does not bring the music back
constexpr double kDuckUpMs = 1200;   // back to full
constexpr double kDuckLongestStep = 100;  // a frame longer than this (a load, a hitch) moves the level as far as 100 ms do

// The level music and background sounds play at while a voice is heard: 1 = full, 0.4 for duck=60. Off (0) = 1.
inline float DuckFloor(int percent) { return 1.0f - std::clamp(percent, 0, 100) / 100.0f; }

// Where the level goes, step by step: down fast when a voice starts, held while one plays and kDuckHoldMs after, then
// slowly back to full. A changed percent moves it to the new floor at the same pace.
struct Ducker {
  float level = 1;
  double since_voice = 1e9;  // ms since a voice was last heard

  float Step(bool voice, int percent, double ms) {
    ms = std::clamp(ms, 0.0, kDuckLongestStep);
    since_voice = voice ? 0 : since_voice + ms;
    const float floor = DuckFloor(percent);
    const float want = since_voice <= kDuckHoldMs ? floor : 1.0f;
    if (want < level) level = std::max(want, level - static_cast<float>(ms / kDuckDownMs));
    else level = std::min(want, level + static_cast<float>(ms / kDuckUpMs));
    return level;
  }
  bool Resting() const { return level >= 1.0f; }  // nothing lowered: nothing to touch
};

// One source's volume while it is lowered. The engine sets a source's gain when the sound starts and when a slider moves
// (music fades too); a gain other than the one we wrote last is the engine's new full volume.
struct GainTrack {
  float base = -1;  // the engine's own volume for it
  float set = -1;   // what we wrote last
};
inline float DuckedGain(GainTrack* t, float is, float level) {
  if (t->base < 0 || std::fabs(is - t->set) > 0.002f) t->base = is;
  t->set = t->base * level;
  return t->set;
}

// The channels of SNDCHANN.2DA whose row name starts with AMB (AMBIENTS, AMBIENTN): the number a sound plays on is
// the row's place in the table (rain plays on 17, AMBIENTN). Lines: signature, default value, column names, rows.
inline std::vector<int> AmbientChannels(const std::string& table) {
  std::vector<int> out;
  std::istringstream in(table);
  std::string line;
  int n = 0, row = -1;
  while (std::getline(in, line)) {
    std::istringstream words(line);
    std::string name;
    if (!(words >> name)) continue;  // blank lines are not rows
    if (n++ < 3) continue;           // 2DA V1.0, the default, the column names
    ++row;
    std::string up = name;
    for (char& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (up.rfind("AMB", 0) == 0) out.push_back(row);
  }
  return out;
}

// Voice lines that lower the rest: NARRATIO (0: examine, journal, bestiary, quest, item, spell and biography readings,
// the read-aloud panel) and, only while a dialogue is on screen, the dialogue channel (7). Out of a dialogue the engine plays
// other creatures' cries, battle calls and answers and the critical miss sound on 7 (lin CGameSprite::PlaySound 5389C0,
// CMessageVerbalConstant::Run 2A6990). The party's own go on 8 and up (portrait slot + 8) and never count.
inline bool LowersMusic(int channel, bool in_dialogue) { return channel == 0 || (channel == 7 && in_dialogue); }

}  // namespace pstf::sound
