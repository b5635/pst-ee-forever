// SPDX-License-Identifier: GPL-2.0-or-later
// What a spell's area needs to know of a creature (its kind, a mage's caster level), and a test probe: every area search the engine runs (which creatures a spell's area holds): centre, radius, filter, line of
// sight, who asked, whom it found. The ground truth the spell area preview (modules/spellarea) is checked against. Only
// installed with env PSTF_AREA_LOG=1; nothing of it runs in a normal game. Evidence: symbols.h ("area searches").
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace pstf::engine {

struct AreaSearch {
  uint32_t caller = 0;     // rva the search returns to
  bool poly = false;       // a polygon (Cone of Cold) instead of a circle
  int x = 0, y = 0, radius = 0;
  std::vector<int> pts;    // polygon: x, y, x, y, ..
  uint8_t type[8] = {};    // the filter: EA, general, race, class, instance, specifics, gender, alignment bytes as stored
  bool sight = false;      // needs a line of sight from the centre
  bool all = false;        // the last argument: not only creatures
  std::vector<int32_t> found;
};

int CreatureGeneral(int32_t id);     // GENERAL.IDS (4 undead), -1 = no such creature
int CreatureAlignment(int32_t id);   // ALIGNMEN.IDS (0x11 lawful good .. 0x33 chaotic evil), -1 = no such creature
int CreatureRace(int32_t id);        // RACE.IDS (27 ghoul), -1 = no such creature
int CreatureFaction(int32_t id);     // FACTION.IDS (2 Dustmen), -1 = no such creature
int CreatureFacing(int32_t id);      // 0..15, 0 south, 4 west, 8 north, 12 east; -1 = no such creature
int WizardCasterLevel(int32_t id);   // the level its mage spells are cast at (GetWizardLevelCast), at least 1

bool InstallAreaSearchProbe();
// The searches since the last call, oldest first (128 at most), those made by effects and spells only.
std::vector<AreaSearch> TakeAreaSearches();
std::string DescribeAreaSearch(const AreaSearch& s);

}  // namespace pstf::engine
