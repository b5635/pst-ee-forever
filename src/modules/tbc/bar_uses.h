// SPDX-License-Identifier: GPL-2.0-or-later
// [tbc] bar_uses: the number in the bottom right corner of a hotbar button, how often it can still be used. Pure.
#pragma once

namespace pstf::tbc {

// The engine's action bar states as the hotbar reads them (hud.cpp pstfBarRows).
enum BarRow { kRowWeapons = 1, kRowSpells = 2, kRowItems = 3, kRowAbilities = 4 };

// `count` = the button's own number: how many are in the stack, how often the spell is memorised (0 for an item that does not
// stack). `charges` = the charges of an item that does not stack, 0 when it has none to use up. -1 = no number on the button.
constexpr int ButtonUses(int row, int count, int charges, bool disabled) {
  if (count > 0) return count;
  if (row == kRowWeapons || row == kRowItems) return charges > 0 ? charges : -1;
  return disabled ? 0 : -1;  // a spell or ability that is all cast; a usable one with no number has no limit
}

}  // namespace pstf::tbc
