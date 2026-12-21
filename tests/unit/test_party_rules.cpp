// SPDX-License-Identifier: GPL-2.0-or-later
// 8-member party: the Player-series extension of dialogue actions and the save guard (party_rules.h).
#include <string>

#include "mini_test.h"
#include "modules/party/party_rules.h"

using namespace pstf;

// DMEBBETH action 6 / DWSCROLL action 3 as the game ships them.
static const char kMebbeth[] =
    "FullHeal(Player1)\r\nFullHeal(Player2)\r\nFullHeal(Player3)\r\nFullHeal(Player4)\r\nFullHeal(Player5)\r\n"
    "FullHeal(Player6)\r\nFadeToColor([20.0],0)\r\nWait(1)\r\nFadeFromColor([20.0],0)\r\n";

TEST_CASE("party rules: FullHeal(Player1..6) gets members 7 and 8 by script name") {
  int added = 0;
  const std::string out = party::ExtendPlayerSeries(kMebbeth, {"Nordom", "Grace"}, &added);
  CHECK(added == 2);
  CHECK(out ==
        "FullHeal(Player1)\r\nFullHeal(Player2)\r\nFullHeal(Player3)\r\nFullHeal(Player4)\r\nFullHeal(Player5)\r\n"
        "FullHeal(Player6)\r\nFullHeal(\"Nordom\")\r\nFullHeal(\"Grace\")\r\nFadeToColor([20.0],0)\r\nWait(1)\r\n"
        "FadeFromColor([20.0],0)\r\n");
}

TEST_CASE("party rules: D610POR3's ClearActions series, one extra member") {
  const std::string in =
      "SetGlobal(\"to0700_Active\",\"AR0610\",1)\r\nClearActions(Player5)\r\nClearActions(Player6)\r\n"
      "SetPortalCursor(\"NEExit\",PORTAL_CURSOR_VISIBLE,FALSE)\r\n";
  int added = 0;
  const std::string out = party::ExtendPlayerSeries(in, {"", "Vhail"}, &added);  // slot 7 empty
  CHECK(added == 1);
  CHECK(out.find("ClearActions(Player6)\r\nClearActions(\"Vhail\")\r\nSetPortalCursor") != std::string::npos);
}

TEST_CASE("party rules: no twin, other objects and no members leave the text alone") {
  int added = 5;
  // Player6 alone with no Player5 line of the same shape: not a series.
  const std::string lone = "FullHeal(Player6)\r\nFullHeal(Player1)\r\n";
  CHECK(party::ExtendPlayerSeries(lone, {"Grace"}, &added) == lone);
  CHECK(added == 0);
  // Player6Fill is another object; a line naming Player5 and Player6 is not Player6-only.
  const std::string fill = "Kill(Player5Fill)\r\nKill(Player6Fill)\r\nGive(Player5,Player6)\r\n";
  CHECK(party::ExtendPlayerSeries(fill, {"Grace"}, &added) == fill);
  CHECK(added == 0);
  // No members past the 6th.
  CHECK(party::ExtendPlayerSeries(kMebbeth, {}, &added) == kMebbeth);
  CHECK(party::ExtendPlayerSeries(kMebbeth, {"", ""}, &added) == kMebbeth);
  // Different shapes (a point) do not pair up.
  const std::string shapes = "JumpToPoint(Player5,[10.20])\r\nMoveToObject(Player6,Player6)\r\n";
  CHECK(party::ExtendPlayerSeries(shapes, {"Grace"}, &added) == shapes);
}

TEST_CASE("party rules: case, spacing and a last line without an ending") {
  int added = 0;
  const std::string out = party::ExtendPlayerSeries("  fullheal(PLAYER5)\nFullHeal(player6)", {"Grace"}, &added);
  CHECK(added == 1);
  CHECK(out == "  fullheal(PLAYER5)\nFullHeal(player6)\r\nFullHeal(\"Grace\")");
}

