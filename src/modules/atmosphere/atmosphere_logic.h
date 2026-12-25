// SPDX-License-Identifier: GPL-2.0-or-later
// The air and the weather, pure rules: haze and ground fog per area, Sigil's rain (when it falls, how wet the ground is, where a drop
// lands). Unit test tests/unit/test_atmosphere.cpp. The engine has rain of its own, but not for Planescape: Torment (every weather
// function returns early in ENGINE_MODE 3), so all of this is ours and only for the eye and the ear.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/net_msg.h"
#include "engine/walls.h"
#include "modules/lighting/lighting_logic.h"

namespace pstf::atmosphere {

using lighting::Rgb;

// --- Haze and ground fog ---------------------------------------------------------------------------
// How much of each an area has (assets/lighting/fog.tsv, shipped from data/fog.tsv). Row: WED fog haze r g b [wind [rain]], percents,
// the colour's hue and px a second; '?' = any character, the first row that fits counts. An area with no row has a little haze, no fog
// and a roof over it.
struct AreaAir {
  char pattern[9] = {};
  float fog = 0.0f, haze = 0.4f;  // 1 = the full amount
  Rgb hue{1, 1, 1};               // luma 1
  float wind = 0.0f;              // how fast the fog travels, area px a second; 0 = it only hovers
  float rain = 0.0f;              // how much of a shower reaches it: 1 under Sigil's open sky, 0 anywhere else
};
std::vector<AreaAir> ParseAreaAir(const std::string& text);
AreaAir AirFor(const std::vector<AreaAir>& table, const std::string& wed);
// Fog lies on the floor: its share left h px above it (1 on the floor, 0 from kFogTop up). A creature's own height counts for its pixels.
constexpr float kFogTop = 150.0f, kFogScale = 42.0f;
float FogFall(float h);
// On a creature it stops sooner: all of it at the feet, half at the knees, none from the waist up (a standing body is about 70 px).
constexpr float kBodyFogTop = 36.0f;
float BodyFogFall(float h);
// More fog at night, less by day (n = Nightness). An area with no day (underground, indoors, the planes) always has all of its own.
float FogForHour(float n, bool has_day);
// The air stands still while the world does; a long gap (loading, a menu screen) does not make it jump.
double AirClock(double seconds, double elapsed_ms, bool running);

// --- When it rains -----------------------------------------------------------------------------------
// Worked out from the world clock alone, so it is the same again after a load, a journey or a rest and nothing is saved. The day is cut
// into slots of three game hours; `chance` percent of them have one shower of 5 to 10 minutes somewhere inside.
struct Weather {
  float rain = 0;  // 0..1, a shower's own strength included
  float wet = 0;   // 0..1, how wet the ground is: fills slower than the rain comes, dries much slower
};
constexpr uint32_t kTicksPerSecond = 15;
constexpr uint32_t kSlotTicks = 900 * kTicksPerSecond;
constexpr float kFadeIn = 25, kFadeOut = 30, kSoak = 45, kDry = 150;  // seconds
struct Shower {
  bool falls = false;
  float start = 0, length = 0;  // seconds into the slot
  float strength = 0;           // 0.55..1
};
Shower ShowerOf(uint32_t slot, int chance);
Weather WeatherAt(uint32_t ticks, int chance);
// What is shown moves toward what it should be, so a clock that jumps (a rest) or a word from the host never snaps.
float Toward(float shown, float target, double seconds);

// The host's word to the guests (NetMsg::Weather). A guest never works out weather of its own.
struct WeatherMsg {
  uint8_t rain = 0, wet = 0;
  std::string Pack() const;
  bool Read(net::NetReader& r);
};
WeatherMsg PackWeather(const Weather& w);
Weather Unpack(const WeatherMsg& m);
constexpr uint32_t kWeatherMs = 1000, kClearMs = 5000;  // how often the host says it: while there is any, else
constexpr uint32_t kSilentMs = 20000;                   // no word for this long: it clears up
// Whose weather counts: a guest's own clock and its own `chance` never do.
Weather WeatherFor(net::NetRole role, const Weather& own, const Weather& heard, bool heard_lately);

// --- Where it lands ----------------------------------------------------------------------------------
// The floor under the open sky, in cells of kCell px. The height map says what is floor (under kFloorTop px); the WED wall polygons say
// what hides creatures: one with no line on the floor hangs overhead (an arch, a roof), and floor right below it on the screen is dry.
constexpr int kCell = 4;
constexpr float kFloorTop = 6.0f;
constexpr int kShelter = 64;    // px below the edge of an arch that stay dry
constexpr int kRoofWidth = 28;  // px: narrower things overhead (spikes, chains) keep nothing dry
struct Outline {
  bool overhead = false;  // no baseline
  std::vector<engine::WallPt> pts;
};
// Where one can walk: the search map's terrain, 1 = passable, creatures and doors left out.
constexpr int kWalkW = 16, kWalkH = 12;  // px of a cell
struct WalkMap {
  int w = 0, h = 0;
  std::vector<uint8_t> ok;
  float At(float x, float y) const;  // 0..1, blended between the cells' middles so that its edges are no staircase
};
struct Surface {
  int w = 0, h = 0;
  std::vector<uint8_t> open;     // 255 = walkable floor in the rain, 0 = a wall, a roof, dry floor, where nobody can walk; soft edges
  std::vector<uint8_t> sheltered;  // 1 = under an arch: no drop falls there
  std::vector<uint16_t> height;  // px
  bool empty() const { return open.empty(); }
  float Open(float x, float y) const;
  float Height(float x, float y) const;
  bool Sheltered(float x, float y) const;
  double OpenShare() const;
};
Surface BuildSurface(const lighting::SceneMap& height, const std::vector<Outline>& outlines, const WalkMap& walk);

// --- Drops -------------------------------------------------------------------------------------------
// A drop belongs to a cell of the area's grid and to a time, nothing else: it stays where it is while the view moves, and stops in a pause.
constexpr float kFallPx = 460.0f, kFallSpeed = 980.0f;  // how far up the screen a drop comes into view, px a second
constexpr float kSplash = 0.32f;                        // seconds
constexpr float kSlant = -0.11f;                        // px across per px down
struct Drop {
  bool on = false;
  float x = 0, y = 0;    // where it ends, area px
  float above = 0;       // px left to fall; 0 = it has landed
  float splash = -1;     // 0..1 while it splashes
  float size = 1;        // 0.7..1.3
};
Drop DropAt(int cx, int cy, float cell, double time, float rain);
// Cell size for a view of this many area px: at most `most` drops.
float DropCell(float view_w, float view_h, int most);

}  // namespace pstf::atmosphere
