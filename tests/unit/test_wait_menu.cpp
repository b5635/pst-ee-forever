// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for waiting instead of a refused rest (src/modules/menu/wait_menu.h): when it is offered, how long an hour is, and
// the menu's Lua with a fake engine (menu stack, pause, screens).
#include <string>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include "mini_test.h"
#include "modules/menu/wait_menu.h"

using namespace pstf::menu;

namespace {
std::string Do(lua_State* L, const std::string& code) {
  if (luaL_loadstring(L, code.c_str()) != LUA_OK || lua_pcall(L, 0, 1, 0) != LUA_OK) {
    const std::string e = std::string("error: ") + lua_tostring(L, -1);
    lua_pop(L, 1);
    return e;
  }
  const std::string r = lua_isnil(L, -1) ? "nil" : (lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
  lua_pop(L, 1);
  return r;
}
}  // namespace

TEST_CASE("wait: an hour is 4500 ticks, 1 to 4 of them") {
  CHECK(WaitTicks(1) == 4500 && WaitTicks(4) == 18000 && 24 * kTicksPerHour == 108000);
  CHECK(WaitTicks(0) == 0 && WaitTicks(5) == 0 && WaitTicks(-1) == 0);
}

TEST_CASE("wait: offered for a refusal, never in a fight, a dialogue, a cutscene or against the host") {
  CHECK(OfferWait(true, 0xF00375, 0, false, false));   // enemies near
  CHECK(OfferWait(true, 0xF00741, -1, false, false));  // the area allows no rest
  CHECK(!OfferWait(false, 0xF00375, 0, false, false));
  CHECK(!OfferWait(true, 0, 0, false, false));         // no refusal: he rests
  CHECK(!OfferWait(true, 0xF00375, 40, false, false));
  CHECK(!OfferWait(true, 0xF00375, 0, true, false) && !OfferWait(true, 0xF00375, 0, false, true));
  CHECK(!OfferWait(true, kRefusedNoPermission, 0, false, false));
}

TEST_CASE("wait: the menu takes the place of the game's message and gives the pause back") {
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  CHECK(Do(L, R"LUA(
stack, said, waited, paused = {}, {}, 0, false
function Infinity_IsMenuOnStack(m) return stack[m] == true end
function Infinity_PushMenu(m) stack[m] = true if m == 'PSTF_WAIT' then pstfWaitOpen() end end
function Infinity_PopMenu(m) stack[m] = nil if m == 'PSTF_WAIT' then pstfWaitClose() end end
function Infinity_FetchString(r) return 'ref ' .. r end
function Infinity_DisplayString(t) said[#said + 1] = t end
function pstfTx(k, n) return k .. (n and ' ' .. n or '') end
function PSTF_Wait(n) if refuse then return 0 end waited = waited + n return 1 end
worldScreen = {}
function worldScreen:CheckIfPaused() return paused end
function worldScreen:TogglePauseGame() paused = not paused end
storeScreen, active = {}, worldScreen
e = {}
function e:GetActiveEngine() return active end
function dismissBottomMessage() stack.WORLD_BOTTOM_MESSAGE = nil paused = false end
)LUA") == "nil");
  const std::string m = WaitMenu();
  CHECK(Do(L, m.substr(m.find('`') + 1, m.rfind('`') - m.find('`') - 1)) == "nil");
  // over the world: the bottom message goes, ours pauses
  CHECK(Do(L, "stack.WORLD_BOTTOM_MESSAGE = true paused = true return pstfWaitOffer(7)") == "shown");
  CHECK(Do(L, "return tostring(stack.WORLD_BOTTOM_MESSAGE) .. tostring(stack.PSTF_WAIT) .. tostring(paused) .. pstfWaitText()") ==
        "niltruetrueref 7");
  CHECK(Do(L, "pstfWaitPick(3) return waited .. tostring(stack.PSTF_WAIT) .. tostring(paused) .. said[1]") ==
        "3nilfalsemenu.waited_hours 3");
  // he had paused the game himself: it stays paused
  CHECK(Do(L, "function dismissBottomMessage() stack.WORLD_BOTTOM_MESSAGE = nil end stack.WORLD_BOTTOM_MESSAGE = true paused = true "
              "pstfWaitOffer(7) Infinity_PopMenu('PSTF_WAIT') return tostring(paused) .. waited") == "true3");
  // another screen: POPUP_INFO goes, no pause of ours
  CHECK(Do(L, "paused = false active = {} stack.POPUP_INFO = true return pstfWaitOffer(9) .. tostring(stack.POPUP_INFO) .. tostring(paused)") ==
        "shownnilfalse");
  CHECK(Do(L, "refuse = true pstfWaitPick(1) return said[#said] .. waited") == "menu.wait_refused3");
  // an inn has no room for them: the inn's own message stays
  CHECK(Do(L, "active = storeScreen stack.POPUP_INFO = true return pstfWaitOffer(9) .. tostring(stack.POPUP_INFO)") == "inntrue");
  lua_close(L);
}
