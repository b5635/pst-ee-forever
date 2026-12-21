// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for the other UI mods found in UI.MENU (src/core/ui_mods.h). The marks are the ones the mods' installs
// write: Book of Torment v2.2 (lib/g-bt_ui.tpa: "--g-bt_1 (Graphics menu & skins)", "--g-bt_04 (World dialog menu)")
// and Hidden Gameplay Options 5.3 (lib/ui_checkbox.tph: an options table row {"A7_..._LABEL", ...}).
#include "core/ui_mods.h"
#include "mini_test.h"

using namespace pstf;

namespace {
const char* kBotButton = "\tbutton\n\t{\n\t\tarea\t\t698 566 138 56\n\t\ttext\t\t\"DONE_BUTTON\" --Done\n\t}\n";
const char* kBotMarks = "~--g-bt_04 (World dialog menu)\nmenu\n{\n\tname 'WORLD_DIALOG'\n}\n";
const char* kHgoRow = "graphicsToggles = {\n\t{'A7_DISABLE_MAP_ZOOM_LABEL', 'A7_DISABLE_MAP_ZOOM_DESCRIPTION', -178, 0, 0, 1},\n}\n";
}  // namespace

TEST_CASE("ui mods: vanilla has none and no log line") {
  const UiMods m = DetectUiMods("menu\n{\n\tname 'WORLD_DIALOG'\n}\n`\ngraphicsToggles = {\n\t{'VSYNC_LABEL', 'X', 3, 0, 0, 1},\n}\n`\n");
  CHECK(!m.bot && !m.bot_button && !m.hgo);
  CHECK(UiModsLine(m).empty());
}

TEST_CASE("ui mods: Book of Torment with its button, Hidden Gameplay Options after it (the order that works)") {
  const std::string ui = std::string("--g-bt_1 (Graphics menu & skins)\n") + kBotButton + kBotMarks + kHgoRow;
  const UiMods m = DetectUiMods(ui);
  CHECK(m.bot && m.bot_button && m.hgo);
  CHECK(UiModsLine(m) == "other UI mods in UI.MENU: Book of Torment, Hidden Gameplay Options");
}

TEST_CASE("ui mods: Hidden Gameplay Options first: Book of Torment's button missing, the line says the order") {
  const std::string ui = std::string(kBotMarks) + "\"A7_REVERSE_WHEEL_ZOOM_LABEL\"";
  const UiMods m = DetectUiMods(ui);
  CHECK(m.bot && !m.bot_button && m.hgo);
  const std::string line = UiModsLine(m);
  CHECK(line.find("options button is MISSING") != std::string::npos);
  CHECK(line.find("install Book of Torment first, then Hidden Gameplay Options") != std::string::npos);
  // Book of Torment alone with no button: no order advice about a mod that is not there
  const UiMods b = DetectUiMods(kBotMarks);
  CHECK(UiModsLine(b).find("another mod changed that button before it") != std::string::npos);
  CHECK(UiModsLine(b).find("Hidden") == std::string::npos);
}

TEST_CASE("ui mods: an A7_ word far from any _LABEL is not Hidden Gameplay Options") {
  CHECK(!DetectUiMods("'A7_X' " + std::string(200, ' ') + "_LABEL").hgo);
  CHECK(!DetectUiMods("A7_SOMETHING_LABEL").hgo);  // not a quoted table entry
}

TEST_CASE("ui mods: menu marks and the load line") {
  CHECK(MenuMark(2) == "\n`\npstfMenuOurs = 2\n`\n");
  bool problem = true;
  CHECK(MenuLoadedLine("2", &problem).find("loaded (start and end") != std::string::npos && !problem);
  CHECK(MenuLoadedLine("1", &problem).find("PARTLY") != std::string::npos && problem);
  CHECK(MenuLoadedLine("nil", &problem).find("NOT loaded") != std::string::npos && problem);
}
