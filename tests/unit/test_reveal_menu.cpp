// SPDX-License-Identifier: GPL-2.0-or-later
#include "mini_test.h"
#include "modules/menu/reveal_menu.h"

using namespace pstf::menu;

namespace {
// WORLD_ACTIONBAR as PST:EE 3.2.2's UI.MENU has it (handlers shortened), then the next menu.
const char* kBar =
    "menu\n{\n\tname \"WORLD_ACTIONBAR\"\n\talign center bottom\n\tsize 1024 85\n\tignoreEsc\n\tonOpen\n\t\"\n"
    "\t\ttoolbarTop = 85\n\t\"\n\tonClose\n\t\"\n\t\tInfinity_PopMenu('WORLD_ACTIONBAR_LEFT')\n\t\"\n}\n"
    "menu\n{\n\tname 'WORLD_QUICKLOOT'\n\tonOpen\n\t\"\n\t\tx = 1\n\t\"\n}\n";
}  // namespace

TEST_CASE("reveal menu: the bottom bar opens and closes it, nothing else changes") {
  bool added = false;
  const std::string out = AddRevealPush(kBar, &added);
  CHECK(added);
  const size_t push = out.find("if not isTouchActionbar() then Infinity_PushMenu('PSTF_REVEAL') end");
  const size_t pop = out.find("Infinity_PopMenu('PSTF_REVEAL')");
  const size_t quickloot = out.find("WORLD_QUICKLOOT");
  CHECK(push != std::string::npos && pop != std::string::npos);
  CHECK(push < out.find("toolbarTop = 85") && pop < out.find("Infinity_PopMenu('WORLD_ACTIONBAR_LEFT')"));
  CHECK(push < quickloot && pop < quickloot);
  const std::string push_line = "\t\tif not isTouchActionbar() then Infinity_PushMenu('PSTF_REVEAL') end\n";
  const std::string pop_line = "\t\tInfinity_PopMenu('PSTF_REVEAL')\n";
  CHECK(out.size() == std::string(kBar).size() + push_line.size() + pop_line.size());  // only the two lines
}

TEST_CASE("reveal menu: the game's UI.MENU has CRLF line ends: the lines go in with CRLF") {
  std::string crlf;
  for (const char* c = kBar; *c; ++c) {
    if (*c == '\n') crlf += '\r';
    crlf += *c;
  }
  bool added = false;
  const std::string out = AddRevealPush(crlf, &added);
  CHECK(added);
  CHECK(out.find("\t\"\r\n\t\tif not isTouchActionbar() then Infinity_PushMenu('PSTF_REVEAL') end\r\n\t\ttoolbarTop") !=
        std::string::npos);
  CHECK(out.find("Infinity_PopMenu('PSTF_REVEAL')\r\n\t\tInfinity_PopMenu('WORLD_ACTIONBAR_LEFT')") != std::string::npos);
}

TEST_CASE("reveal menu: a bar menu without the handlers is left as it is") {
  bool added = true;
  const std::string ui = "menu\n{\n\tname 'OTHER'\n}\n";
  CHECK(AddRevealPush(ui, &added) == ui);
  CHECK(!added);
  const std::string no_close = "menu\n{\n\tname \"WORLD_ACTIONBAR\"\n\tonOpen\n\t\"\n\t\"\n}\nmenu\n{\n\tonClose\n\t\"\n\t\"\n}\n";
  CHECK(AddRevealPush(no_close, &added) == no_close);  // the onClose belongs to the next menu
  CHECK(!added);
}

TEST_CASE("reveal menu: the button is the engine's magnifier, shown only while switched on") {
  const std::string on = RevealMenu(true), off = RevealMenu(false);
  CHECK(on.find("PSTF_REVEAL = 1") != std::string::npos && off.find("PSTF_REVEAL = 0") != std::string::npos);
  CHECK(on.find("name 'PSTF_REVEAL'") != std::string::npos && on.find("bam \"CIRCBUTT\"") != std::string::npos);
  CHECK(on.find("enabled \"pstfRevealLayout()\"") != std::string::npos);
  CHECK(on.find("worldScreen:SetHighlightEnabled(on)") != std::string::npos);
  CHECK(on.find("return pstfRevealOn() and 10 or 15") != std::string::npos);  // CIRCBUTT: lit / dark magnifier
}

TEST_CASE("reveal menu: the magnifier's spot is its own layout, not a side effect of the Empty label") {
  const std::string on = RevealMenu(true);
  const size_t layout = on.find("function pstfRevealLayout()");
  const size_t tick = on.find("function pstfEmptyTick()");
  CHECK(layout != std::string::npos && tick != std::string::npos);
  CHECK(on.find("Infinity_SetArea('pstfReveal'", layout) != std::string::npos);  // the layout puts the button
  CHECK(on.find("return pstfRevealShown()", layout) != std::string::npos);       // and answers with the shown flag
  // the classic bar's plaque sits at this end: the magnifier goes right of it (8 px gap) with its centre on the
  // Quickloot bar's centre, lifted above the plaque only where the screen is too narrow for the two side by side;
  // BG3 / no HUD keep the old spot over the bar
  CHECK(on.find("local gx = pstfModeAt[1] + pstfModeAt[3] + 8", layout) != std::string::npos);
  CHECK(on.find("x, y = gx, oy - 10", layout) != std::string::npos);
  CHECK(on.find("y = oy - 40", layout) != std::string::npos);
  CHECK(on.find("Infinity_SetArea('pstfReveal'", tick) == std::string::npos);    // the label's tick lays out no button
  CHECK(on.find("Infinity_SetArea('pstfEmpty'", tick) != std::string::npos);     // the tick lays out the label
  CHECK(on.find("enabled \"not pstfThru and pstfEmptyTick()\"") != std::string::npos);
}