TEST_CASE("party rules: the save guard keeps a sound party as it is") {
  int32_t fixed[8] = {10, 11, 12, 13, 14, 15, 17, 16};
  int32_t order[8] = {10, 11, 12, 13, 14, 15, 16, 17};
  int16_t count = 8;
  CHECK(!party::SanitizeParty(fixed, order, &count, 8));
  CHECK(order[6] == 16 && order[7] == 17 && count == 8);
  int32_t f2[8] = {10, -1, 12, -1, -1, -1, -1, -1};
  int32_t o2[8] = {12, 10, -1, -1, -1, -1, -1, -1};
  int16_t c2 = 2;
  CHECK(!party::SanitizeParty(f2, o2, &c2, 8));
}

TEST_CASE("party rules: the save guard rebuilds a broken join order") {
  // A duplicate and a stray id in the order, member 16 missing, count one too high.
  int32_t fixed[8] = {10, 11, 12, 13, 14, 15, 16, -1};
  int32_t order[8] = {10, 11, 11, 99, 12, 13, 14, 15};
  int16_t count = 8;
  CHECK(party::SanitizeParty(fixed, order, &count, 8));
  const int32_t want[8] = {10, 11, 12, 13, 14, 15, 16, -1};
  for (int i = 0; i < 8; ++i) CHECK(order[i] == want[i]);
  CHECK(count == 7);
  // A duplicate portrait slot: the later one goes.
  int32_t f2[8] = {10, 11, 10, -1, -1, -1, -1, -1};
  int32_t o2[8] = {10, 11, -1, -1, -1, -1, -1, -1};
  int16_t c2 = 2;
  CHECK(party::SanitizeParty(f2, o2, &c2, 8));
  CHECK(f2[2] == -1 && c2 == 2);
}

// Reform Party (pick_party.h): the engine's six-slot WORLD_PICKPARTY, built as UI.MENU writes it.
#include "modules/party/pick_party.h"
#include "modules/party/save_list.h"

static std::string PickMenu() {
  static const int kX[6] = {252, 334, 417, 501, 585, 669};
  std::string m =
      "`\n\tfunction getPickBackground(num)\n\t\treturn \"topem\"\n\tend\n`\nmenu\n{\n\tname 'WORLD_PICKPARTY'\n"
      "\talign center bottom\n\tsize 1024 85\n\tonOpen \"confirmRemove = nil; Infinity_SetBackground('BACKGROUND_PICKPARTY')\"\n";
  for (int k = 0; k < 6; ++k) {
    const std::string n = std::to_string(k);
    m += "\tlabel\n\t{\n\t\tarea " + std::to_string(kX[k]) + " 5 80 63\n\t\tmosaic lua \"getPickBackground(" + n + ")\"\n\t}\n";
    m += "\tbutton\n\t{\n\t\tarea " + std::to_string(kX[k] + 2) + " 7 76 59\n\t\tbam lua \"worldScreen:GetPickPartyPortrait(" + n +
         ")\"\n\t\tglow lua \"getPickEmptySlotGlow(" + n + ")\"\n\t\tgreyscale lua \"worldScreen:IsPickPartySpriteDead(" + n +
         ")\"\n\t\taction\n\t\t\"\n\t\t\tworldScreen:OnPickPartyPortraitButtonClick(" + n + ")\n\t\t\"\n\t}\n";
  }
  m += "\tbutton\n\t{\n\t\tenabled \"not confirmRemove\"\n\t\tarea 845 3 145 39\n\t\tbam SHRTBUTT\n\t}\n"
       "\tbutton\n\t{\n\t\tenabled \"not confirmRemove\"\n\t\tarea 845 40 145 39\n\t\tbam SHRTBUTT\n\t}\n"
       "\tbutton\n\t{\n\t\tenabled \"confirmRemove\"\n\t\tarea 845 3 145 39\n\t\tbam SHRTBUTT\n\t}\n"
       "\tbutton\n\t{\n\t\tenabled \"confirmRemove\"\n\t\tarea 845 40 145 39\n\t\tbam SHRTBUTT\n\t}\n"
       "\ttext\n\t{\n\t\tenabled \"not reformFromRecord\" -- only display the help text when party overflows.\n"
       "\t\tarea 215 72 586 10\n\t\ttext \"REFORM_HELP_NORMAL\"\n\t\ttext style \"normal_parchment\"\n\t}\n"
       "\tlabel\n\t{\n\t\tenabled \"confirmRemove\"\n\t\tarea 240 1 517 83\n\t\tmosaic \"REFCONF\"\n\t}\n"
       "\ttext\n\t{\n\t\tenabled \"confirmRemove\"\n\t\tarea 244 7 508 73\n\t\ttext \"CONFIRM_REMOVE_NORMAL\"\n\t}\n"
       "\t\n}\nmenu\n{\n\tname 'NEXT'\n\tlabel\n\t{\n\t\tarea 300 5 80 63\n\t}\n}\n";
  return m;
}

