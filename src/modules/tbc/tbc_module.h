// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/ini.h"

namespace pstf::tbc {

// Turn-based combat ([tbc] enabled=1). Off = no hooks installed, vanilla real time.
bool InstallTbc(const IniMap& ini);

// A turn-based fight is running (false in real time and between fights).
bool FightRunning();

// The player plays turn-based: a fight that starts now is one (false with combat off or in real time).
bool TurnBasedMode();

// The foe a click would attack now (the plain attack cursor, Trip and the weapon actions that strike at one), or the one the
// attack of the turn is on its way to. -1: none, or its ring is drawn already (Cleave, Piercing Shot).
int32_t AttackAim();

// Turn Undead's button is under the mouse in its owner's turn: how far it reaches (area px) and whom it may turn or destroy.
struct TurnAim {
  int32_t priest = -1;  // -1: not hovered
  int reach = 0;
  std::vector<int32_t> takes;
};
TurnAim TurnUndeadAim();

// The spells and items whose effects are on a creature, those of nameless effects too (Strength's, status.h). Empty with combat off.
std::vector<std::string> RunningSpells(int32_t id);

// Multiplayer: a creature another PC runs is held, as that PC last said (its effects are not here to ask).
bool RemoteParalyzed(int32_t id);

}  // namespace pstf::tbc
