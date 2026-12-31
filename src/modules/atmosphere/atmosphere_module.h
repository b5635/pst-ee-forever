// SPDX-License-Identifier: GPL-2.0-or-later
// Module: the air and the weather ([atmosphere]): haze, ground fog and Sigil's rain. The lighting pass draws the haze and the fog with
// what Frame() gives it and calls DrawRain() right after, so all three need the lighting pack. Eye and ear only: no script, no saved game
// and no dice roll sees any of it. In multiplayer the host's game says what the weather is (NetMsg::Weather); a guest's only shows it.
#pragma once
#include <cstdint>
#include <string>

#include "core/ini.h"
#include "modules/atmosphere/atmosphere_logic.h"

namespace pstf::engine { struct Gl; }
namespace pstf::atmosphere {

void InstallAtmosphere(const IniMap& ini);  // after the net bus, before the lighting

void EnterArea(const std::string& wed);
struct Air {
  float fog = 0, haze = 0;  // 0 = none
  Rgb tint{1, 1, 1};
  float wind = 0;
  bool volumetric = false;   // the ground fog as layers with light and shadow in them (lighting/volume_fog.h), else flat
  float volume_light = 1;    // how much lamps and spells light those
  double time = 0;           // seconds the air has moved (AirClock)
  float rain = 0, wet = 0;   // 0..1, as shown here now
  float particles = 0;       // dust, ash, embers .. (particles.h): 1 = as the table has it, 0 = off
};
// Once per drawn frame. night = Nightness, hour = the engine's own night tint when the picture keeps it.
Air Frame(float night, bool has_day, const Rgb& hour);  // has_day = the area has the day and night cycle
// An [atmosphere] key (without the section) while the game runs. False = not one of them.
bool SetByName(const std::string& key, double value);

struct RainScene {
  lighting::ViewMap vm;
  int vx = 0, vy = 0, vw = 0, vh = 0;
  unsigned draw_fbo = 0;
  unsigned scene_tex = 0;  // viewport-sized, ours to copy the lit picture into
  unsigned height_tex = 0, info_tex = 0, cov_tex = 0, air_tex = 0;  // 0 = not there this frame
  unsigned mark_tex = 0;  // the UI marks shown unlit (window px), 0 = none: the wet ground leaves them as they are
  const lighting::SceneMap* height = nullptr;
  Rgb ambient{1, 1, 1};
  float shown = 1;  // engine::SceneShown
  uint64_t area = 0;
};
// Wet ground, falling rain and splashes over the lit picture. Inside the lighting composite: it saves and puts back the GL state.
void DrawRain(const engine::Gl& gl, const RainScene& s);

}  // namespace pstf::atmosphere