static int Count(const std::string& s, const std::string& what) {
  int n = 0;
  for (size_t at = s.find(what); at != std::string::npos; at = s.find(what, at + 1)) ++n;
  return n;
}

TEST_CASE("party pick: Reform Party keeps the engine's slots and moves the buttons right") {
  const std::string ui = PickMenu();
  std::string why = "x";
  const std::string out = party::PickPartyLayout(ui, 7, &why);
  CHECK(why.empty());
  for (int k = 0; k < 7; ++k) {
    const std::string n = "(" + std::to_string(k) + ")";
    CHECK_MSG(Count(out, "getPickBackground" + n + "\"") == 1, n.c_str());
    CHECK_MSG(Count(out, "GetPickPartyPortrait" + n) == 1, n.c_str());
    CHECK_MSG(Count(out, "OnPickPartyPortraitButtonClick" + n) == 1, n.c_str());
    CHECK_MSG(Count(out, "IsPickPartySpriteDead" + n) == 1, n.c_str());
    CHECK_MSG(Count(out, "getPickEmptySlotGlow" + n) == 1, n.c_str());
    // the engine's six slots stay exactly where the engine put them; the extra ones continue its last step
    CHECK_MSG(Count(out, "area " + std::to_string(party::PickSlotX(k, 7)) + " 5 80 63") == 1, n.c_str());
    CHECK_MSG(Count(out, "area " + std::to_string(party::PickSlotX(k, 7) + 2) + " 7 76 59") == 1, n.c_str());
  }
  CHECK(Count(out, "GetPickPartyPortrait(7)") == 0);  // no eighth (joiner) slot: it could only stand empty
  CHECK(party::PickSlotX(0, 7) == 252 && party::PickSlotX(5, 7) == 669 && party::PickSlotX(6, 7) == 753);
  CHECK(party::PickSlotX(7, 8) == 837);
  // the row ends at 833, so the buttons, the menu and the panel follow: the engine's own gap (96) and margin (34)
  CHECK(party::PickRowEnd(7) == 833 && party::PickButtonX(7) == 929 && party::PickMenuW(7) == 1108);
  CHECK(party::PickRowEnd(8) == 917 && party::PickButtonX(8) == 1013 && party::PickMenuW(8) == 1192);
  CHECK(party::PickRowEnd(6) == 749 && party::PickButtonX(6) == 845 && party::PickMenuW(6) == 1024);  // the vanilla menu
  CHECK(Count(out, "size 1108 85") == 1 && Count(out, "size 1024 85") == 0);
  // all four SHRTBUTT buttons (Remove, Done, and the confirm pair) move to 929, the panel and text re-center on the row
  CHECK(Count(out, "area 929 3 145 39") == 2 && Count(out, "area 929 40 145 39") == 2);
  CHECK(Count(out, "area 845 3 145 39") == 0 && Count(out, "area 845 40 145 39") == 0);
  CHECK(Count(out, "area 240 1 601 83") == 1);   // the confirm panel: row end + 8 - its left edge
  CHECK(Count(out, "area 257 72 586 10") == 1);  // the help text: row centre + 8 - half its width
  CHECK(Count(out, "area 286 7 508 73") == 1);   // the confirm text: row centre - 2 - half its width
  // the slot 6 button comes before the Remove button, and the next menu is untouched
  CHECK(out.find("OnPickPartyPortraitButtonClick(6)") < out.find("area 929"));
  CHECK(out.substr(out.find("name 'NEXT'")) == ui.substr(ui.find("name 'NEXT'")));
  std::string head = ui.substr(0, ui.find("\tlabel"));
  party::pick_detail::ReplaceAll(head, "size 1024 85", "size 1108 85");
  CHECK(out.substr(0, out.find("\tlabel")) == head);
  // eight: the row, the buttons and the panel grow again the same way
  const std::string out8 = party::PickPartyLayout(ui, 8, &why);
  CHECK(why.empty());
  CHECK(Count(out8, "area 837 5 80 63") == 1 && Count(out8, "area 839 7 76 59") == 1);
  CHECK(Count(out8, "size 1192 85") == 1 && Count(out8, "area 1013 3 145 39") == 2);
  CHECK(Count(out8, "area 240 1 685 83") == 1 && Count(out8, "area 299 72 586 10") == 1 && Count(out8, "area 328 7 508 73") == 1);
  // the engine's own menu with 6, or run twice: as it is
  CHECK(party::PickPartyLayout(ui, 6, &why) == ui && !why.empty());
  CHECK(party::PickPartyLayout(out, 7, &why) == out && why == "the menu already has a seventh slot");
  CHECK(party::PickPartyLayout("menu\n{\n}\n", 7, &why) == "menu\n{\n}\n" && why == "no WORLD_PICKPARTY menu");
}

