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

}  // namespace pstf::engine
