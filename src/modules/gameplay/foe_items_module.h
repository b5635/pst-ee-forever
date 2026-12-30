// SPDX-License-Identifier: GPL-2.0-or-later
// [gameplay] enemy_items: people carry the Planes' consumables and use them (rules and table: core/foe_items.h).
#pragma once
#include <cstdint>
#include <string>

#include "core/ini.h"

namespace pstf::foe {

void InstallFoeItems(const IniMap& ini);

// For the turn-based fight, at the start of an enemy's turn. Nothing here gives an order to use something: the turn does.
// StockForTurn: it became an enemy in the middle of the fight and gets its items now; true while they are still on their way.
bool StockForTurn(int32_t id);
// What it wants to use as its action. res empty = none; target -1 = the user itself, else a creature it names (an ally or
// the party). foe_near: an enemy it can see is close.
struct Order {
  std::string res;
  int32_t target = -1;
};
Order TurnUse(int32_t id, bool foe_near);
// The order has been given (target as in Order): from here on the module watches for the item to go, and says so.
void Ordered(int32_t id, const std::string& res, int32_t target);

}  // namespace pstf::foe
