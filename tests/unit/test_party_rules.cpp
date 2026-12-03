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
