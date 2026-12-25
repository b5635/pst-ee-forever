// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for the multiplayer prototype (src/modules/mp): the UI.MENU edits (mp_menu.h) on a small UI.MENU built
// from the anchors PSTEE-PassCoop's build_ui.ps1 expects in PST:EE 3.2.2's own file, and the jump arithmetic of the
// engine fixes (mp_patches.h) against the targets PassCoop's patch_exe.ps1 asserts.
extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}
#include <cstring>
#include <fstream>
#include <sstream>

#include "engine/symbols.h"
#include "engine/weapon_glow.h"
#include "mini_test.h"
#include "modules/net/spell_sync.h"
#include "modules/mp/lobby_rows.h"
#include "modules/mp/mp_bark.h"
#include "modules/mp/mp_home.h"
#include "modules/mp/mp_hud.h"
#include "modules/mp/mp_menu.h"
#include "modules/mp/mp_patches.h"
#include "modules/mp/story_rules.h"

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

TEST_CASE("mp: a weapon's glow is marked in the colour list, in place of mov edx,1") {
  CHECK(sizeof(engine::kWeaponGlowMarkNew) == sizeof(sym::kWeaponGlowMarkBytes));
  const uint8_t want[] = {0xB2, 0x01, 0x40, 0xB5, 0xFE};  // mov dl,1; mov bpl,0FEh
  for (size_t i = 0; i < sizeof(want); ++i) CHECK(engine::kWeaponGlowMarkNew[i] == want[i]);
  CHECK(engine::IsWeaponGlow(engine::kWeaponGlowMarkNew[4]));
  for (int g = 0; g <= 0x60; g += 0x10)  // the ranges items and spells really use, Annah's daggers' 0x86 and "all"
    for (int loc = 0; loc < 7; ++loc) CHECK(!engine::IsWeaponGlow(static_cast<uint8_t>(g + loc)));
  CHECK(!engine::IsWeaponGlow(0x86) && !engine::IsWeaponGlow(0xFF));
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

TEST_CASE("mp hud: Players goes to the options screen, the chat bar has a tab to drag it by") {
  std::ifstream f(PSTF_SOURCE_DIR "/data/mp/mp_ui.menu", std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  const mp::HudEdit e = mp::MoveHud(ss.str());
  CHECK_MSG(e.why.empty(), e.why);
  const std::string world = e.text.substr(e.text.find("name 'MP_WORLD_PLAYERS'"));
  const std::string menu = world.substr(0, world.find("\n}"));
  CHECK(!Has(menu, "button") && !Has(menu, "Players'") && Has(menu, "mpHudWatch()") && Has(menu, "mpBarkDebugText()") && !Has(menu, "shrtbutt"));
  CHECK(Count(e.text, "{") == Count(e.text, "}") + Count(ss.str(), "{") - Count(ss.str(), "}"));
  CHECK(Count(e.text, "mpChatDrag(motionX, motionY)") == 1 && Has(e.text, "e:IsMultiplayer() and mpChatPlace()") && Has(e.text, "area 0 0 240 42"));
  CHECK(mp::MoveHud("menu {}").why.find("the Players button") == 0);
  const std::string esc = "menu\n{\n\tname \"ESC_MENU\"\n\tbutton\n\t{\n\t}\n}\nmenu\n{\n}\n";
  const std::string t = mp::AddPlayersButton(esc);
  CHECK(Has(t, "PSTF_PLAYERS_BUTTON") && t.find("PSTF_PLAYERS_BUTTON") < t.find("\n}\nmenu") && mp::AddPlayersButton("menu {}").empty());
}

TEST_CASE("mp hud: the chat bar stays on the screen and its place is kept") {
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  const std::string code = "now = 1000 ini = {} said = {} showMpChat = 0 cues = 0 cue = false HOST = false\n"
                           "function Infinity_GetClockTicks() return now end\n"
                           "function Infinity_GetScreenSize() return 1280, 720 end\n"
                           "function Infinity_GetINIValue(s, k, d) return ini[k] or d end Infinity_GetINIString = Infinity_GetINIValue\n"
                           "function Infinity_SetINIValue(s, k, v) ini[k] = v end\n"
                           "function Infinity_SetOffset(m, x, y) at = m .. ' ' .. x .. ' ' .. y end\n"
                           "function Infinity_DisplayString(t) said[#said + 1] = t end function pstfTx(k) return k end\n"
                           "mpaPlayers = {{name = 'Ann', id = 1}, {name = '', id = 0}, {name = '', id = 0}} multiplayer = {player = {}} clicks = ''\n"
                           "multiplayerScreen = {OnPermissionButtonClick = function(_, p, n) clicks = clicks .. p .. '/' .. n .. ' ' end}\n"
                           "function mpStartOnOpen() return 5 end\n"
                           "function mpPlayersCueOpacity() cues = cues + 1 end function mpPlayersCue() return cue end\n"
                           "e = {IsHosting = function() return HOST end}\n" +
                           mp::HudLua() +
                           "assert(mpChatPlace() and at == 'MP_CHAT_OVERLAY -120 0')\n"
                           "mpChatDrag(-100, 50) assert(at == 'MP_CHAT_OVERLAY -220 50' and not ini['Chat Right'])\n"
                           "now = 1500 mpChatPlace() assert(ini['Chat Right'] == 220 and ini['Chat Top'] == 50)\n"
                           "mpChatDrag(-5000, 5000) assert(at == 'MP_CHAT_OVERLAY -980 645')\n"
                           "showMpChat = 1 mpChatPlace() assert(at == 'MP_CHAT_OVERLAY -980 530')\n"  // opened at the bottom: moves up to fit
                           "showMpChat = 0 mpChatPlace() assert(at == 'MP_CHAT_OVERLAY -980 645')\n"
                           "mpChatDrag(5000, -5000) assert(at == 'MP_CHAT_OVERLAY 0 0' or at == 'MP_CHAT_OVERLAY -0 0')\n"
                           "assert(mpHudWatch() == false and cues == 1 and #said == 0)\n"
                           "cue = true mpHudWatch() now = now + 4000 mpHudWatch() assert(#said == 0) now = now + 1000 mpHudWatch() mpHudWatch()\n"
                           "assert(#said == 1 and said[1] == 'mp.no_character_guest')\n"
                           // everyone who joins may pause, given once: the host may take it back
                           "cue = false HOST = true mpaPlayers[3] = {name = 'Bob', id = 7} mpHudWatch() assert(clicks == '')\n"
                           "multiplayer.player[3] = {permissions = {[4] = false}} mpHudWatch() mpHudWatch() assert(clicks == '2/4 ')\n"
                           "mpaPlayers[3].name = '' mpHudWatch() mpaPlayers[3].name = 'Bob' mpHudWatch() assert(clicks == '2/4 2/4 ')\n"
                           "multiplayer.player[3].permissions[4] = true assert(mpStartOnOpen() == 5) mpHudWatch() assert(clicks == '2/4 2/4 ')\n";
  const bool ok = luaL_dostring(L, code.c_str()) == LUA_OK;
  CHECK_MSG(ok, ok ? "" : lua_tostring(L, -1));
  lua_close(L);
}

TEST_CASE("mp spells: a cast, a picture and its end travel whole") {
  net::NetCast c;
  c.number = 7, c.caster = {2, 65601}, c.target = {1, 131}, c.projectile = 176, c.multi = 2207, c.level = 9, c.x = 1822, c.y = -3, c.height = 45;
  net::NetReader r(c.Pack());
  net::NetCast d;
  CHECK(r.type == net::NetMsg::Cast && d.Read(r) && d.number == 7 && d.caster == c.caster && d.target == c.target);
  CHECK(d.projectile == 176 && d.multi == 2207 && d.level == 9 && d.x == 1822 && d.y == -3 && d.height == 45);
  net::NetPicture p;
  p.number = 8, p.target = {1, 131}, p.source = {2, 65601}, p.left = -4, p.kind = 14, p.ty = 99, p.again = true;
  for (int i = 0; i < 48; ++i) p.item[i] = static_cast<uint8_t>(i * 5);
  net::NetReader rp(p.Pack());
  net::NetPicture q;
  CHECK(rp.type == net::NetMsg::Picture && q.Read(rp) && q.number == 8 && q.again && q.source == p.source && q.left == -4 && q.kind == 14 && q.ty == 99);
  CHECK(std::memcmp(p.item, q.item, 48) == 0);
  net::NetReader cut(p.Pack().substr(0, 60));
  CHECK(!q.Read(cut));
  net::NetPictureEnd e;
  e.number = 8;
  net::NetReader re(e.Pack());
  net::NetPictureEnd g;
  CHECK(re.type == net::NetMsg::PictureEnd && g.Read(re) && g.number == 8);
}

TEST_CASE("mp: colour effects arrive whole, never more than the packet holds") {
  net::NetColors c;
  c.id = {2, 77};
  c.list = {{9, 0x40A0FF00u, 0x1E0005u, 2}, {61, 0xFF000000u, 0, 4096}};
  net::NetReader r(c.Pack());
  net::NetColors d;
  CHECK(r.type == net::NetMsg::Colors && d.Read(r) && d.id == c.id && d.list == c.list);
  c.list.assign(40, {8, 1, 2, 3});
  net::NetReader many(c.Pack());
  CHECK(d.Read(many) && d.list.size() == net::NetColors::kMost);
  c.list.clear();
  net::NetReader none(c.Pack());
  CHECK(d.Read(none) && d.list.empty());
}

TEST_CASE("mp hud: the game-over box shows the engine's reason, not Baldur's Gate's text numbers") {
  const std::string ui = "x = Infinity_FetchString(19377)\nfunction worldDeathText()\nif h then return Infinity_FetchString(19377)\nelse return "
                         "Infinity_FetchString(11331) end\nend\nfunction worldDeathQuitText()\nend\n";
  const std::string t = mp::FixDeathText(ui);
  CHECK(Has(t, "x = Infinity_FetchString(19377)\n") && !Has(t, "11331") && t.find("19377") == t.rfind("19377"));
  CHECK(Has(t, "return (worldDeathStr == 0xffffffff and '' or Infinity_FetchString(worldDeathStr))\nelse"));
  CHECK(mp::FixDeathText("function worldDeathText()\nend\n").empty() && mp::FixDeathText(t).empty());
}

TEST_CASE("mp story: a special exit's destination travels in the area text") {
  mp::Dest d;
  CHECK(mp::PackDest({"AR1900", "mazeentr"}) == "AR1900|mazeentr");
  CHECK(mp::ParseDest("AR1900|mazeentr", &d) && d.area == "AR1900" && d.entry == "mazeentr" && !d.point);
  const mp::Dest maze{"AR0400", mp::kMazePoint, true, 812, 1430};
  CHECK(mp::ParseDest(mp::PackDest(maze), &d) && d.point && d.x == 812 && d.y == 1430 && d.area == "AR0400");
  for (const char* bad : {"", "AR0300", "AR0300|", "|x", "AR0300|a|1", "AR0300|a|1|2|3", "AR03000000|a"}) CHECK(!mp::ParseDest(bad, &d));
}

TEST_CASE("mp story: the host says once that a cutscene is on, and once that it stays off") {
  using C = mp::CutsceneTold;
  C c;
  const auto run = [&](bool on, int n) { std::string said; while (n--) if (const int s = c.Step(on); s >= 0) said += char('0' + s); return said; };
  CHECK(run(false, 50) == "");  // none ran
  CHECK(run(true, C::kOn - 1) == "" && run(true, 50) == "1");
  CHECK(run(false, C::kQuiet - 1) == "" && run(true, 20) == "1");  // the next one began in between: no "off", "on" again
  CHECK(run(false, C::kQuiet) == "0" && run(false, 50) == "" && run(true, 5) == "1");
}

TEST_CASE("mp story: a guest follows the host's cutscene") {
  constexpr uint32_t play = mp::kModePlay, cut = mp::kModeCutscene, talk = 0x182;
  mp::CutsceneHeard g;
  CHECK(g.Step(play) == -1);
  g.Hear(true);
  CHECK(g.Step(talk) == -1 && g.Step(talk) == -1 && g.Step(play) == 1 && g.Step(play) == -1);  // waits for the talk, once
  g.Hear(true);
  CHECK(g.Step(cut) == -1 && g.Step(play) == -1);  // the engine did it, and its own end is not undone
  g.Hear(false);
  CHECK(g.Step(cut) == 0 && g.Step(cut) == -1);
  g.Hear(true), g.Hear(false);
  CHECK(g.Step(play) == -1);  // over before the talk closed
  g.Hear(false);
  CHECK(g.Step(talk) == -1 && g.Step(cut) == -1);
}

TEST_CASE("mp story: a companion goes back to the guest who played it") {
  using K = mp::CompanionKeeper;
  static bool here;
  here = true;
  const auto is_here = [](int32_t) { return here; };
  const K::Member tno{"NAMELESS", 10, 1, 0}, dakkon{"Dakkon", 11, 2, 1}, morte{"Morte", 12, 1, 2};
  K k;
  CHECK(k.Step({tno, dakkon, morte}, 1, is_here).take.empty());
  auto o = k.Step({tno, morte}, 1, is_here);
  CHECK(o.take == std::vector<int32_t>{11} && o.give.empty() && k.Waiting() == 1);
  CHECK(k.Step({}, 1, is_here).take.empty() && k.Waiting() == 1);  // a load in between
  K::Member back{"Dakkon", 77, 1, 2};  // another object, another slot, the host's
  for (int i = 1; i < K::kSettle; ++i) CHECK(k.Step({tno, morte, back}, 1, is_here).give.empty());
  here = false;  // the guest is gone: it waits
  CHECK(k.Step({tno, morte, back}, 1, is_here).give.empty() && k.Waiting() == 1);
  here = true;
  o = k.Step({tno, morte, back}, 1, is_here);
  CHECK(o.give.size() == 1 && o.give[0].player == 2 && o.give[0].slot == 2 && o.give[0].id == 77 && k.Waiting() == 0);
  CHECK(k.Step({tno, back}, 1, is_here).take.empty());  // the host's own companion leaves: nothing to remember
  CHECK(k.Waiting() == 0);
}

TEST_CASE("mp spells: no copy outlives its original") {
  net::CopyClock c;
  c.heard = 1000;
  CHECK(c.At(1000) == net::CopyDo::Keep && c.At(1000 + 3 * net::kRepeatMs) == net::CopyDo::Keep);
  CHECK(c.At(1000 + net::kSilentMs) == net::CopyDo::Remove);  // its player is gone or the end got lost
  c.ended = 2000;
  CHECK(c.At(2001) == net::CopyDo::FadeOut && c.At(2000 + net::kPictureGraceMs) == net::CopyDo::Remove);
  c.cast = true;
  CHECK(c.At(2000 + net::kPictureGraceMs) == net::CopyDo::FadeOut && c.At(2000 + net::kCastGraceMs) == net::CopyDo::Remove);
}
