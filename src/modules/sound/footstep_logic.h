// SPDX-License-Identifier: GPL-2.0-or-later
// Which step a Planescape body makes ([sound] footsteps). Pure: tests/unit/test_engine_names.cpp.
#pragma once
#include <string>

#include "core/engine_names.h"

namespace pstf::sound {

// Bodies that float, fly or crawl, by RESDATA.INI section. The engine goes by the floor only and would give them steps too.
constexpr bool NoFeet(int anim_id) {
  switch (AnimSection(anim_id)) {
    case 8:       // cranium rat: far too small for boots
    case 12:      // dabus
    case 14:      // Deionarra
    case 36:      // Ignus
    case 39:      // Lady of Pain
    case 40:      // lemure, crawls
    case 46:      // Morte
    case 57:      // shadows
    case 65:      // Transcendent One
    case 70:      // vargouille
    case 74:      // worm
    case 78:      // shadows
    case 79:
    case 96:      // Trias on his dais
    case 0x80E:   // Deionarra
      return true;
    default:
      return false;
  }
}

// What a body wears, by the armour type its hit sounds go by (RESDATA.INI `armor`, data/hitarmor.tsv; tests/tools/test_footsteps.py
// compares the two). Type 1 rings like mail when hit, 2 and 7 like plate; everybody else is in cloth, leather or skin.
constexpr char ArmorLetter(int anim_id) {
  switch (AnimSection(anim_id)) {
    case 6: case 13: case 29: case 31: case 73: case 84: case 85: case 86:  // armor 1
      return 'C';
    case 4: case 9: case 16: case 17: case 21: case 32: case 43: case 58: case 71: case 87: case 98: case 558:  // armor 2
    case 45: case 52:  // armor 7
      return 'P';
    default:
      return 0;
  }
}

// The floor under the feet (search map terrain), grouped as the engine's own GetSndWalk does, but grass apart from dirt. 0 = no sound.
constexpr char FloorLetter(int terrain) {
  switch (terrain) {
    case 1: return 'D';                  // dirt, sand
    case 2: case 6: return 'A';          // water
    case 3: case 9: return 'W';          // wood
    case 4: return 'T';                  // stone in tombs
    case 5: case 15: return 'G';         // rugs, grass
    case 7: return 'S';                  // stone
    default: return 0;
  }
}

// Ticks from one step to the next: every Torment body has two steps in a cycle, 16 frames walking and 12 running, a frame a tick.
constexpr int kStepTicks = 8, kRunStepTicks = 6;

constexpr int StepTakes(char floor) { return floor == 'A' ? 5 : 6; }  // tools/footsteps.py makes as many

// "PFSS3", "PFSWC1", .. (data/footsteps); "" = silent. roll = any number, picks the take.
inline std::string StepName(int anim_id, int terrain, unsigned roll) {
  const char floor = FloorLetter(terrain);
  if (!floor || NoFeet(anim_id)) return "";
  std::string s = std::string("PFS") + floor;
  if (const char armor = ArmorLetter(anim_id)) s += armor;
  return s + static_cast<char>('1' + roll % StepTakes(floor));
}

}  // namespace pstf::sound
