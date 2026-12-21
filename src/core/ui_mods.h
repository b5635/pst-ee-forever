// SPDX-License-Identifier: GPL-2.0-or-later
// Other UI mods in the loaded UI.MENU, by the marks their WeiDU installs leave, for one log line at load:
// a report about another mod then starts from the log. Pure (no engine access), unit-tested in
// tests/unit/test_ui_mods.cpp.
//
// Book of Torment (szef501, v2.2, lib/g-bt_ui.tpa) marks every piece it adds with a Lua comment "--g-bt_NN (...)".
// Its options button ("Book of Torment" on the Graphics screen, piece "--g-bt_1 (Graphics menu & skins)") replaces
// the Graphics screen's Done button found by a regex on the vanilla loop; WeiDU skips it without an error when the
// loop was changed first. Hidden Gameplay Options (Argent77, A7-HiddenGameplayOptions 5.3) changes that loop for its
// PST:EE Graphics options (Disable Area Map Zoom, Reverse Mouse Wheel Zoom, Disable Movies), and every option it
// adds names a label variable "A7_..._LABEL" in the options tables.
#pragma once
#include <string>

namespace pstf {

struct UiMods {
  bool bot = false;         // Book of Torment
  bool bot_button = false;  // its options button piece is there
  bool hgo = false;         // Hidden Gameplay Options (at least one option added to the options tables)
};

inline UiMods DetectUiMods(const std::string& ui) {
  UiMods m;
  m.bot = ui.find("--g-bt_") != std::string::npos;
  m.bot_button = ui.find("--g-bt_1 (") != std::string::npos;
  for (const char* q : {"\"A7_", "'A7_"}) {
    const size_t a = ui.find(q);
    if (a != std::string::npos && ui.find("_LABEL", a) != std::string::npos && ui.find("_LABEL", a) - a < 80) m.hgo = true;
  }
  return m;
}

// The log line for the mods found; "" when there are none.
inline std::string UiModsLine(const UiMods& m) {
  if (!m.bot && !m.hgo) return "";
  std::string s = "other UI mods in UI.MENU: ";
  if (m.bot) s += "Book of Torment";
  if (m.hgo) s += std::string(m.bot ? ", " : "") + "Hidden Gameplay Options";
  if (m.bot && !m.bot_button)
    s += std::string("; Book of Torment's options button is MISSING (its install did not find the Graphics screen's Done "
                     "button") +
         (m.hgo ? ": Hidden Gameplay Options was installed before it; install Book of Torment first, then Hidden Gameplay "
                  "Options)"
                : ": another mod changed that button before it)");
  return s;
}

// Lua for the start and the end of pst_forever's own menu text: each sets pstfMenuOurs, so after the load the value
// says how much of it the engine loaded (nil = none, 1 = the start only, 2 = all of it).
inline std::string MenuMark(int n) { return "\n`\npstfMenuOurs = " + std::to_string(n) + "\n`\n"; }

// The log line for the value of pstfMenuOurs after a load ("nil", "1", "2"); empty `problem` = all loaded.
inline std::string MenuLoadedLine(const std::string& value, bool* problem) {
  *problem = value != "2";
  if (value == "2") return "pst_forever menus loaded (start and end marks seen)";
  if (value == "1")
    return "pst_forever menus only PARTLY loaded (start mark seen, end mark not): a piece of ours stopped the load; the "
           "menus after it (combat HUD and others) are missing";
  return "pst_forever menus NOT loaded (no start mark): the engine stopped reading UI.MENU before our part, most likely "
         "at a broken entry another mod's install left earlier in the file; the combat HUD and our other screens are "
         "missing";
}

}  // namespace pstf
