// SPDX-License-Identifier: GPL-2.0-or-later
// Small things in the air, pure rules: dust, ash, sparks, sand, spores and wisps per area, and the embers over its fires. Unit test
// tests/unit/test_particles.cpp. Everything is worked out from a place and a time (as the rain's DropAt): nothing is kept between
// frames, it stays where it is while the view moves and stands still in a pause.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "modules/lighting/lighting_logic.h"

namespace pstf::atmosphere {

enum class Mote : uint8_t { Dust, Ash, Sparks, Sand, Spores, Wisps };
constexpr int kMotes = 6;
const char* MoteName(Mote kind);

// particles.tsv (shipped from data/particles.tsv), two kinds of line:
//   WED kind percent [kind percent ..]      what floats in the air of an area; "WED none" = nothing. '?' = any character, the first fits
//   fire WED x y width percent              a painted fire (area px of its middle); the animated ones are found by themselves
struct AreaMotes {
  char pattern[9] = {};
  float amount[kMotes] = {};  // 1 = the full amount
};
struct PaintedFire {
  char wed[9] = {};
  float x = 0, y = 0, width = 0, power = 1;
};
struct ParticleTable {
  std::vector<AreaMotes> areas;
  std::vector<PaintedFire> fires;
};
ParticleTable ParseParticles(const std::string& text);
// The area's own row, else (another mod's area) a guess from its ARE type flags: spores in a forest, much dust in a dungeon, a little
// under the open sky, some in any other room. *own = false for the guess.
AreaMotes MotesFor(const ParticleTable& table, const std::string& wed, uint16_t area_type, bool* own = nullptr);

// One of them now. (x, y) = where it is drawn, area px; foot = the y of the floor under it (what stands nearer than that hides it).
struct Speck {
  bool on = false;
  float x = 0, y = 0, foot = 0;
  float size = 1;             // half its width, area px
  float dx = 0, dy = 0;       // a streak: half its length along the way it flies, 0 = round
  lighting::Rgb color{1, 1, 1};
  float alpha = 0;            // 0..1
  float glow = 0;             // 0 = takes the light of the place, 1 = shines by itself
};
// The speck that belongs to a cell of the area's grid. amount up to 1 = that share of the cells has one; `layer` = another set of them.
Speck SpeckAt(Mote kind, int cx, int cy, int layer, double time, float amount);
float MoteCell(Mote kind);   // px of a cell
float MoteReach(Mote kind);  // how far from its cell one can get, px

// Embers over a fire at (x, y) on the screen; k = 0 .. EmberCount - 1.
struct Fire {
  float x = 0, y = 0, foot = 0, width = 10, power = 1;
};
int EmberCount(const Fire& f, float strength);
Speck EmberAt(const Fire& f, int k, double time);

// Seen from far off (the map screen) there is nothing to see: 1 up to 2 area px per screen pixel, 0 from 3.2 on.
float FarFade(float area_px_per_pixel);
// Smaller than a pixel it would flicker: drawn a pixel wide and fainter instead.
void AtLeastAPixel(float area_px_per_pixel, float* size, float* alpha);

}  // namespace pstf::atmosphere
