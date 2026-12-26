// SPDX-License-Identifier: GPL-2.0-or-later
// The level-up icon in the portrait's top right corner ([menu] level_up_corner), pure text (no engine access). The game puts it
// in the health bar. Idea from Argent77's Level-Up Icon Tweaks; code ours. The layouts that place the portraits themselves
// (modules/tbc/ui_layout.h: the BG3 column, the classic bar with the big party) read PSTF_LVLTOP through pstfLvlSpot; the
// engine's own bar gets names on its six icons and a small layout ticker here.
// Unit test: tests/unit/test_big_layout.cpp.
#pragma once
#include <string>

#include "modules/tbc/ui_layout.h"

namespace pstf::menu {

inline std::string LevelIconLua(bool on) { return std::string("`\nPSTF_LVLTOP = ") + (on ? "1" : "0") + "\n`\n"; }

inline constexpr const char* kLevelIconFit = R"LUA(
pstfLvlKey = ''
function pstfLvlFit()
	local x, y, w, h = pstfLvlSpot()
	local key = x .. ' ' .. y
	if key == pstfLvlKey then return false end
	pstfLvlKey = key
	for p = 0, 5 do Infinity_SetArea('pstfLvl' .. p, pstfLvlBar[p + 1] + x, y, w, h) end
	return false
end
)LUA";

// UI.MENU ready for the switch. Must run after the bar layouts. *why = what was done; *ok = false: nothing to move here.
inline std::string AddLevelIcon(const std::string& ui, bool* ok, std::string* why) {
  *ok = true;
  if (ui.find("name \"pstfPortLvl0\"") != std::string::npos) return *why = "left portraits", ui;
  if (ui.find("name \"pstfClassicLvl0\"") != std::string::npos) return *why = "bottom bar with the big party", ui;
  *ok = false;
  int bg[6] = {}, icons = 0, faces = 0;
  std::string out;
  size_t from = 0;
  for (const auto& it : tbc::MenuItems(ui, "WORLD_ACTIONBAR_LEFT")) {
    const std::string text = ui.substr(it.begin, it.end - it.begin);
    int slot = -1, a[4];
    const int part = tbc::PortraitPart(text, &slot);
    if (part == 0 && tbc::ItemArea(text, a)) bg[slot] = a[0], ++faces;
    if (part != 3) continue;
    if (tbc::Has(text, "\tname ")) return *why = "another mod has named the icons", ui;
    const size_t brace = ui.find('{', it.begin) + 1;
    out += ui.substr(from, it.begin - from);
    if (!icons++) out += "\n\tlabel\n\t{\n\t\tarea 0 0 1 1\n\t\tenabled \"pstfLvlFit()\"\n\t}\n";
    out += ui.substr(it.begin, brace - it.begin) + "\n\t\tname \"pstfLvl" + std::to_string(slot) + "\"";
    from = brace;
  }
  if (icons != 6 || faces != 6) return *why = "the bottom bar is not the game's", ui;
  out += ui.substr(from);
  std::string bar;
  for (int x : bg) bar += std::to_string(x) + ", ";
  out += "\n`\npstfLvlBar = {" + bar + "}" + tbc::LevelSpotLua(ui) + kLevelIconFit + "`\n";
  *ok = true;
  *why = "the game's bottom bar";
  return out;
}

}  // namespace pstf::menu
