// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for the companion's picture in the Biography window (src/modules/menu/bio_picture.h): the chunk runs in
// Lua 5.2 with a fake engine (menu stack, screen and window sizes, the journal's bestiary table).
#include <string>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include "mini_test.h"
#include "modules/menu/bio_picture.h"

using namespace pstf::menu;

namespace {

std::string Run(lua_State* L, const std::string& code) {
  if (luaL_loadbuffer(L, code.data(), code.size(), "test") != LUA_OK || lua_pcall(L, 0, 1, 0) != LUA_OK) {
    std::string e = std::string("error: ") + lua_tostring(L, -1);
    lua_pop(L, 1);
    return e;
  }
  std::string r = lua_isnil(L, -1) ? "nil" : (lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
  lua_pop(L, 1);
  return r;
}

std::string Chunk() {
  const std::string m = BioPictureMenu(true);
  return m.substr(m.find('`') + 1, m.rfind('`') - m.find('`') - 1);
}

// The engine and the journal's tables as far as the chunk needs them. Morte's animation knows its bestiary index (3);
// Annah's does not (-1), so she is found by name; the Transcendent One's picture follows a script variable.
const char* kWorld = R"LUA(
log = {}
stack = {}
screen = { 1920, 1080 }
bio = { 660, 240, 600, 600 }
vars = { TransOne = 1 }
function Infinity_IsMenuOnStack(m) return stack[m] == true end
function Infinity_PushMenu(m) stack[m] = true log[#log + 1] = 'push ' .. m end
function Infinity_PopMenu(m) stack[m] = nil log[#log + 1] = 'pop ' .. m end
function Infinity_GetScreenSize() return screen[1], screen[2] end
function Infinity_GetMenuArea(m) if m == 'CHARACTER_BIOGRAPHY' then return bio[1], bio[2], bio[3], bio[4] end end
areas = {}
function Infinity_SetArea(n, x, y, w, h) areas[n] = x .. ' ' .. y .. ' ' .. w .. ' ' .. h end
function Infinity_GetScriptVarInt(v) return vars[v] or 0 end
names = { [100] = 'Morte', [101] = 'Annah of the Shadows', [102] = 'Transcendent One', [103] = 'Unknown' }
function Infinity_FetchString(r) return names[r] or '' end
notes = {}
function PSTF_Note(t) notes[#notes + 1] = t end
sprites = { [11] = 3, [12] = -1, [13] = 9 }
function PSTF_SpriteBestiary(id) return sprites[id] or -1 end
bestiary = {
	{ index = 3, name = 100, imageKnown = 'BMORTE' },
	{ index = 5, name = 101, imageKnown = 'BANNAH' },
	{ index = 7, name = 102, imageKnown = 'BTRANS0', imageKnown1 = 'BTRANS1', global = 'TransOne' },
	{ index = 9, name = 103, placeholder = true, imageKnown = 'BNONE' },
}
characters = { [11] = { name = 'Morte' }, [12] = { name = 'Annah' }, [13] = { name = 'Nobody' } }
currentID = 11
)LUA";

lua_State* World() {
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  CHECK(Run(L, kWorld) == "nil");
  CHECK(Run(L, Chunk()) == "nil");
  return L;
}

}  // namespace

TEST_CASE("bio picture: up with the Biography window, the member's bestiary picture, gone with the window") {
  lua_State* L = World();
  Run(L, "pstfBioTick()");
  CHECK(Run(L, "return stack.PSTF_BIOPIC") == "nil");  // no Biography window: nothing
  Run(L, "stack.CHARACTER_BIOGRAPHY = true pstfBioTick()");
  CHECK(Run(L, "return stack.PSTF_BIOPIC and pstfBio.image") == "BMORTE");  // by the animation's bestiary index
  CHECK(Run(L, "return notes[#notes]") == "menu: biography picture BMORTE (bestiary index 3)");
  CHECK(Run(L, "return tostring(pstfBioLayout()) .. ' ' .. areas.pstfBioPlate .. ' | ' .. areas.pstfBioPic") ==
        "true 472 410 176 260 | 486 424 148 232");  // left of the window, centred on its height
  Run(L, "pstfBioTick() pstfBioTick()");
  CHECK(Run(L, "return #log") == "1");  // pushed once
  Run(L, "stack.CHARACTER_BIOGRAPHY = nil pstfBioTick()");
  CHECK(Run(L, "return log[#log]") == "pop PSTF_BIOPIC");
  CHECK(Run(L, "return tostring(pstfBioLayout())") == "false");
  lua_close(L);
}

TEST_CASE("bio picture: another member while the window is open; by name; by script variable; none") {
  lua_State* L = World();
  Run(L, "stack.CHARACTER_BIOGRAPHY = true pstfBioTick()");
  Run(L, "currentID = 12 pstfBioTick()");  // the sheet moved on to Annah: her animation has no index, her name finds her
  CHECK(Run(L, "return pstfBio.image") == "BANNAH");
  CHECK(Run(L, "return notes[#notes]") == "menu: biography picture BANNAH (name annah of the shadows)");
  // the variant the script variable picks (as getBestiaryImage)
  CHECK(Run(L, "return pstfBioEntryImage(bestiary[3])") == "BTRANS1");
  CHECK(Run(L, "vars.TransOne = 0 return pstfBioEntryImage(bestiary[3])") == "BTRANS0");
  CHECK(Run(L, "vars.TransOne = 4 return pstfBioEntryImage(bestiary[3])") == "BTRANS0");  // no such variant: imageKnown
  // a placeholder entry or no entry at all: no plate
  Run(L, "currentID = 13 pstfBioTick()");
  CHECK(Run(L, "return stack.PSTF_BIOPIC") == "nil");
  CHECK(Run(L, "return notes[#notes]:sub(1, 33)") == "menu: biography picture none: no ");
  // a made character has none, also with a companion's name or body (its card picture is for the turn order only)
  Run(L, "PSTF_CgOurs = function() return 1, 'assassin', 7 end pstfBio.key = nil currentID = 12 pstfBioTick()");
  CHECK(Run(L, "return stack.PSTF_BIOPIC") == "nil");
  lua_close(L);
}

TEST_CASE("bio picture: the switch off, and where the plate goes on other screens") {
  lua_State* L = World();
  Run(L, "PSTF_BIOPIC = 0 stack.CHARACTER_BIOGRAPHY = true pstfBioTick()");
  CHECK(Run(L, "return stack.PSTF_BIOPIC") == "nil");
  Run(L, "PSTF_BIOPIC = 1 pstfBioTick()");
  CHECK(Run(L, "return stack.PSTF_BIOPIC and 'up'") == "up");  // turned on live
  // no room on the left: right of the window
  CHECK(Run(L, "bio = { 100, 100, 800, 600 } local x, y = pstfBioPlace() return x .. ' ' .. y") == "912 270");
  // no room on either side: the screen's left edge
  CHECK(Run(L, "screen = { 1024, 768 } bio = { 112, 84, 800, 600 } local x, y = pstfBioPlace() return x .. ' ' .. y") ==
        "0 254");
  // a window taller than the screen: kept on screen
  CHECK(Run(L, "bio = { 400, -50, 400, 2000 } local x, y = pstfBioPlace() return x .. ' ' .. y") == "212 508");
  // the engine gives no area: a 640 x 480 window in the middle is assumed
  CHECK(Run(L, "bio = {} local x, y = pstfBioPlace() return x .. ' ' .. y") == "4 254");
  CHECK(Run(L, "screen = { 1600, 900 } local x, y = pstfBioPlace() return x .. ' ' .. y") == "292 320");
  lua_close(L);
}

TEST_CASE("bio picture: the game's own window has it in the wheel left of the text") {
  lua_State* L = World();
  // a centred menu's area is 0 0 766 593 on every screen (measured in game): the window is really at 129,87.5 here
  CHECK(Run(L, "screen = { 1024, 768 } bio = { 0, 0, 766, 593 } local x, y = pstfBioPlace() return x .. ' ' .. y") == "229 144");
  CHECK(Run(L, "screen = { 1920, 1080 } local x, y = pstfBioPlace() return x .. ' ' .. y") == "677 300");
  // the plate's corners stay inside the ring and its right edge left of the text box
  const double dx = kBioPlateW / 2.0, dy = kBioPlateH / 2.0;
  CHECK(dx * dx + dy * dy <= 157.0 * 157.0);
  CHECK(kBioHubX + kBioPlateW / 2 < 284);
  lua_close(L);
}
