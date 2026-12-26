// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for shared rolls and effect lists in multiplayer: packets (roll_sync.h, turn_sync.h NetStatus), the watched roll
// panel (roll_menu.cpp) and another player's dialogue rows (dlgroll_menu.cpp).
#include <string>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include "mini_test.h"
#include "modules/dlgroll/dlgroll_menu.h"
#include "modules/rolls/roll_menu.h"
#include "modules/rolls/roll_sync.h"
#include "modules/tbc/conditions.h"
#include "modules/tbc/turn_sync.h"

using namespace pstf;

namespace {
std::string Run(lua_State* L, const std::string& code) {
  lua_settop(L, 0);
  if (luaL_dostring(L, code.c_str())) return std::string("error: ") + lua_tostring(L, -1);
  if (lua_gettop(L) == 0) return "nil";
  const char* s = luaL_tolstring(L, -1, nullptr);
  return s ? s : "nil";
}
// The Lua between the first pair of backticks lines.
std::string Chunk(const std::string& menu) {
  const size_t a = menu.find("`\n") + 2;
  return menu.substr(a, menu.find("\n`\n", a) - a);
}
const char* kWorld = R"(
log, now, menus = {}, 1000, {}
worldScreen = { paused = false, CheckIfPaused = function(s) return s.paused end, TogglePauseGame = function(s) s.paused = not s.paused end }
engine = worldScreen
e = { GetActiveEngine = function() return engine end }
function Infinity_GetClockTicks() return now end
function Infinity_GetScreenSize() return 1920, 1080 end
function Infinity_SetArea() end
function Infinity_PushMenu(m) menus[m] = true end
function Infinity_PopMenu(m) menus[m] = nil end
function Infinity_IsMenuOnStack(m) return menus[m] == true end
function Infinity_FetchString(n) return ({ [10] = 'Hello.', [11] = 'Pry the bolts out.', [12] = 'Goodbye.' })[n] or 'x' end
function pstfTx(k, a) return k .. (a and (':' .. a) or '') end
function PSTF_RollShare(...) log[#log + 1] = 'open ' .. table.concat({...}, ' ') end
function PSTF_RollShareThrow(...) log[#log + 1] = 'throw ' .. table.concat({...}, ' ') end
function PSTF_RollShareClose() log[#log + 1] = 'close' end
function PSTF_RollHeard(ok) log[#log + 1] = 'sound ' .. ok end
function PSTF_RollSkipSound(ok) log[#log + 1] = 'skip sound ' .. ok end
function PSTF_RollShareSkip() log[#log + 1] = 'skip' end
online = true
function PSTF_RollWatched() return online end
function PSTF_DlgObscure(s) return (s:gsub('%a', '.')) end
function getDialogEntryText(row) return dialogTable[row].text end
function getDialogRowClickable(row) return true end
function triggerChatboxScroll() end
function buildResponsesList() end
dialogTable, dialogOverflowTable = {}, {}
)";
template <typename M>
bool CutRefused(const std::string& b) {
  for (size_t n = 0; n < b.size(); ++n) {
    const std::string cut = b.substr(0, n);
    net::NetReader r(cut);
    M m;
    if (r.Ours() && m.Read(r)) return false;
  }
  return true;
}
}  // namespace

TEST_CASE("roll sync: packets arrive as sent, cut ones are refused") {
  rolls::NetRollOpen o{rolls::RollKind::BashDoor, 0, -2, 18}, o2;
  std::string b = o.Pack();
  net::NetReader r(b);
  CHECK(r.type == net::NetMsg::RollOpen && o2.Read(r) && o2.kind == rolls::RollKind::BashDoor && o2.mod == -2 && o2.dc == 18);
  CHECK(CutRefused<rolls::NetRollOpen>(b));
  rolls::NetRollThrow t{20, 23, 3}, t2;
  b = t.Pack();
  net::NetReader rt(b);
  CHECK(t2.Read(rt) && t2.natural == 20 && t2.total == 23 && t2.outcome == 3);
  t.natural = 21;
  b = t.Pack();
  net::NetReader bad(b);
  CHECK(!t2.Read(bad));  // no such d20
  rolls::NetRollRows w, w2;
  w.rows = {{10, 1, 0, false}, {11, 0, 36, true}};
  b = w.Pack();
  net::NetReader rw(b);
  CHECK(w2.Read(rw) && w2.rows.size() == 2 && w2.rows[1].strref == 11 && w2.rows[1].stat == 36 && w2.rows[1].failed && w2.rows[0].number == 1);
  CHECK(CutRefused<rolls::NetRollRows>(b));
  rolls::NetLockFail f{1, {1, 5}, {2, 9}, true}, f2;
  b = f.Pack();
  net::NetReader rf(b);
  CHECK(f2.Read(rf) && f2.act == 1 && f2.actor == f.actor && f2.target == f.target && f2.failed);
}

TEST_CASE("status sync: a creature's effects arrive; sent again when a player would see a change") {
  tbc::NetStatus s, t;
  s.id = {3, 77};
  s.fx = {{1, "SPPR101", 0x400, 300, false, 0}, {2, "POTN14", 0, 90, true, 61}};
  s.conditions = {{109, 4096, 150, "SPWI307"}};
  const std::string b = s.Pack();
  net::NetReader r(b);
  CHECK(t.Read(r) && t.id == s.id && t.fx.size() == 2 && t.conditions.size() == 1);
  CHECK(t.fx[0].parent == "SPPR101" && t.fx[0].flags == 0x400 && t.fx[0].left == 300 && !t.fx[0].delayed && t.fx[0].parent_type == 1);
  CHECK(t.fx[1].delayed && t.fx[1].parent_type == 2 && t.fx[1].opcode == 61);
  CHECK(t.conditions[0].opcode == 109 && t.conditions[0].type == 4096 && t.conditions[0].parent == "SPWI307");
  CHECK(CutRefused<tbc::NetStatus>(b));
  s.fx[0].left = 290;  // still 4 rounds of 75
  CHECK(s.Key(75) == t.Key(75));
  s.fx[0].left = 225;  // 3
  CHECK(s.Key(75) != t.Key(75));
  CHECK(tbc::NetStatus{}.Key(75).empty());
  CHECK(tbc::ConditionOpcode(109) && tbc::ConditionOpcode(128) && !tbc::ConditionOpcode(0) && !tbc::ConditionOpcode(8));
}

TEST_CASE("roll panel: who rolls tells the others: opened, thrown, closed; a blocked lock is not told") {
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  CHECK(Run(L, kWorld) == "nil");
  CHECK(Run(L, Chunk(rolls::RollPanelMenu(false))) == "nil");
  CHECK(Run(L, "return tostring(pstfDrOpen{ kind = 1, stat = 0, mod = 4, dc = 12, pause = true, roll = function() return 9, 13, 1 end })") == "true");
  CHECK(Run(L, "pstfDrRollClick() pstfDrContinue() return table.concat(log, ',')") == "open 1 0 4 12,throw 9 13 1,close");
  CHECK(Run(L, "log = {} pstfDrOpen{ kind = 1, mod = 4, dc = 12, note = 'blocked' } pstfDrBack() return #log") == "0");
  lua_close(L);
}

TEST_CASE("roll panel: another player's roll is watched: no rolling here, same throw, closes by itself; ours goes first") {
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  Run(L, kWorld);
  Run(L, Chunk(rolls::RollPanelMenu(false)));
  Run(L, "pstfDrWatch{ title = 't', ab = 'a', card = 1, mod = 4, dc = 12, note = 'watch' }");
  CHECK(Run(L, "return tostring(pstfDr.open) .. tostring(pstfDrCanRoll())") == "truefalse");
  CHECK(Run(L, "pstfDrRollClick() return tostring(pstfDr.t0)") == "nil");
  CHECK(Run(L, "pstfDrWatchThrow(20, 24, 3) return pstfDr.nat .. ' ' .. pstfDr.total .. ' ' .. tostring(pstfDr.ok) .. ' ' .. table.concat(log, ',')") == "20 24 true sound 1");
  // the roller presses Continue at once: the throw still plays out here, then the panel goes
  CHECK(Run(L, "pstfDrWatchClose() now = now + 1000 return tostring(pstfDrTick())") == "true");
  CHECK(Run(L, "now = now + 60000 return tostring(pstfDrTick()) .. tostring(pstfDr.open)") == "falsefalse");
  // closed before the throw: at once; the player gone: at once; on another screen: not opened
  Run(L, "pstfDrWatch{ mod = 0, dc = 1, card = 1, note = 'w' } pstfDrWatchClose()");
  CHECK(Run(L, "return tostring(pstfDrTick())") == "false");
  Run(L, "pstfDrWatch{ mod = 0, dc = 1, card = 1, note = 'w' } online = false");
  CHECK(Run(L, "return tostring(pstfDrTick())") == "false");
  CHECK(Run(L, "online = true engine = {} pstfDrWatch{ mod = 0, dc = 1, card = 1, note = 'w' } engine = worldScreen return tostring(pstfDr.open)") == "false");
  // our own roll replaces a watched one, never the other way round
  Run(L, "log = {} pstfDrWatch{ mod = 0, dc = 1, card = 1, note = 'w' }");
  CHECK(Run(L, "return tostring(pstfDrOpen{ kind = 0, stat = 36, mod = 1, dc = 10, roll = function() return 1, 2, 2 end })") == "true");
  Run(L, "pstfDrWatch{ mod = 0, dc = 1, card = 1, note = 'w' } pstfDrWatchThrow(5, 5, 0) pstfDrWatchClose()");
  CHECK(Run(L, "return tostring(pstfDr.open) .. tostring(pstfDr.r.watch) .. tostring(pstfDr.t0) .. table.concat(log, ',')") == "truenilnilopen 0 36 1 10");
  lua_close(L);
}

TEST_CASE("roll panel: a click while it rolls goes to where the skipped sound starts, once; the others follow") {
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  Run(L, kWorld);
  CHECK(Run(L, Chunk(rolls::RollPanelMenu(false))) == "nil");
  for (const bool ok : {true, false}) {
    const std::string to = ok ? "5373" : "5672", out = ok ? "1" : "0";
    Run(L, "log = {} pstfDrOpen{ kind = 1, stat = 0, mod = 4, dc = 12, card = 1, roll = function() return 9, 13, " + out + " end }");
    CHECK(Run(L, "pstfDrSkip() return tostring(pstfDrCanSkip()) .. tostring(pstfDr.t0)") == "falsenil");  // nothing thrown yet
    CHECK(Run(L, "log = {} pstfDrRollClick() now = now + 299 return tostring(pstfDrCanSkip())") == "false");  // a double click
    CHECK(Run(L, "now = now + 1 return tostring(pstfDrCanSkip())") == "true");
    CHECK(Run(L, "pstfDrSkip() return pstfDrMs()") == to);
    CHECK(Run(L, "return table.concat(log, ',')") == "throw 9 13 " + out + ",skip sound " + out + ",skip");
    // the total is on the die, no banner yet; a second click does nothing
    CHECK(Run(L, "return tostring(pstfDrDieFrame() % 50 == (24 + 22) % 50) .. tostring(pstfDrCardOn()) .. tostring(pstfDrBannerOn())") == "truefalsefalse");
    CHECK(Run(L, "pstfDrSkip() return pstfDrMs() .. ' ' .. #log .. tostring(pstfDrCanSkip())") == to + " 3false");
    CHECK(Run(L, "now = now + " + std::string(ok ? "877" : "1328") + " return tostring(pstfDrBannerOn()) .. tostring(pstfDrContinueOn())") == "truefalse");
    CHECK(Run(L, "now = now + 400 return tostring(pstfDrContinueOn())") == "true");
    Run(L, "pstfDrClose()");
    // up to the result hit, not after it
    Run(L, "pstfDrOpen{ mod = 4, dc = 12, card = 1, roll = function() return 9, 13, " + out + " end } pstfDrRollClick()");
    CHECK(Run(L, "now = now + pstfDrPopAt() - 1 return tostring(pstfDrCanSkip())") == "true");
    CHECK(Run(L, "now = now + 1 return tostring(pstfDrCanSkip())") == "false");
    Run(L, "pstfDrClose()");
  }
  // watched: the roller's skip moves this panel too and is not told back; never our own roll
  Run(L, "log = {} pstfDrWatch{ mod = 4, dc = 12, card = 1, note = 'w' } pstfDrWatchSkip() pstfDrWatchThrow(20, 24, 3) pstfDrWatchSkip()");
  CHECK(Run(L, "return pstfDrMs() .. table.concat(log, ',')") == "5373sound 1,skip sound 1");
  Run(L, "pstfDrClose() pstfDrOpen{ mod = 4, dc = 12, card = 1, roll = function() return 9, 13, 1 end } pstfDrRollClick() pstfDrWatchSkip()");
  CHECK(Run(L, "return pstfDrMs()") == "0");
  lua_close(L);
}

TEST_CASE("dlgroll: another player's list replaces ours, with its roll rows; nothing in it can be rolled") {
  // the engine's lines here with markers (and overflow behind Show More), or plain numbered ones
  for (const char* marker : {"1", "nil"}) {
    lua_State* L = luaL_newstate();
    luaL_openlibs(L);
    Run(L, kWorld);
    CHECK(Run(L, Chunk(dlgroll::DialogueRollLua())) == "nil");
    Run(L, std::string("worldScreen.OnDialogReplyClick = function(_, m) log[#log + 1] = 'click ' .. m end dialogTable = { { text = 'Skeleton: 1. is a number' }, { text = '    ^0xff212eff1.^- Hello.', marker = ") +
               marker + " } } dialogOverflowTable = { { text = '    ^0xff212eff2.^- Goodbye.', marker = 2 } }");
    Run(L, "pstfDlgFar({ { strref = 10, n = 1 }, { strref = 11, n = 0, ab = 'Strength', state = 'locked' }, { strref = 12, n = 2 } }, 0x212eff, 0xbed7d7)");
    CHECK(Run(L, "return #dialogTable .. #dialogOverflowTable") == "40");
    CHECK(Run(L, "return dialogTable[1].text") == "Skeleton: 1. is a number");
    CHECK(Run(L, "return dialogTable[2].text") == "    ^0xff212eff1.^- ^0xffbed7d7Hello.^-");
    const std::string roll = Run(L, "return getDialogEntryText(3)");
    CHECK(roll.find("[Strength]") != std::string::npos && roll.find("Pry") == std::string::npos);
    CHECK(Run(L, "pstfDlgReplyClick(dialogTable[3].marker) return tostring(#log)") == "0");
    // the roll was won: the numbers moved
    Run(L, "pstfDlgFar({ { strref = 10, n = 1 }, { strref = 11, n = 2, ab = 'Strength' }, { strref = 12, n = 3 } }, 0x212eff, 0xbed7d7)");
    CHECK(Run(L, "return #dialogTable .. dialogTable[3].text") == "4    ^0xff212eff2.^- ^0xff7ad2ff[Strength]^- ^0xffbed7d7Pry the bolts out.^-");
    CHECK(Run(L, "return dialogTable[4].text") == "    ^0xff212eff3.^- ^0xffbed7d7Goodbye.^-");
    lua_close(L);
  }
}

TEST_CASE("net: a packet's sender is known by its place in the list; its Hello gives the player number") {
  net::NetSenders s;
  CHECK(s.Player(0) == 0);
  s.Hello(0, 0);  // still joining: no number yet
  CHECK(s.Player(0) == 0);
  s.Hello(0, 1), s.Hello(1, 2);
  CHECK(s.Player(0) == 1 && s.Player(1) == 2 && s.Player(2) == 0);
  s.Hello(1, 3);  // someone else has that place now
  CHECK(s.Player(1) == 3);
}