TEST_CASE("party pick: menus before Reform Party keep their own size") {
  const std::string bar =
      "menu\n{\n\tname 'WORLD_ACTIONBAR'\n\talign center bottom\n\tsize 1024 85\n"
      "\tlabel\n\t{\n\t\tarea 0 0 1024 85\n\t}\n}\n";
  const std::string ui = bar + PickMenu();
  std::string why = "x";
  const std::string out = party::PickPartyLayout(ui, 7, &why);
  CHECK(why.empty());
  CHECK(out.substr(0, bar.size()) == bar);  // the bottom bar is untouched
  CHECK(Count(out, "size 1024 85") == 1 && Count(out, "size 1108 85") == 1);
  CHECK(out.find("size 1108 85") > out.find("name 'WORLD_PICKPARTY'"));
}

TEST_CASE("party saves: the save and load rows get portraits 7 and 8") {
  std::string ui;
  for (const char* menu : {"LOAD", "SAVE"}) {
    ui += std::string("menu\n{\n\tname '") + menu + "'\n\tlist\n\t{\n\t\tcolumn\n\t\t{\n";
    for (int k = 0; k < 6; ++k) {
      const std::string n = std::to_string(k);
      ui += "\t\t\tlabel\n\t\t\t{\n\t\t\t\tarea " + std::to_string(345 + 28 * k) + " 66 27 27\n\t\t\t\tenabled\t\t \"gameSaves.files[rowNumber].hasPortrait" + n +
            "\"\n\t\t\t\tbitmap res \"gameSaves.files[rowNumber].portrait" + n + "\"\n\t\t\t\talign center center\n\t\t\t}\n";
    }
    ui += "\t\t}\n\t\tarea -3 80 1024 598\n\t}\n}\n";
  }
  std::string why = "x";
  const std::string out = party::SaveListLayout(ui, 8, &why);
  CHECK(why.empty());
  CHECK(Count(out, "area 513 66 27 27") == 2 && Count(out, "area 541 66 27 27") == 2);  // 28 px apart, both menus
  for (int k = 0; k < 8; ++k) {
    const std::string n = std::to_string(k);
    CHECK_MSG(Count(out, "].portrait" + n + "\"") == 2, n.c_str());
    CHECK_MSG(Count(out, "].hasPortrait" + n + "\"") == 2, n.c_str());
  }
  CHECK(Count(out, "{") == Count(out, "}") && Count(out, "label") == 16);
  CHECK(out.find("].portrait7\"") < out.find("area -3 80"));  // inside the row
  CHECK(party::SaveListLayout(ui, 6, &why) == ui && !why.empty());
  CHECK(party::SaveListLayout(out, 8, &why) == out && why == "the save rows already have a seventh portrait");
  CHECK(party::SaveListLayout("menu\n{\n}\n", 8, &why) == "menu\n{\n}\n" && !why.empty());
}
