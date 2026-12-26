// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for the dialogue rolls in another UI mod's dialogue window (Book of Torment v2.2, lib/g-bt_ui.tpa):
// the hover die goes into every menu with a reply list (src/modules/dlgroll/dialog_lists.h), and the Lua chunk
// (dlgroll_menu.cpp) shows roll rows through Book of Torment's own text functions getDialogEntryText2/3.
// The fixtures copy the shape of the real menus: vanilla WORLD_DIALOG as Book of Torment's regex quotes it,
// and Book of Torment's stub, renamed vanilla copy and skin menus with their list areas.
#include <string>
#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include "mini_test.h"
#include "modules/dlgroll/dialog_lists.h"
#include "modules/dlgroll/dlgroll_menu.h"

using namespace pstf::dlgroll;

namespace {

// Vanilla WORLD_DIALOG (CRLF like UI.MENU), with the Lua chunk that follows it in the file.
const std::string kVanilla =
    "menu\r\n{\r\n\tname 'WORLD_DIALOG'\r\n\toffset 0 0\r\n\talign center bottom\r\n\tsize 1024 297\r\n"
    "\tonOpen\r\n\t\"\r\n\t\tInfinity_SetBackground('BACKGROUND_DIALOG')\r\n\t\tlocal t = { 1 }\r\n\t\"\r\n"
    "\tlist\r\n\t{\r\n\t\tcolumn\r\n\t\t{\r\n\t\t\twidth 100\r\n\t\t\ttext\r\n\t\t\t{\r\n\t\t\t\tarea 0 0 -1 -1\r\n"
    "\t\t\t\ttext lua \"getDialogEntryText(rowNumber)\"\r\n\t\t\t}\r\n\t\t}\r\n"
    "\t\tname \"worldPlayerDialogChoicesList\"\r\n\t\tarea 226 24 580 204\r\n\t\trowheight dynamic\r\n"
    "\t\ttable \"dialogTable\"\r\n\t\tvar \"worldPlayerDialogSelection\"\r\n\t\tscrollbar\t'CGSCRL1'\r\n"
    "\t\tactionEnter\r\n\t\t\"\r\n\t\t\tif(not dialogTable[mouseoverRow] or not getDialogRowClickable(mouseoverRow)) then\r\n"
    "\t\t\t\treturn\r\n\t\t\tend\r\n\t\t\"\r\n\t\taction\r\n\t\t\"\r\n"
    "\t\t\tworldScreen:OnDialogReplyClick(dialogTable[worldPlayerDialogSelection].marker)\r\n\t\t\"\r\n\t}\r\n}\r\n"
    "`\r\nfunction getDialogEntryText(row)\r\n\tlocal t = { area = 1, table = \"dialogTable\" }\r\n"
    "\treturn dialogTable[row].text\r\nend\r\n`\r\nmenu\r\n{\r\n\tname 'WORLD_DIALOG_LEFT'\r\n}\r\n";

std::string SkinMenu(const std::string& name, const std::string& fn, const std::string& area) {
  return "menu\n{\n\tname '" + name + "'\n\toffset 0 0\n\talign center bottom\n\tsize 1366 768\n"
         "\tlabel\n\t{\n\t\tname \"worldDialogPortraitArea\"\n\t\tarea 217 28 158 246\n\t}\n"
         "\tlist\n\t{\n\t\tcolumn\n\t\t{\n\t\t\ttext\n\t\t\t{\n\t\t\t\tarea 0 0 -1 -1\n\t\t\t\ttext lua \"" + fn +
         "(rowNumber)\"\n\t\t\t}\n\t\t}\n\t\tname \"worldPlayerDialogChoicesList\"\n\t\tarea " + area +
         "\n\t\trowheight dynamic\n\t\ttable \"dialogTable\"\n\t\tvar \"worldPlayerDialogSelection\"\n"
         "\t\taction --proba it's\n\t\t\"\n\t\t\tif (not getDialogRowClickable) then return end -- {\n"
         "\t\t\tworldScreen:OnDialogReplyClick(dialogTable[worldPlayerDialogSelection].marker)\n\t\t\"\n\t}\n}\n";
}

// Book of Torment: WORLD_DIALOG is a stub with no list that pushes a skin; vanilla's menu is dummy_02.
std::string BookOfTorment() {
  std::string v = kVanilla;
  v.replace(v.find("name 'WORLD_DIALOG'"), 19, "name 'dummy_02'");
  return "menu\n{\n\tname 'WORLD_DIALOG'\n\tsize 1024 297\n\tonOpen\n\t\"\n"
         "\t\tif SkinsOptionsSliders[1][6] == 2 then Infinity_PushMenu('SDB_BACKGROUND_DIALOG') end\n\t\"\n"
         "\ttext\n\t{\n\t\tarea 0 0 -1 -1\n\t\ttext \"...\"\n\t}\n}\n" +
         v + SkinMenu("ORIGINAL_BACKGROUND_DIALOG", "getDialogEntryText", "397 24 580 204") +
         SkinMenu("SDB_BACKGROUND_DIALOG", "getDialogEntryText2", "920 92 326 602") +
         SkinMenu("TTON_BACKGROUND_DIALOG", "getDialogEntryText3", "460 500 712 217") +
         "`\nlocal s = \"list { table \\\"dialogTable\\\" area 1 2 }\"\n`\n";
}

// The menu block named `name` in `ui` (from its name to the next "\nmenu").
std::string MenuText(const std::string& ui, const std::string& name) {
  const size_t a = ui.find("name '" + name + "'");
  if (a == std::string::npos) return "";
  const size_t b = ui.find("\nmenu", a);
  return ui.substr(a, b == std::string::npos ? std::string::npos : b - a);
}

}  // namespace

