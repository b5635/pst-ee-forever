// SPDX-License-Identifier: GPL-2.0-or-later
// The in-game options panel (pure): which rows each page shows, taken from the options window's catalog (the
// same titles, blurbs, sub switches and number ranges), how a number steps, the Lua table the panel reads, and
// the two UI.MENU edits that add its buttons (the options screen in a game, the main menu's Options list).
#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "core/ini_doc.h"

namespace pstf::options {

struct OptRow {
  std::string id;      // ini id
  std::string label;
  std::string help;    // the feature's blurb
  std::string unit;    // number rows: "%", "px", ...
  bool num = false;    // false = a 0/1 switch
  int indent = 0;      // 1 = a part of the row above
  int lo = 0, hi = 1, step = 1;
};

struct OptPage {
  std::string id, title, blurb;
  std::vector<OptRow> rows;
};

// Baldur.lua switches the in-game panel shows ("lua:Section/Key"): engine options the game's own options screen
// does not have. The engine adapter (engine/game_options.*) reads and writes each one in the running game.
const std::vector<std::string>& PanelLuaKeys();
bool IsPanelLuaKey(std::string_view id);

// Pages in catalog order: each feature's ini switch, then its sub switches, then its number keys. Only ids the
// shipped ini has (`entries`) or PanelLuaKeys(), each once; other Baldur.lua rows, actions and pages left with no
// row are left out.
std::vector<OptPage> OptionPages(const std::vector<IniEntry>& entries);
const OptRow* FindRow(const std::vector<OptPage>& pages, std::string_view id);

// `cur` moved one step up (dir > 0) or down, kept in [lo, hi]. A value off the grid lands on the next grid
// point in that direction.
int StepValue(int cur, int lo, int hi, int step, int dir);
// "40 %", "450 px", "3 s"; "0 fps" reads "your display" (smooth.frame_rate).
std::string FormatValue(int v, std::string_view unit);

// Lua source: pstfOptPages = { {id=, title=, blurb=, rows={ {id=, label=, help=, num=, indent=, unit=}, ..} }, ..}
std::string PagesLua(const std::vector<OptPage>& pages);
std::string LuaString(std::string_view s);

// UI.MENU edits. Unchanged text when the place is not found (another mod rewrote the menu).
// ESC_MENU (the options screen of a game): our round button where the Android-only Import button sits.
std::string AddEscButton(const std::string& ui);
// START_OPTIONS (main menu, Options): a row in its OptionsButtons table.
std::string AddStartRow(const std::string& ui);

}  // namespace pstf::options
