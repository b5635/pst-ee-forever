// SPDX-License-Identifier: GPL-2.0-or-later
// How the sounds of an area reach the listener: the range they are heard in, the listener's height, a low-pass per source and
// one echo for the area (OpenAL's EFX). Game thread only; rules in modules/sound/space_logic.h.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace pstf::engine {

struct ViewSize {
  uint64_t area = 0;  // identity; 0 = no area on screen
  std::string name;   // the area's file
  int w = 0, h = 0;   // what the screen shows of it, world px
};
ViewSize ReadView();

bool InstallHearing();                         // hooks; false = the manifest differs, nothing changed
void SetHearing(float scale, int view_w, int view_h);  // scale 1 and 0, 0 = the engine's own distances

struct PlacedSound {
  uint32_t source = 0;
  int x = 0, y = 0;
  bool own_range = false;  // an ambient or a big spell: heard as far as its maker said, never muffled
};
std::vector<PlacedSound> PlayingSounds();      // the ones with a place that play now
void SetNewSound(void (*fn)(const PlacedSound&));  // right before one starts

bool FiltersReady();  // OpenAL has EFX
void MuffleSound(uint32_t source, float gain, float treble);
void SetEcho(float gain, float decay, float treble);  // gain 0 = none
struct HearingStats {
  uint64_t started = 0, widened = 0;
  float height = 0, near_distance = 0;  // what the last sound got
};
HearingStats Hearing();

// Sounds with no place (dialogue, a creature's answers, rolls, buttons) play flat: at their slider's full level, relative to the
// listener with no distance fall-off, no direction, no low-pass and no echo, whatever the source carried from an earlier sound (the
// mixer reuses sources). Counts since the start, for the probe:
struct DryStats {
  bool on = true;
  uint64_t unplaced = 0;   // sounds with no place started
  uint64_t inherited = 0;  // of them, on a source that still had our filter or echo send
  uint64_t made_dry = 0;   // and were made dry
  uint64_t near_back = 0;  // sounds whose source still had our zoomed full-volume distance: put back to the engine's
  uint64_t flattened = 0;  // made flat: relative at the ear, no distance fall-off, no direction, no filter or echo
  uint64_t taken_for_placed = 0;  // wall filter or echo put on a sound with no place while it played: must stay 0
  uint64_t music_matched = 0;  // looks at music or a movie that had the numbers of a finished placed sound
  uint64_t music_filtered = 0;  // wall filter or echo put on music or a movie: must stay 0
  uint64_t unflattened = 0;  // placed sounds on a flattened source: their distance and direction given back
  uint64_t not_relative = 0, low_gain = 0, high_gain = 0;  // what the engine set: not relative to the listener, a lowest gain
                                                          // above 0, a highest gain other than 1 (logged, first 8)
  float last_gain = -1;    // the volume the engine gave the last one (its sliders included)
  float placed_near = -1, placed_rolloff = -1;  // what the last placed sound plays with, read from its source: full-volume
  bool placed_relative = false;                 // distance, distance fall-off, at the ear instead of a point of the map
};
void SetDryUnplaced(bool on);  // probe: off = the A/B
DryStats DryState();
// Probe: "S:B state relative;.." of the streaming sources (music, movies) | "S:B;.." of the placed sounds on our list.
std::string StreamSources();

}  // namespace pstf::engine