TEST_CASE("dlgroll dialogue lists, vanilla: one, WORLD_DIALOG at x 226 y 24 (the die keeps its old place)") {
  const auto l = FindDialogLists(kVanilla);
  CHECK(l.size() == 1);
  if (l.size() != 1) return;
  CHECK(l[0].menu == "WORLD_DIALOG");
  CHECK(l[0].x == 226 && l[0].y == 24);
  std::vector<DialogList> used;
  const std::string out = InsertDialogDice(kVanilla, &used);
  CHECK(used.size() == 1);
  const std::string die = "enabled \"pstfDlgIconOn('pstfDlgIcon1', 'WORLD_DIALOG', 226)\"";
  const size_t at = out.find(die);
  CHECK(at != std::string::npos);
  CHECK(out.find(die) == out.rfind(die));
  // inside WORLD_DIALOG, after its list, before the Lua chunk that follows the menu
  CHECK(at > out.find("table \"dialogTable\""));
  CHECK(at < out.find('`'));
  CHECK(out.find("\t}\n}\r\n`") != std::string::npos);  // the die is the menu's last item
  CHECK(out.substr(0, out.find("\tbutton")) == kVanilla.substr(0, out.find("\tbutton")));
  CHECK(out.size() > kVanilla.size() && out.find("WORLD_DIALOG_LEFT'\r\n}\r\n") != std::string::npos);
}

TEST_CASE("dlgroll dialogue lists, Book of Torment: a die in each skin menu beside its own list, none in the stub") {
  const std::string ui = BookOfTorment();
  const auto l = FindDialogLists(ui);
  CHECK(l.size() == 4);
  if (l.size() != 4) return;
  CHECK(l[0].menu == "dummy_02" && l[0].x == 226);
  CHECK(l[1].menu == "ORIGINAL_BACKGROUND_DIALOG" && l[1].x == 397 && l[1].y == 24);
  CHECK(l[2].menu == "SDB_BACKGROUND_DIALOG" && l[2].x == 920 && l[2].y == 92);
  CHECK(l[3].menu == "TTON_BACKGROUND_DIALOG" && l[3].x == 460 && l[3].y == 500);
  const std::string out = InsertDialogDice(ui);
  CHECK(MenuText(out, "WORLD_DIALOG").find("pstfDlgIcon") == std::string::npos);
  CHECK(MenuText(out, "dummy_02").find("pstfDlgIconOn('pstfDlgIcon1', 'dummy_02', 226)") != std::string::npos);
  CHECK(MenuText(out, "ORIGINAL_BACKGROUND_DIALOG").find("pstfDlgIconOn('pstfDlgIcon2', 'ORIGINAL_BACKGROUND_DIALOG', 397)") !=
        std::string::npos);
  CHECK(MenuText(out, "SDB_BACKGROUND_DIALOG").find("pstfDlgIconOn('pstfDlgIcon3', 'SDB_BACKGROUND_DIALOG', 920)") !=
        std::string::npos);
  CHECK(MenuText(out, "TTON_BACKGROUND_DIALOG").find("pstfDlgIconOn('pstfDlgIcon4', 'TTON_BACKGROUND_DIALOG', 460)") !=
        std::string::npos);
  // every die closes its own menu: the menu's last item, then its brace
  size_t n = 0;
  for (size_t p = 0; (p = out.find("\t\tignoreEvents\n\t}\n}", p)) != std::string::npos; ++p) ++n;
  CHECK(n == 4);
  CHECK(out.find("\t\tignoreEvents\n\t}\n}\r\n") != std::string::npos);
  // the Lua chunk at the end (a string with the same words) is untouched
  CHECK(out.substr(out.rfind('`', out.size() - 3)) == ui.substr(ui.rfind('`', ui.size() - 3)));
}

