// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for the multiplayer prototype (src/modules/mp): the UI.MENU edits (mp_menu.h) on a small UI.MENU built
// from the anchors PSTEE-PassCoop's build_ui.ps1 expects in PST:EE 3.2.2's own file, and the jump arithmetic of the
// engine fixes (mp_patches.h) against the targets PassCoop's patch_exe.ps1 asserts.
extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}
#include "engine/symbols.h"
#include "mini_test.h"
#include "modules/mp/mp_bark.h"
#include "modules/mp/mp_home.h"
#include "modules/mp/mp_menu.h"
#include "modules/mp/mp_patches.h"

using namespace pstf;

namespace {
// The parts of PST's UI.MENU the edits touch (CRLF, tabs, as the game file has them).
std::string PstUi() {
  return "menu\r\n{\r\n\tname 'LuaMessageBox'\r\n\tlabel\r\n\t{\r\n\t}\r\n}\r\n"
         "menu\r\n{\r\n\tname 'START_MAIN'\r\n\tonOpen\r\n\t\"\r\n\t\thasSaveGames = game:HasSaveGames()\r\n\t\"\r\n"
         "\tbutton\r\n\t{\r\n\t\ttext \"NEW_GAME_BUTTON\"\r\n\t}\r\n}\r\n"
         "`\r\n\tfunction getDialogRowClickable(row)\r\n\t\treturn dialogTable[row].marker ~= nil\r\n\tend\r\n"
         "\tfunction getDialogEntryText(row)\r\n\t\tlocal text = dialogTable[row].text\r\n\t\treturn text\r\n\tend\r\n"
         "\tfunction addDialogMessage(text,marker,makeTop)\r\n\t\tlocal tab = {}\r\n\tend\r\n`\r\n"
         "menu\r\n{\r\n\tname 'WORLD_DIALOG'\r\n\tonOpen\r\n\t\"\r\n\t\t\tInfinity_SetBackground('BACKGROUND_DIALOG')\r\n\t\"\r\n"
         "\tlist\r\n\t{\r\n\t\taction\r\n\t\t\"\r\n"
         "\t\t\tif(not getDialogRowClickable(worldPlayerDialogSelection)) then return end\r\n"
         "\t\t\tworldScreen:OnDialogReplyClick(dialogTable[worldPlayerDialogSelection].marker)\r\n"
         "\t\t\tworldPlayerDialogSelection = 0\r\n\t\t\"\r\n"
         "\t\thover\r\n\t\t\"\r\n\t\t\tif(gameOptions.m_bConfirmDialog == true) then return end\r\n"
         "\t\t\tif(not dialogTable[mouseoverRow]) then return end\r\n\t\t\"\r\n\t}\r\n}\r\n"
         "menu\r\n{\r\n\tname \"WORLD_ACTIONBAR\"\r\n\tonOpen\r\n\t\"\r\n\t\t\topenGemMenus(false)\r\n\t\"\r\n"
         "\tonClose\r\n\t\"\r\n\t\t\tcloseGemMenus(false)\r\n\t\"\r\n}\r\n";
}
bool Has(const std::string& t, const char* s) { return t.find(s) != std::string::npos; }
size_t Count(const std::string& t, const std::string& s) {
  size_t n = 0;
  for (size_t p = t.find(s); p != std::string::npos; p = t.find(s, p + 1)) ++n;
  return n;
}
}  // namespace

