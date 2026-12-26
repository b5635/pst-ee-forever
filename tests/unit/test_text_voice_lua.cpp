// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for the text voice Lua (src/modules/voice/text_voice_lua.cpp), run in Lua 5.2: which text is on screen.
// Book of Torment v2.2's New journal style (lib/g-bt_ui.tpa section 05) pushes JOURNAL_NEW_BESTIARY over its
// JOURNAL_NEW menu for the bestiary and never sets journalMode.
#include <string>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include "mini_test.h"
#include "modules/voice/text_voice.h"

using namespace pstf::voice;

namespace {

std::string Run(lua_State* L, const std::string& code) {
  if (luaL_loadbuffer(L, code.data(), code.size(), "test") != LUA_OK || lua_pcall(L, 0, 1, 0) != LUA_OK) {
    std::string e = lua_tostring(L, -1);
    lua_pop(L, 1);
    return "ERROR " + e;
  }
  std::string r = lua_isstring(L, -1) ? lua_tostring(L, -1) : "nil";
  lua_pop(L, 1);
  return r;
}

const char* kWorld = R"LUA(
const = { JOURNAL_MODE_QUESTS = 1, JOURNAL_MODE_JOURNAL = 2, JOURNAL_MODE_BESTIARY = 3 }
stack = {}
function Infinity_IsMenuOnStack(name) return stack[name] == true end
journalMode = const.JOURNAL_MODE_QUESTS
currentQuestType = 0
quests = { { stateType = 0, entries = { { id = 500 } } } }
selectedQuest = 1
bestiary = { { desc0 = 9001 }, { global = 'BEAST_V', desc0 = 9002, desc1 = 9003 } }
selectedBestiaryCreature = 1
function Infinity_GetScriptVarInt(name) return 1 end
)LUA";

std::string Shown(lua_State* L) { return Run(L, "local k, r = pstfTvShown() return tostring(k) .. ' ' .. tostring(r)"); }

}  // namespace

TEST_CASE("text voice Lua: vanilla journal pages by journalMode; Book of Torment's New bestiary by its menu") {
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  CHECK(Run(L, kWorld) == "nil");
  std::string chunk = TextVoiceLua({});
  chunk = chunk.substr(chunk.find('`') + 1, chunk.rfind('`') - chunk.find('`') - 1);
  CHECK(Run(L, chunk) == "nil");
  CHECK(Shown(L) == "nil nil");  // no journal open
  Run(L, "stack.JOURNAL = true");
  CHECK(Shown(L) == "quest 500");
  Run(L, "journalMode = const.JOURNAL_MODE_BESTIARY");
  CHECK(Shown(L) == "beast 9001");
  // Book of Torment's New style: journalMode still says quests, the bestiary menu is up
  Run(L, "journalMode = const.JOURNAL_MODE_QUESTS stack.JOURNAL_NEW = true stack.JOURNAL_NEW_BESTIARY = true selectedBestiaryCreature = 2");
  CHECK(Shown(L) == "beast 9003");  // the variant the script variable picks
  Run(L, "stack.JOURNAL_NEW_BESTIARY = nil");
  CHECK(Shown(L) == "quest 500");
  lua_close(L);
}

TEST_CASE("text voice Lua: a kind switched in the options panel, off also stops what is being said") {
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  Run(L, kWorld);
  TextVoiceOptions none;
  none.quests = none.journal = none.bestiary = none.items = none.spells = none.biography = false;
  std::string chunk = TextVoiceLua(none);
  chunk = chunk.substr(chunk.find('`') + 1, chunk.rfind('`') - chunk.find('`') - 1);
  CHECK(Run(L, chunk) == "nil");
  Run(L, "stopped = 0 pstfTvStop = function() stopped = stopped + 1 end stack.JOURNAL = true");
  CHECK(Run(L, "return tostring(pstfTvOn.quest)") == "false");
  Run(L, "pstfTvSet('quest', true)");
  CHECK(Run(L, "return tostring(pstfTvOn.quest) .. stopped") == "true0");
  Run(L, "pstfTvSet('quest', false)");
  CHECK(Run(L, "return tostring(pstfTvOn.quest) .. stopped") == "false1");
  lua_close(L);
}
