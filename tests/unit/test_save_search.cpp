// SPDX-License-Identifier: GPL-2.0-or-later
// Search and sort on the Load and Save screens (src/modules/menu/save_search.h): the menu transform, the case folding,
// the kept-search file, and the Lua that filters, sorts and keeps the game's selection right, run in Lua 5.2 against
// rows shaped like the engine's.
#include <string>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include "mini_test.h"
#include "modules/menu/save_search.h"

namespace {

using pstf::menu::AddSaveSearch;

size_t Count(const std::string& s, const std::string& w) {
  size_t n = 0;
  for (size_t p = s.find(w); p != std::string::npos; p = s.find(w, p + 1)) ++n;
  return n;
}

// A LOAD or SAVE menu laid out like the game's: a title, the list of gameSaves.files with a selection variable and a
// click action, rows that read gameSaves.files[rowNumber], and a button that uses currentSave outside the list.
std::string SaveMenu(const std::string& name, const std::string& nl = "\n") {
  std::string m = "menu" + nl + "{" + nl + "\tname '" + name + "'" + nl + "\talign center center" + nl;
  m += "\tonOpen" + nl + "\t\"" + nl + "\t\tInfinity_SetBackground('B')" + nl + "\t\"" + nl + "\tonClose \"Infinity_SetBackground(nil)\"" + nl;
  m += "\tlabel" + nl + "\t{" + nl + "\t\tarea 0 20 1024 50" + nl + "\t\ttext \"TITLE\"" + nl + "\t}" + nl;
  m += "\tlist" + nl + "\t{" + nl + "\t\tcolumn" + nl + "\t\t{" + nl + "\t\t\twidth 100" + nl;
  m += "\t\t\tlabel" + nl + "\t\t\t{" + nl + "\t\t\t\tarea 10 10 300 30" + nl +
       "\t\t\t\ttext lua \"gameSaves.files[rowNumber].slotName\"" + nl + "\t\t\t}" + nl;
  m += "\t\t\tlabel" + nl + "\t\t\t{" + nl + "\t\t\t\tarea 345 66 27 27" + nl +
       "\t\t\t\tenabled \"gameSaves.files[rowNumber].hasPortrait0 == 1 and currentSave ~= rowNumber\"" + nl +
       "\t\t\t\tbitmap res \"gameSaves.files[rowNumber].portrait0\"" + nl + "\t\t\t}" + nl;
  m += "\t\t}" + nl + "\t\tarea -3 80 1024 598" + nl + "\t\trowheight 100" + nl + "\t\ttable \"gameSaves.files\"" + nl +
       "\t\tvar currentSave" + nl + "\t\tscrollbar 'cgscrl1'" + nl + "\t\tscrollbar speed 3" + nl + "\t\taction" + nl + "\t\t\"" + nl + "\t\t\tpickSave(currentSave)" + nl + "\t\t\"" + nl + "\t}" + nl;
  m += "\tbutton" + nl + "\t{" + nl + "\t\tarea 600 690 150 54" + nl + "\t\taction \"loadScreen:LoadGame(gameSaves.files[currentSave].fileName)\"" +
       nl + "\t}" + nl + "}" + nl;
  return m;
}

TEST_CASE("save search: the LOAD and SAVE lists show our rows and keep the game's selection variable") {
  const std::string ui = SaveMenu("OTHER") + SaveMenu("LOAD") + SaveMenu("SAVE");
  std::string why = "x", done;
  const std::string out = AddSaveSearch(ui, &why, &done);
  CHECK(why.empty());
  CHECK(done == "LOAD SAVE");
  CHECK(Count(out, "table \"gameSaves.files\"") == 1);  // OTHER is left alone
  CHECK(Count(out, "table \"pstfSaves.LOAD.shown\"") == 1 && Count(out, "table \"pstfSaves.SAVE.shown\"") == 1);
  CHECK(Count(out, "var pstfSaveRowLOAD") == 1 && Count(out, "var pstfSaveRowSAVE") == 1 && Count(out, "var currentSave") == 1);
  // every rowNumber in the rows goes through pstfSaveOrig; currentSave there stays the game's (compared with the game's row)
  CHECK(Count(out, "gameSaves.files[pstfSaveOrig('LOAD', rowNumber)].slotName") == 1);
  CHECK(Count(out, "currentSave ~= pstfSaveOrig('SAVE', rowNumber)") == 1);
  CHECK(Count(out, "gameSaves.files[rowNumber]") == 3);  // OTHER's rows
  CHECK(Count(out, "area -3 124 1024 554") == 2 && Count(out, "area -3 80 1024 598") == 1);  // 44 px for the band
  CHECK(Count(out, "\"pstfSaveSync('LOAD', 'currentSave') \n\t\t\tpickSave(currentSave)") == 1);  // the click syncs first
  CHECK(Count(out, "enabled \"pstfSaveSync('LOAD', 'currentSave') and false\"") == 1);
  CHECK(out.find("pstfSaveSync('SAVE', 'currentSave') and false") < out.find("table \"pstfSaves.SAVE.shown\""));  // before the list
  CHECK(Count(out, "var pstfSaveFindLOAD") == 1 && Count(out, "var pstfSaveFindSAVE") == 1);
  CHECK(Count(out, "action \"pstfSaveSortNext('SAVE')\"") == 1);
  CHECK(Count(out, "area 13 80 420 36") == 2);   // the search box frame: 16 px in, at the list's old top
  CHECK(Count(out, "area 445 80 200 36") == 4);  // the sort switch: frame and button, both menus
  CHECK(Count(out, "loadScreen:LoadGame(gameSaves.files[currentSave].fileName)") == 3);  // buttons untouched
  CHECK(Count(out, "{") == Count(out, "}"));
  // the place in the list: put back after the menu opens, noted by the list's own scroll function
  CHECK(Count(out, "\tonOpen\n\t\"pstfSaveOpen('LOAD') \n\t\tInfinity_SetBackground('B')") == 1);
  CHECK(Count(out, "onClose \"pstfSaveClose('SAVE') Infinity_SetBackground(nil)\"") == 1);
  CHECK(Count(out, "\n\t\tscrollbar func \"pstfSaveScrollLOAD\"\n\t}\n") == 1 && Count(out, "scrollbar func \"pstfSaveScrollSAVE\"") == 1);
  // a second run, another UI mod's menus, CRLF
  CHECK(AddSaveSearch(out, &why) == out && why == "the save lists already have the search");
  CHECK(AddSaveSearch(SaveMenu("OTHER"), &why, &done) == SaveMenu("OTHER") && done.empty());
  CHECK(why == "SAVE: no such menu; LOAD: no such menu");
  const std::string crlf = AddSaveSearch(SaveMenu("LOAD", "\r\n"), &why, &done);
  CHECK(done == "LOAD" && Count(crlf, "\r\n") == Count(crlf, "\n") && Count(crlf, "var pstfSaveRowLOAD") == 1);
}

TEST_CASE("save search: a list it cannot read is left as it is, with the reason") {
  std::string why, done;
  std::string ui = SaveMenu("LOAD");
  std::string t = ui;
  t.replace(t.find("var currentSave"), 15, "var a.b");
  CHECK(AddSaveSearch(t, &why, &done) == t && done.empty() && why.find("LOAD: the list has no plain selection variable") != std::string::npos);
  t = ui;
  t.replace(t.find("area -3 80 1024 598"), 19, "area -3 80 1024 100");
  CHECK(AddSaveSearch(t, &why, &done) == t && why.find("LOAD: the list has no area big enough") != std::string::npos);
  t = ui;
  t.replace(t.find("table \"gameSaves.files\""), 23, "table \"myList\"");
  CHECK(AddSaveSearch(t, &why, &done) == t && why.find("LOAD: no list of gameSaves.files") != std::string::npos);
  // a brace or the words inside a quoted string or a comment do not count
  t = ui;
  t.insert(t.find("\tbutton"), "\t-- list { table \"gameSaves.files\" }\n\tlabel\n\t{\n\t\ttext \"} list {\"\n\t}\n");
  CHECK(AddSaveSearch(t, &why, &done) != t && done == "LOAD");
}

TEST_CASE("save search: a list whose scrolling it cannot take keeps the search, with the reason") {
  std::string why, done;
  const std::string ui = SaveMenu("LOAD");
  std::string t = ui;
  t.replace(t.find("scrollbar speed 3"), 17, "scrollbar func \"other\"");
  std::string out = AddSaveSearch(t, &why, &done);
  CHECK(done == "LOAD" && Count(out, "scrollbar func") == 1 && Count(out, "pstfSaveOpen(") == 0);
  CHECK(why.find("LOAD: the place in the list is not kept (another mod's scroll function)") != std::string::npos);
  t = ui;
  t.replace(t.find("onOpen"), 6, "onOther");
  out = AddSaveSearch(t, &why, &done);
  CHECK(done == "LOAD" && Count(out, "scrollbar func") == 0 && why.find("(no onOpen)") != std::string::npos);
}

TEST_CASE("save search: case folding for the search") {
  using pstf::menu::FoldCase;
  CHECK(FoldCase("The HIVE - Day 11") == "the hive - day 11");
  CHECK(FoldCase("ÄÖÜ ÉÈ Ç Ñ ß ×") == "äöü éè ç ñ ß ×");
  CHECK(FoldCase("ŁÓDŹ ŻÓŁW Č Ř Š Ž Ě Ů") == "łódź żółw č ř š ž ě ů");
  CHECK(FoldCase("УЛЕЙ Сигил ЁЖ Ґ Є І Ї") == "улей сигил ёж ґ є і ї");
  CHECK(FoldCase("ΑΘΗΝΑ") == "αθηνα");
  CHECK(FoldCase("蜂巢 Ab") == "蜂巢 ab");
  CHECK(FoldCase(std::string("a\xC3") + "B") == std::string("a\xC3") + "b");  // a broken sequence stays
}

TEST_CASE("save search: the kept searches file") {
  using pstf::menu::FormatSaveSearches;
  using pstf::menu::ParseSaveSearches;
  auto all = ParseSaveSearches("LOAD\t2\tthe hive\r\nSAVE\t1\t\njunk\nOTHER\t1\tx\nLOAD2\t9\ty\n");
  CHECK(all.size() == 2 && all["LOAD"].sort == 2 && all["LOAD"].text == "the hive" && all["SAVE"].sort == 1 && all["SAVE"].text.empty());
  all["SAVE"] = {7, "a\tb\nc"};
  all["LOAD"].top = -1234;
  CHECK(FormatSaveSearches(all) == "LOAD\t2\tthe hive\t-1234\nSAVE\t0\tabc\t0\n");
  all = ParseSaveSearches("LOAD\t2\tthe hive\t-1234\nSAVE\t0\t\t55\n");
  CHECK(all["LOAD"].text == "the hive" && all["LOAD"].top == -1234 && all["SAVE"].text.empty() && all["SAVE"].top == 0);
  CHECK(ParseSaveSearches("LOAD\t0\t\t-99999999999999\n")["LOAD"].top == -10000000);
  CHECK(ParseSaveSearches("").empty());
}

// --- the Lua, run -------------------------------------------------------------------------------------------------

struct Lua {
  lua_State* L = luaL_newstate();
  Lua() { luaL_openlibs(L); }
  ~Lua() { lua_close(L); }
  std::string Run(const std::string& code) {
    if (luaL_dostring(L, code.c_str()) != LUA_OK) {
      std::string e = lua_tostring(L, -1);
      lua_pop(L, 1);
      return "ERROR " + e;
    }
    return "";
  }
  std::string Str(const std::string& expr) {
    if (luaL_dostring(L, ("return tostring(" + expr + ")").c_str()) != LUA_OK) {
      std::string e = lua_tostring(L, -1);
      lua_pop(L, 1);
      return "ERROR " + e;
    }
    std::string v = lua_tostring(L, -1);
    lua_pop(L, 1);
    return v;
  }
};

// The menu text's Lua chunk (between the backticks), with stubs for what the game and the DLL give it.
std::string Chunk(bool on) {
  const std::string m = pstf::menu::SaveSearchLua(on);
  const size_t a = m.find('`'), b = m.rfind('`');
  return m.substr(a + 1, b - a - 1);
}

const char* kSetup = R"LUA(
function pstfTx(k) return k end
kept = {}
function PSTF_SaveSearch(menu, text, sort, top)
	if text == nil then local k = kept[menu] or {} return k.text or '', k.sort or 0, k.top or 0 end
	kept[menu] = {text = text, sort = sort, top = top or (kept[menu] or {}).top}
	writes = (writes or 0) + 1
end
times = {}
function PSTF_SaveTime(f) return times[f] or 0 end
gameSaves = {files = {
	{fileName = '000000126-The Hive - Day 11, Hour 9', slotName = 'The Hive - Day 11, Hour 9'},
	{fileName = '000000001-Quick-Save', slotName = 'Quick-Save', areaName = 'Mortuary'},
	{fileName = '000000130-before the fight', slotName = 'Before the fight', areaName = 'Lower Ward'},
	{fileName = '000000127-Ragpicker\'s Square', slotName = 'ragpicker\'s square', areaName = 'The Hive'},
	{fileName = ''},
}}
times['000000126-The Hive - Day 11, Hour 9'] = 100
times['000000001-Quick-Save'] = 400
times['000000130-before the fight'] = 300
times['000000127-Ragpicker\'s Square'] = 200
currentSave = 0
function shown(m)
	local t = {}
	for i, o in ipairs(pstfSaves[m].shown) do t[#t + 1] = o end
	return table.concat(t, ',')
end
)LUA";

TEST_CASE("save search: the Lua filters by name and area, case-insensitive, and keeps the new-save slot") {
  Lua l;
  CHECK(l.Run(kSetup).empty());
  CHECK(l.Run(Chunk(true)).empty());
  CHECK(l.Run("pstfSaveSync('SAVE', 'currentSave')").empty());
  CHECK(l.Str("shown('SAVE')") == "1,2,3,4,5");  // nothing typed: the game's rows, the game's order
  CHECK(l.Run("pstfSaveFindSAVE = 'HIVE' pstfSaveSync('SAVE', 'currentSave')").empty());
  CHECK(l.Str("shown('SAVE')") == "1,4,5");  // the name, then the area field; the empty slot stays at its end
  CHECK(l.Run("pstfSaveFindSAVE = '  mortuary ' pstfSaveSync('SAVE', 'currentSave')").empty());
  CHECK(l.Str("shown('SAVE')") == "2,5");
  CHECK(l.Run("pstfSaveFindSAVE = 'the fight' pstfSaveSync('SAVE', 'currentSave')").empty());
  CHECK(l.Str("shown('SAVE')") == "3,5");  // both words, anywhere
  CHECK(l.Run("pstfSaveFindSAVE = '000000' pstfSaveSync('SAVE', 'currentSave')").empty());
  CHECK(l.Str("shown('SAVE')") == "5");  // the folder's number is not part of the name
  CHECK(l.Run("pstfSaveFindSAVE = 'hive%' pstfSaveSync('SAVE', 'currentSave')").empty());
  CHECK(l.Str("shown('SAVE')") == "5");  // plain text, not a Lua pattern
  CHECK(l.Str("pstfSaveOrig('SAVE', 1)") == "5" && l.Str("pstfSaveOrig('SAVE', 9)") == "9");
  CHECK(l.Str("kept.SAVE.text") == "hive%" && l.Str("kept.LOAD") == "nil");  // kept as typed, per screen
}

TEST_CASE("save search: the Lua sorts A to Z and newest first, and the sort is kept") {
  Lua l;
  CHECK(l.Run(kSetup).empty());
  CHECK(l.Run(Chunk(true)).empty());
  CHECK(l.Run("pstfSaveSync('LOAD', 'currentSave')").empty());
  CHECK(l.Str("pstfSaveSortText('LOAD')") == "menu.save_sort_game");
  CHECK(l.Run("pstfSaveSortNext('LOAD') pstfSaveSync('LOAD', 'currentSave')").empty());
  CHECK(l.Str("pstfSaveSortText('LOAD')") == "menu.save_sort_name");
  CHECK(l.Str("shown('LOAD')") == "3,2,4,1,5");  // Before, Quick, ragpicker's (any case), The Hive; the empty slot last
  CHECK(l.Run("pstfSaveSortNext('LOAD') pstfSaveSync('LOAD', 'currentSave')").empty());
  CHECK(l.Str("shown('LOAD')") == "2,3,4,1,5");  // newest first by the folder's time
  CHECK(l.Str("kept.LOAD.sort") == "2");
  CHECK(l.Run("pstfSaveSortNext('LOAD') pstfSaveSync('LOAD', 'currentSave')").empty());
  CHECK(l.Str("shown('LOAD')") == "1,2,3,4,5" && l.Str("kept.LOAD.sort") == "0");
}

TEST_CASE("save search: a click in our list sets the game's row, and the game's own changes move our highlight") {
  Lua l;
  CHECK(l.Run(kSetup).empty());
  CHECK(l.Run(Chunk(true)).empty());
  CHECK(l.Run("pstfSaveSync('LOAD', 'currentSave')").empty());  // the first one reads the kept search
  CHECK(l.Run("currentSave = 4 pstfSaveFindLOAD = 'hive' pstfSaveSync('LOAD', 'currentSave')").empty());
  CHECK(l.Str("shown('LOAD')") == "1,4,5" && l.Str("pstfSaveRowLOAD") == "2");  // the game's row 4 is our row 2
  CHECK(l.Run("pstfSaveRowLOAD = 1 pstfSaveSync('LOAD', 'currentSave')").empty());  // the list was clicked
  CHECK(l.Str("currentSave") == "1");
  CHECK(l.Run("pstfSaveRowLOAD = 3 pstfSaveSync('LOAD', 'currentSave')").empty());
  CHECK(l.Str("currentSave") == "5");  // the new-save slot keeps its own number
  CHECK(l.Run("currentSave = 4 pstfSaveSync('LOAD', 'currentSave')").empty());  // the game's code picked a row
  CHECK(l.Str("pstfSaveRowLOAD") == "2");
  CHECK(l.Run("currentSave = 2 pstfSaveSync('LOAD', 'currentSave')").empty());  // a row the search hides
  CHECK(l.Str("pstfSaveRowLOAD") == "0" && l.Str("currentSave") == "2");
  // the engine builds a new table (a save was deleted): the rows follow it, the selection is found again
  CHECK(l.Run("table.remove(gameSaves.files, 1) gameSaves.files = {table.unpack(gameSaves.files)} currentSave = 3 "
              "pstfSaveSync('LOAD', 'currentSave')").empty());
  CHECK(l.Str("shown('LOAD')") == "3,4" && l.Str("pstfSaveRowLOAD") == "1");
}

TEST_CASE("save search: switched off, the rows are the game's and nothing is kept; the last search comes back") {
  Lua l;
  CHECK(l.Run(kSetup).empty());
  CHECK(l.Run("kept.LOAD = {text = 'quick', sort = 1}").empty());
  CHECK(l.Run(Chunk(true)).empty());
  CHECK(l.Run("pstfSaveSync('LOAD', 'currentSave')").empty());
  CHECK(l.Str("pstfSaveFindLOAD") == "quick" && l.Str("pstfSaves.LOAD.sort") == "1" && l.Str("shown('LOAD')") == "2,5");
  CHECK(l.Str("writes") == "nil");  // reading it back writes nothing
  CHECK(l.Run("PSTF_SAVEFIND = 0 pstfSaveSync('LOAD', 'currentSave')").empty());
  CHECK(l.Str("shown('LOAD')") == "1,2,3,4,5" && l.Str("pstfSaveOn('LOAD')") == "false" && l.Str("pstfSaveHint('LOAD')") == "false");
  CHECK(l.Str("writes") == "nil");
  Lua off;
  CHECK(off.Run(kSetup).empty());
  CHECK(off.Run(Chunk(false)).empty());
  CHECK(off.Run("pstfSaveFindLOAD = 'hive' pstfSaveSync('LOAD', 'currentSave')").empty());
  CHECK(off.Str("shown('LOAD')") == "1,2,3,4,5" && off.Str("pstfSaveHint('LOAD')") == "false");
}

// One drawn frame of the LOAD list, as the engine does it: `top` is the list's position.
const char* kDraw = R"LUA(
function draw(content)
	pstfSaveSync('LOAD', 'currentSave')
	local r = pstfSaveScrollLOAD(top, 554, content)
	if r then top = r end
end
function open() top = 0 pstfSaveOpen('LOAD') end
)LUA";