TEST_CASE("mp menu: every PassCoop edit lands once on PST's anchors") {
  const mp::MenuEdit e = mp::EditMenu(PstUi(), true);
  CHECK(e.skipped.empty());
  CHECK(e.done.size() == 9);  // popups, START_MAIN, 6 world edits, WORLD_ACTIONBAR
  const std::string& t = e.text;
  CHECK(!Has(t, "name 'LuaMessageBox'"));
  CHECK(Has(t, "name 'START_MAIN'\r\n\tenabled \"mpStartMenuVisible()\""));
  CHECK(Has(t, "\t\thasSaveGames = game:HasSaveGames()\r\n\t\tmpStartOnOpen()"));
  CHECK(Has(t, "startEngine:OnMultiPlayerButtonClick()"));
  CHECK(!Has(t, "mpHostPilot()") && !Has(t, "mpJoinPilot()"));  // no one-click Host / Join on the main menu: Multiplayer leads to both
  CHECK(Has(t, "mpStartDebugLine()\"\r\n\t\ttext style \"label\"\r\n\t\ttext point 9\r\n\t\talign left center\r\n\t\tignoreEvents\r\n\t}\r\n}"));
  CHECK(Has(t, "return dialogTable[row].marker ~= nil or mpIsVoteRow(row)"));
  CHECK(Has(t, "mpVoteDebug(worldPlayerDialogSelection)\r\n\t\t\tif(not getDialogRowClickable"));
  CHECK(Has(t, "\t\t\tif(mpIsVoteRow(worldPlayerDialogSelection)) then\r\n\t\t\t\tmpVoteDialog(worldPlayerDialogSelection)"));
  CHECK(Has(t, "\t\t\tmpSuggested = {}\r\n\t\t\tworldScreen:OnDialogReplyClick"));
  CHECK(Has(t, "then return end\r\n\t\t\tmpVoteDebugOnce(mouseoverRow)\r\n\t\t\tif(not dialogTable[mouseoverRow]"));
  CHECK(Has(t, "function addDialogMessage(text,marker,makeTop)\r\n\t\tmpOnDialogLine(text, marker)\r\n\t\tlocal tab = {}"));
  CHECK(Has(t, "local text = dialogTable[row].text\r\n\t\ttext = mpDecorateVote(row, text)"));
  CHECK(Has(t, "Infinity_SetBackground('BACKGROUND_DIALOG')\r\n\t\t\tmpVotedText = nil\r\n\t\t\tmpSuggested = {}"));
  CHECK(Has(t, "openGemMenus(false)\r\n\t\t\tif e:IsMultiplayer() then"));
  CHECK(Has(t, "closeGemMenus(false)\r\n\t\t\tInfinity_PopMenu('MP_CHAT_OVERLAY')"));
  CHECK(Count(t, "mpIsVoteRow(") == 2);
  CHECK(!Has(t, "\n\r") && Count(t, "\n") == Count(t, "\r\n"));  // line ends stay CRLF
}

TEST_CASE("mp menu: a missing or doubled anchor skips that edit only") {
  std::string ui = PstUi();
  ui += "`\r\nfunction x() local text = dialogTable[row].text end\r\n`\r\n";  // a second getDialogEntryText anchor
  const size_t a = ui.find("name \"WORLD_ACTIONBAR\"");
  ui.replace(a, 22, "name \"WORLD_BAR_MOD\"");
  const mp::MenuEdit e = mp::EditMenu(ui, false);
  CHECK(e.skipped.size() == 2);
  CHECK(Has(e.text, "name 'LuaMessageBox'"));  // replace_popups=false keeps PST's
  CHECK(!Has(e.text, "mpDecorateVote"));
  CHECK(Has(e.text, "mpIsVoteRow(row)"));
}

TEST_CASE("mp menu: whitespace between anchor pieces may differ (LF file, spaces)") {
  std::string ui = PstUi();
  std::string lf;
  for (char c : ui)
    if (c != '\r') lf += c;
  const mp::MenuEdit e = mp::EditMenu(lf, true);
  CHECK(e.skipped.empty());
  CHECK(!Has(e.text, "\r"));
}

