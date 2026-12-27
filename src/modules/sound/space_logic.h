// SPDX-License-Identifier: GPL-2.0-or-later
// Pure rules for how an area sounds ([sound] screen_distance, wall_muffle, room_echo): unit-tested, no engine or OpenAL access.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace pstf::sound {

// --- distance by the screen, as action games seen from above do it ("screen-space distance attenuation"): what counts is how
// far from the middle of the picture something is, so zoom and resolution change nothing. The engine's fixed numbers (the
// listener 200 over the floor, full volume within 128, heard up to max(768, screen height) world px) fit a view about 1280 wide.
constexpr float kViewWidth = 1280, kEarHeight = 200, kNearDistance = 128;

inline float ViewScale(int view_w) { return view_w <= 0 ? 1.0f : std::clamp(view_w / kViewWidth, 0.4f, 3.0f); }
inline bool ScaleChanged(float a, float b) { return std::fabs(a - b) > 0.01f * b; }

// How far a sound is heard: past the corners of the picture, then it fades out. Never less than the engine's own.
inline int HeardWithin(int engine_range, int view_w, int view_h) {
  if (view_w <= 0 || view_h <= 0) return engine_range;
  const double corner = std::sqrt(double(view_w) * view_w + double(view_h) * view_h) / 2;
  return std::max(engine_range, static_cast<int>(1.25 * std::min(corner, 3000.0)));
}

// --- walls: a sound nobody of the party has in sight comes through a wall or a closed door.
struct Muffle {
  float gain, treble;  // OpenAL's low-pass: all of it, and what is left of the high notes
};
// A sound at a party member's own feet is never behind a wall: it is their voice (answering when selected or ordered), whatever the
// line of sight from their own cell says.
constexpr int kOwnSpot = 48;
inline bool OwnSpot(int dx, int dy) { return dx * dx + dy * dy <= kOwnSpot * kOwnSpot; }
inline Muffle MuffleFor(float wall) { return {1 - 0.35f * wall, 1 - 0.85f * wall}; }
constexpr float kMuffleMs = 200;  // from open to muffled, so a door that opens does not click
inline float MuffleStep(float now, bool blocked, float ms) {
  const float d = ms / kMuffleMs;
  return blocked ? std::min(1.0f, now + d) : std::max(0.0f, now - d);
}

// --- a voice that starts. The mixer hands a finished voice's OpenAL source to the next sound, and a source keeps what was set
// on it: a sound with no place in the area (a dialogue line, a creature's answer when selected or ordered, a button) that got
// the source of one behind a wall played muffled and with the room's echo. So a sound with no place starts dry (no low-pass,
// no echo send) and keeps the engine's own settings; a placed one gets its walls and echo when it starts (NewSound).
struct VoiceStart {
  bool dry;   // take our filter and echo send off
  bool near;  // set the full-volume distance for the zoom (screen_distance)
};
inline VoiceStart StartFor(bool placed, float scale) { return {!placed, placed && scale != 1}; }

// The placed sounds that play, for the walls and the zoom. OpenAL gives the numbers of a finished sound (source and buffer) to the next
// one, so any sound that starts takes its source off the list first. A voice with no place (dialogue, read-aloud) that got both
// numbers of a finished placed sound passed for it: looked up at 0,0, "behind a wall", it went dull with an echo while it played.
struct LiveSound {
  uint32_t source, buffer;
  bool own_range;
};
template <class StillPlays>
void SoundStarted(std::vector<LiveSound>& live, const LiveSound& s, bool placed, StillPlays still) {
  live.erase(std::remove_if(live.begin(), live.end(), [&](const LiveSound& o) { return o.source == s.source || !still(o); }), live.end());
  if (placed) live.push_back(s);
}

// --- echo: every area names a row of REVERB.2DA (ARE song block +0x50: small room, medium room, large room, outside, dungeon).
// The Enhanced Edition reads the table and drops it (lin CSoundMixer::SetEnvironment 66EC30 does nothing).
struct Room {
  std::string name;
  float volume = 0, decay = 0, damping = 0, level = 0;
  bool Echoes() const { return volume > 0 && level > 0 && decay > 0; }
};

inline std::vector<Room> ParseRooms(const std::string& text) {
  std::vector<Room> rooms;
  std::istringstream in(text);
  std::string line;
  for (int n = 0; std::getline(in, line); ++n) {
    if (n < 3) continue;  // signature, default, column names
    std::istringstream row(line);
    Room r;
    std::string environment;
    if (row >> r.name >> environment >> r.volume >> r.decay >> r.damping >> r.level) rooms.push_back(r);
  }
  return rooms;
}

// The row an ARE file names, -1 none (a few unused areas have rubbish there).
inline int RoomOf(const std::vector<unsigned char>& are) {
  const auto u32 = [&](size_t o) {
    return o + 4 > are.size() ? 0u : are[o] | are[o + 1] << 8 | are[o + 2] << 16 | static_cast<unsigned>(are[o + 3]) << 24;
  };
  if (are.size() < 0xC0 || std::string(are.begin(), are.begin() + 4) != "AREA") return -1;
  const unsigned songs = u32(0xBC), row = songs ? u32(size_t{songs} + 0x50) : 0xFFFFFFFFu;
  return row < 64 ? static_cast<int>(row) : -1;
}

struct Echo {
  float gain = 0, decay = 1, treble = 0.5f;  // of the effect slot, seconds, decay of the high notes against the low ones
};
// The table's volume is EAX 1's, where a plain room is 0.5; taken like that its echoes measured 32 dB under the sound, too quiet to
// notice, so they are twice as loud here. strength in percent.
inline Echo EchoFor(const Room& r, int strength) {
  if (!r.Echoes() || strength <= 0) return {};
  return {std::clamp(r.volume / 0.25f * r.level * strength / 100.0f, 0.0f, 1.0f), std::clamp(r.decay, 0.1f, 20.0f),
          std::clamp(1 - r.damping, 0.1f, 1.0f)};
}

}  // namespace pstf::sound