TEST_CASE("save search: the list opens where it was left, in the same session and the next") {
  Lua l;
  CHECK(l.Run(kSetup).empty() && l.Run(Chunk(true)).empty() && l.Run(kDraw).empty());
  CHECK(l.Run("open() draw(3000)").empty() && l.Str("top") == "0" && l.Str("writes") == "nil");
  CHECK(l.Run("top = -700 for i = 1, 30 do draw(3000) end").empty());
  CHECK(l.Str("kept.LOAD") == "nil");  // written once it stood still, not while it moves
  CHECK(l.Run("draw(3000) draw(3000)").empty() && l.Str("kept.LOAD.top") == "-700" && l.Str("writes") == "1");
  CHECK(l.Run("top = -900 draw(3000) pstfSaveClose('LOAD')").empty() && l.Str("kept.LOAD.top") == "-900");  // or as it closes
  CHECK(l.Run("open() draw(3000)").empty() && l.Str("top") == "-900");
  CHECK(l.Run("top = -100 draw(3000)").empty() && l.Str("top") == "-100");  // put back once, then the player's
  // the next session reads the file; saves were deleted, so the end of the list is nearer
  Lua n;
  CHECK(n.Run(kSetup).empty() && n.Run("kept.LOAD = {text = 'hive', sort = 1, top = -900}").empty());
  CHECK(n.Run(Chunk(true)).empty() && n.Run(kDraw).empty());
  CHECK(n.Run("local f = gameSaves gameSaves = nil open() draw(0) gameSaves = f").empty() && n.Str("top") == "0");  // no rows yet: it waits
  CHECK(n.Run("draw(1054)").empty() && n.Str("top") == "-500");
  CHECK(n.Str("pstfSaveFindLOAD") == "hive" && n.Str("pstfSaves.LOAD.sort") == "1");
  // a new search keeps the noted place in the file
  CHECK(n.Run("pstfSaveFindLOAD = 'x' pstfSaveSync('LOAD', 'currentSave')").empty() && n.Str("kept.LOAD.top") == "-900");
}

TEST_CASE("save search: with save_scroll or save_search off the engine's scrolling is left alone") {
  for (const char* off : {"PSTF_SAVESCROLL = 0", "PSTF_SAVEFIND = 0"}) {
    Lua l;
    CHECK(l.Run(kSetup).empty() && l.Run("kept.LOAD = {top = -900}").empty() && l.Run(Chunk(true)).empty() && l.Run(kDraw).empty());
    CHECK(l.Run(off).empty() && l.Run("open() for i = 1, 40 do draw(3000) end").empty() && l.Str("top") == "0");
    CHECK(l.Run("top = -50 for i = 1, 40 do draw(3000) end pstfSaveClose('LOAD')").empty());
    CHECK(l.Str("top") == "-50" && l.Str("writes") == "nil");
  }
  CHECK(pstf::menu::SaveSearchLua(true, false).find("PSTF_SAVESCROLL = 0\n") != std::string::npos);
}

}  // namespace