TEST_CASE("mp patches: sizes and jump targets are PassCoop's") {
  CHECK(sizeof(mp::kMpResrefCompareNew) == 98 && mp::kMpResrefCompareNew[0x53] == 0xC3 && mp::kMpResrefCompareNew[97] == 0xCC);
  CHECK(sizeof(mp::kMpResrefCopyNew) == sizeof(sym::kMpResrefCopyBytes));
  CHECK(sizeof(mp::kMpAnimColorsSiteNew) == sizeof(sym::kMpAnimColorsSiteBytes));
  CHECK(sizeof(mp::kMpBarkQueueNew) == sizeof(sym::kMpBarkQueueBytes));
  CHECK(mp::kMpAnimColorsSiteNew[0] == 0xE9 && mp::ReadRel32(mp::kMpAnimColorsSiteNew) == mp::Rel32(sym::kRvaMpAnimColorsSite, sym::kRvaMpCaveColors));
  CHECK(mp::kMpBarkQueueNew[0] == 0xE8 && mp::ReadRel32(mp::kMpBarkQueueNew) == mp::Rel32(sym::kRvaMpBarkQueue, sym::kRvaMpCaveBark));
  CHECK(sym::kRvaMpCaveColors + sizeof(mp::kMpAnimColorsCave) <= sym::kRvaMpCaveBark);
  CHECK(sym::kRvaMpCaveBark + sizeof(mp::kMpBarkCave) <= sym::kRvaMpCaveEnd);
  // patch 3's routine returns to the instruction after the 19-byte site: its last jmp rel32 lands at 0x39DF07
  const size_t n = sizeof(mp::kMpAnimColorsCave);
  CHECK(mp::kMpAnimColorsCave[n - 5] == 0xE9);
  CHECK(sym::kRvaMpCaveColors + n + mp::ReadRel32(&mp::kMpAnimColorsCave[n - 5]) == sym::kRvaMpAnimColorsSite + 19);
}

TEST_CASE("mp menu: after Forever's dialogue rolls renamed the reply click, the vote edit still lands") {
  std::string ui = PstUi();
  const std::string from = "worldScreen:OnDialogReplyClick(", to = "pstfDlgReplyClick(";
  ui.replace(ui.find(from), from.size(), to);  // what modules/dlgroll's transform does first
  const mp::MenuEdit e = mp::EditMenu(ui, true);
  CHECK(e.skipped.empty());
  CHECK(Has(e.text, "\t\t\tmpSuggested = {}\r\n\t\t\tpstfDlgReplyClick(dialogTable[worldPlayerDialogSelection].marker)"));
}

TEST_CASE("mp home: the user folder's name comes from engine.lua, a second copy has its own") {
  CHECK(mp::EngineName("engine_name=\"Planescape Torment - Enhanced Edition\"\r\nengine_mode=3\r\n") == mp::kDefaultEngineName);
  CHECK(mp::EngineName("-- engine_name = 'no'\nengine_name = 'PST second'\n") == "PST second");
  CHECK(mp::EngineName("engine_mode=3") == mp::kDefaultEngineName);
  CHECK(mp::EngineName("engine_name='..\\\\x'").empty() && mp::EngineName("engine_name='C:/x'").empty());
}

TEST_CASE("mp: a chat line's head text starts after the delay, once, in order") {
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  const std::string code = "now = 1000; started = {}; note = ''\n"
                           "function Infinity_GetClockTicks() return now end\n"
                           "function mpBarkNote(s) note = s end\n"
                           "function mpPlayersCueOpacity() return 7 end\n"
                           "function mpBarkEval(a, s) started[#started + 1] = a .. s; return a ~= 'bad', 'why' end\n" +
                           mp::BarkLua() +
                           "local ok = mpBarkEval('one', 0); now = 1100; mpBarkEval('bad', 1)\n"
                           "now = 1299; assert(mpPlayersCueOpacity() == 7 and #started == 0 and ok)\n"
                           "now = 1300; mpPlayersCueOpacity(); assert(#started == 1 and started[1] == 'one0')\n"
                           "now = 1400; mpPlayersCueOpacity(); mpPlayersCueOpacity()\n"
                           "assert(#started == 2 and started[2] == 'bad1' and note == 'why')\n"
                           "mpBarkDelayMs = 0; mpBarkEval('three', 2); assert(started[3] == 'three2')\n";
  const bool ok = luaL_dostring(L, code.c_str()) == LUA_OK;
  CHECK_MSG(ok, ok ? "" : lua_tostring(L, -1));
  lua_close(L);
}