TEST_CASE("dlgroll dialogue lists: none without table \"dialogTable\"; area read from the list, not its text item") {
  CHECK(FindDialogLists("menu\n{\n\tname 'X'\n\tlist\n\t{\n\t\tarea 1 2 3 4\n\t\ttable \"saveTable\"\n\t}\n}\n").empty());
  CHECK(FindDialogLists("menu\n{\n\tname 'X'\n\tlist\n\t{\n\t\ttable \"dialogTableX\"\n\t\tarea 1 2 3 4\n\t}\n}\n").empty());
  const std::string ui = "menu\n{\n\tname 'X'\n\tlist\n\t{\n\t\tcolumn\n\t\t{\n\t\t\ttext\n\t\t\t{\n\t\t\t\tarea 0 0 -1 -1\n"
                         "\t\t\t}\n\t\t}\n\t\ttable 'dialogTable'\n\t\tarea -5 7 3 4\n\t}\n}\n";
  const auto l = FindDialogLists(ui);
  CHECK(l.size() == 1 && l[0].menu == "X" && l[0].x == -5 && l[0].y == 7);
  CHECK(InsertDialogDice("no menus here") == "no menus here");
}

// --- the Lua chunk, run in Lua 5.2 with Book of Torment's text functions ---------------------------------

namespace {

std::string Run(lua_State* L, const std::string& code) {
  if (luaL_loadbuffer(L, code.data(), code.size(), "test") != LUA_OK || lua_pcall(L, 0, 1, 0) != LUA_OK) {
    std::string e = lua_tostring(L, -1);
    lua_pop(L, 1);
    return "ERROR " + e;
  }
  std::string r = lua_isstring(L, -1) ? lua_tostring(L, -1) : (lua_isnil(L, -1) ? "nil" : lua_typename(L, lua_type(L, -1)));
  lua_pop(L, 1);
  return r;
}

std::string Chunk() {
  std::string c = DialogueRollLua();
  return c.substr(c.find('`') + 1, c.rfind('`') - c.find('`') - 1);
}

// The engine and Book of Torment as far as the chunk needs them.
const char* kWorld = R"LUA(
log = {}
dialogTable = { { text = '^0xff212eff1. Hello.^-', marker = 0 }, { text = ' ', marker = 4, pstfRoll = true } }
dialogOverflowTable = {}
worldPlayerDialogSelection = 0
function getDialogEntryText(row) return 'vanilla:' .. dialogTable[row].text end
function getDialogRowClickable(row) return true end
function getDialogEntryText2(row) return 'sdb:' .. dialogTable[row].text end
function getDialogEntryText3(row, extra) return 'tton:' .. dialogTable[row].text .. (extra or '') end
saved = {}
function setDlgResponsesColor(row) saved[#saved + 1] = dialogTable[row].text end
function Infinity_GetMousePosition() return 500, 640 end
function Infinity_GetMenuArea(name)
	if name == 'SDB_BACKGROUND_DIALOG' then return 277, 66, 1366, 768 end
	if name == 'WORLD_DIALOG' then return 448, 471, 1024, 297 end
end
function Infinity_SetArea(name, x, y, w, h) log[#log + 1] = name .. ' ' .. x .. ' ' .. y end
function Infinity_GetClockTicks() return 0 end
function Infinity_FetchString(s) return 'Pry the bolts.' end
function PSTF_DlgObscure(s) return '... ...' end
function PSTF_DlgWrapped(names) log[#log + 1] = 'wrapped: ' .. names end
function buildResponsesList() end
function triggerChatboxScroll() end
)LUA";

}  // namespace

TEST_CASE("dlgroll Lua: roll rows show in Book of Torment's SDB and TTON lists, other rows unchanged") {
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  CHECK(Run(L, kWorld) == "nil");
  CHECK(Run(L, Chunk()) == "nil");
  Run(L, "pstfDlg.rows[4] = { i = 4, ab = 'Strength', obscured = '... ...', state = 'locked' }");
  // the roll row: the same text in every list
  const std::string roll = Run(L, "return getDialogEntryText(2)");
  CHECK(roll.find("[Strength]") != std::string::npos);
  CHECK(Run(L, "return getDialogEntryText2(2)") == roll);
  CHECK(Run(L, "return getDialogEntryText3(2)") == roll);
  // a normal row goes to each mod's own function (extra arguments passed on)
  CHECK(Run(L, "return getDialogEntryText2(1)") == "sdb:^0xff212eff1. Hello.^-");
  CHECK(Run(L, "return getDialogEntryText3(1, '!')") == "tton:^0xff212eff1. Hello.^-!");
  CHECK(Run(L, "return getDialogEntryText(1)") == "vanilla:^0xff212eff1. Hello.^-");
  // hover: the brighter colour in SDB too
  CHECK(Run(L, "worldPlayerDialogSelection = 2 return getDialogEntryText2(2)").find("0xff7ad2ff") != std::string::npos);
  // a second pass (every node runs it) wraps nothing again; the log gets the names once
  CHECK(Run(L, "return #pstfDlgWrapRowText()") == "0");
  Run(L, "pstfDlgShown(7, {}) pstfDlgShown(8, {})");
  CHECK(Run(L, "local n = 0 for _, l in ipairs(log) do if l:find('wrapped') then n = n + 1 end end return n") == "1");
  CHECK(Run(L, "for _, l in ipairs(log) do if l:find('wrapped') then return l end end") ==
        "wrapped: getDialogEntryText2, getDialogEntryText3, setDlgResponsesColor");
  // a mod that defines its function later is wrapped at the next node and logged
  Run(L, "function getDialogEntryText4(row) return 'late' end log = {} pstfDlgShown(9, {})");
  CHECK(Run(L, "return log[1]") == "wrapped: getDialogEntryText2, getDialogEntryText3, setDlgResponsesColor, getDialogEntryText4");
  // Book of Torment's clicked-reply colours: a roll row's click saves no key, a normal row's does
  CHECK(Run(L, "setDlgResponsesColor(2) setDlgResponsesColor(1) return #saved .. ' ' .. saved[1]") == "1 ^0xff212eff1. Hello.^-");
  lua_close(L);
}

TEST_CASE("dlgroll Lua: the die goes beside the list of its own menu (SDB x 920 -> 882; vanilla call unchanged)") {
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  Run(L, kWorld);
  Run(L, Chunk());
  Run(L, "pstfDlg.rows[4] = { i = 4, ab = 'Strength', obscured = '... ...', state = 'locked' }");
  Run(L, "worldPlayerDialogSelection = 2");
  // mouse y 640, SDB menu top 66 -> 640 - 66 - 18 = 556
  CHECK(Run(L, "return tostring(pstfDlgIconOn('pstfDlgIcon3', 'SDB_BACKGROUND_DIALOG', 920))") == "true");
  CHECK(Run(L, "return log[#log]") == "pstfDlgIcon3 882 556");
  // no arguments: vanilla WORLD_DIALOG at 226 - 38 (640 - 471 - 18 = 151)
  CHECK(Run(L, "return tostring(pstfDlgIconOn())") == "true");
  CHECK(Run(L, "return log[#log]") == "pstfDlgIcon1 188 151");
  // a menu that is not open: no die
  CHECK(Run(L, "return tostring(pstfDlgIconOn('pstfDlgIcon9', 'NOT_OPEN', 1))") == "false");
  // not over a roll row: no die
  CHECK(Run(L, "worldPlayerDialogSelection = 1 return tostring(pstfDlgIconOn('pstfDlgIcon3', 'SDB_BACKGROUND_DIALOG', 920))") ==
        "false");
  lua_close(L);
}

TEST_CASE("dlgroll Lua: with rolls off a locked reply is only shown: grey, no click, no die, no answer of its own") {
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  Run(L, kWorld);
  Run(L, Chunk());
  Run(L, "opened, sent = 0, 0 function pstfDrOpen() opened = opened + 1 end "
         "worldScreen = { OnDialogReplyClick = function() sent = sent + 1 end } "
         "function pstfTx(k) return k end");
  const std::string row = "{ i = 4, strref = 1, ab = 'Strength', state = '";
  // a node with nothing but such a reply: the engine's Continue button stays (hasDialogResponse nil)
  Run(L, "dialogTable = {} hasDialogResponse = nil pstfDlgShown(7, { " + row + "shown' } })");
  CHECK(Run(L, "return tostring(hasDialogResponse)") == "nil");
  CHECK(Run(L, "return #dialogTable .. ' ' .. dialogTable[1].marker") == "1 4");
  const std::string text = Run(L, "return getDialogEntryText(1)");
  CHECK(text == "    ^0xff808080[Strength]^- ^0xff6a6a6a... ...^-");
  CHECK(Run(L, "worldPlayerDialogSelection = 1 return getDialogEntryText(1)") == text);  // no brighter under the mouse
  CHECK(Run(L, "return tostring(getDialogRowClickable(1))") == "false");
  CHECK(Run(L, "return tostring(pstfDlgIconOn())") == "false");
  CHECK(Run(L, "pstfDlgReplyClick(4) return opened .. ' ' .. sent") == "0 0");
  // the same reply with rolls on
  Run(L, "dialogTable = {} pstfDlgShown(8, { " + row + "locked' } })");
  CHECK(Run(L, "return tostring(hasDialogResponse)") == "1");
  CHECK(Run(L, "return tostring(getDialogRowClickable(1)) .. tostring(pstfDlgIconOn())") == "truetrue");
  CHECK(Run(L, "pstfDlgReplyClick(4) return opened .. ' ' .. sent") == "1 0");
  lua_close(L);
}

TEST_CASE("dlgroll Lua: the same words for a low and a high ability are one line, and both with one_per_stat off") {
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  Run(L, kWorld);
  Run(L, Chunk());
  Run(L, "function Infinity_FetchString(s) return ({ 'Pry.', 'Pry.', 'Leave.', 'Pry.' })[s] end sent = 0 opened = 0 "
         "function PSTF_DlgObscure(s) return s end function pstfTx(k, a) return a end function pstfDrOpen() opened = opened + 1 end "
         "worldScreen = { OnDialogReplyClick = function(_, m) sent = m end } "
         "function show(one, list) pstfDlg.one = one dialogOverflowTable = {} dialogTable = { { text = 'Hello' }, "
         "{ text = '    ^0xff212eff5.^- ^0xffbed7d7Pry.^-', marker = 7 }, { text = '    ^0xff212eff6.^- ^0xffbed7d7Leave.^-', marker = 9 } } "
         "pstfDlgShown(1, list, { { i = 7, strref = 1 }, { i = 9, strref = 3 } }) end "
         "function rows() local s = '' for _, v in ipairs(dialogTable) do s = s .. tostring(v.marker) .. (v.pstfRoll and 'r ' or ' ') end return s end "
         "function str(i, s, state, ab) return { i = i, strref = s, ab = ab or 'Strength', state = state } end");
  // rolls on: the roll row stands in for reply 7 with its number; a second Strength version adds nothing, another ability does
  Run(L, "show(true, { str(8, 2, 'locked'), str(10, 4, 'locked'), str(11, 4, 'locked', 'Dexterity') })");
  CHECK(Run(L, "return rows()") == "nil 8r 9 11r ");
  CHECK(Run(L, "return getDialogEntryText(2)") == "    ^0xff212eff5.^- ^0xff4f9fcf[Strength]^- ^0xff8a6a8aPry.^-");
  CHECK(Run(L, "pstfDlgReplyClick(8) return opened .. ' ' .. sent") == "1 0");
  // failed: the ordinary reply is back and goes to the engine
  CHECK(Run(L, "pstfDlgFailed(8) return rows()") == "nil 7 9 11r ");
  CHECK(Run(L, "pstfDlgReplyClick(7) return sent") == "7");
  // another roll of the node won meanwhile: the failed one stays away
  CHECK(Run(L, "pstfDlgRebuild(1, { { i = 7, n = 5, strref = 1 }, { i = 8, roll = true }, { i = 9, n = 6, strref = 3 }, "
               "{ i = 10, roll = true } }, 0x212eff, 0xbed7d7) return rows()").find("8r") == std::string::npos);
  // won: the ordinary one is gone, the other Strength version is not listed beside it
  Run(L, "show(true, { str(8, 2, 'locked'), str(10, 4, 'locked') })");
  CHECK(Run(L, "pstfDlgRebuild(1, { { i = 8, n = 5, strref = 2, won = 'Strength' }, { i = 9, n = 6, strref = 3 }, "
               "{ i = 10, roll = true } }, 0x212eff, 0xbed7d7) return rows()") == "nil 8 9 ");
  // dots: the stand-in still says the words, the ordinary reply had them
  Run(L, "function PSTF_DlgObscure(s) return '...' end show(true, { str(8, 2, 'locked') })");
  CHECK(Run(L, "return rows() .. getDialogEntryText(2)").find("nil 8r 9     ^0xff212eff5.") == 0);
  CHECK(Run(L, "return getDialogEntryText(2)").find("Pry.") != std::string::npos);
  // rolls off: the ordinary reply only
  CHECK(Run(L, "show(true, { str(8, 2, 'shown') }) return rows()") == "nil 7 9 ");
  // off: both
  CHECK(Run(L, "show(false, { str(8, 2, 'locked'), str(10, 4, 'locked') }) return rows()") == "nil 7 8r 9 10r ");
  lua_close(L);
}
