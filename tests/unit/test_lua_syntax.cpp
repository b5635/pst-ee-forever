// SPDX-License-Identifier: GPL-2.0-or-later
// Every Lua chunk and menu the DLL hands to the game, compiled with Lua 5.2 (third_party/lua: the version the Infinity
// Engine EE runs). The game reports a broken chunk only as an error box or log line in play, and one syntax error takes
// the whole chunk down (a stray `end` once left the turn-based HUD without its status functions: "menu 553").
// In a menu text: `...` = a chunk; outside, a quoted string after `lua`, `enabled` or `clickable` is an expression and
// one after `action*` / `onOpen` / `onClose` a block of statements. Nothing runs: only luaL_loadbuffer.
#include <cctype>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include "core/text.h"
#include "core/text_en.h"
#include "mini_test.h"
#include "modules/chargen/chargen_screens.h"
#include "modules/dlgroll/dlgroll_menu.h"
#include "modules/locks/locks_menu.h"
#include "modules/menu/bio_picture.h"
#include "modules/menu/reveal_menu.h"
#include "modules/menu/save_search.h"
#include "modules/menu/wait_menu.h"
#include "modules/mp/mp_menu.h"
#include "modules/options/options_menu.h"
#include "modules/rolls/roll_menu.h"
#include "modules/tbc/hud.h"
#include "modules/tbc/ui_layout.h"
#include "modules/voice/narration.h"
#include "modules/voice/text_voice.h"

namespace {

// "" = compiles, else Lua's message (with the line inside the piece).
std::string Compile(const std::string& code, const std::string& name) {
  lua_State* L = luaL_newstate();
  std::string err;
  if (luaL_loadbuffer(L, code.data(), code.size(), name.c_str()) != LUA_OK) err = lua_tostring(L, -1);
  lua_close(L);
  return err;
}

std::string Lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// The word before position `at`, skipping white space (and the word before that one in *prev).
std::string WordBefore(const std::string& t, size_t at, size_t* start) {
  size_t e = at;
  while (e > 0 && std::isspace(static_cast<unsigned char>(t[e - 1]))) --e;
  size_t b = e;
  while (b > 0 && (std::isalnum(static_cast<unsigned char>(t[b - 1])) || t[b - 1] == '_')) --b;
  *start = b;
  return t.substr(b, e - b);
}

struct Piece {
  std::string what;  // where it came from, for the failure message
  std::string code;
};

// The Lua pieces of a menu text (a plain chunk with no backticks is one piece).
std::vector<Piece> Pieces(const std::string& menu, const std::string& src) {
  std::vector<Piece> out;
  if (menu.find('`') == std::string::npos && menu.find("\nmenu") == std::string::npos) {
    out.push_back({src + " chunk", menu});
    return out;
  }
  size_t i = 0;
  int chunk = 0;
  while (i < menu.size()) {
    const char c = menu[i];
    if (c == '`') {
      const size_t e = menu.find('`', i + 1);
      if (e == std::string::npos) {
        out.push_back({src + " unclosed backtick", "error('unclosed backtick')"});
        return out;
      }
      out.push_back({src + " chunk " + std::to_string(++chunk), menu.substr(i + 1, e - i - 1)});
      i = e + 1;
    } else if (c == '"') {
      const size_t e = menu.find('"', i + 1);
      if (e == std::string::npos) {
        out.push_back({src + " unclosed string", "error('unclosed string')"});
        return out;
      }
      const std::string body = menu.substr(i + 1, e - i - 1);
      size_t s1 = 0, s0 = 0;
      const std::string w1 = Lower(WordBefore(menu, i, &s1));
      const std::string w0 = Lower(WordBefore(menu, s1, &s0));
      const std::string where = src + " " + (w1 == "lua" ? w0 + " lua" : w1) + " \"" + body.substr(0, 60) + "\"";
      if (w1 == "lua" || w1 == "enabled" || w1 == "clickable")
        out.push_back({where, "return (" + body + ")"});
      else if (w1.rfind("action", 0) == 0 || w1 == "onopen" || w1 == "onclose")
        out.push_back({where, body});
      i = e + 1;
    } else {
      ++i;
    }
  }
  return out;
}

int CheckMenu(const std::string& menu, const std::string& src) {
  int n = 0;
  for (const Piece& p : Pieces(menu, src)) {
    const std::string err = Compile(p.code, p.what);
    CHECK_MSG(err.empty(), p.what + ": " + err);
    ++n;
  }
  return n;
}

}  // namespace

TEST_CASE("lua syntax: the checker itself sees a broken chunk, expression and action") {
  CHECK(Compile("function f() return 1 end", "ok").empty());
  CHECK(!Compile("function f() return 1 end\nend", "stray end").empty());  // the "menu 553" bug
  const auto p = Pieces("`\nx = 1\n`\nmenu\n{\n\tbutton\n\t{\n\t\tenabled \"a and\"\n\t\taction\n\t\t\"\n\t\t\tf(\n\t\t\"\n"
                        "\t\ttext lua \"t()\"\n\t\tbam \"NOT LUA\"\n\t}\n}\n",
                        "sample");
  CHECK(p.size() == 4);  // the chunk, enabled, action, text lua: the bam name is not Lua
  if (p.size() == 4) {
    CHECK(Compile(p[0].code, p[0].what).empty());
    CHECK(!Compile(p[1].code, p[1].what).empty());
    CHECK(!Compile(p[2].code, p[2].what).empty());
    CHECK(Compile(p[3].code, p[3].what).empty());
  }
}

TEST_CASE("lua syntax: turn-based HUD menus, both bars and party sizes") {
  using namespace pstf::tbc;
  CHECK(CheckMenu(BuildHudMenu(true, 6, "Home"), "hud bg3") > 100);
  CHECK(CheckMenu(BuildHudMenu(false, 8, ""), "hud classic 8") > 100);
  CHECK(CheckMenu(BuildSaveBannerMenu(), "save banner") > 0);
  CHECK(CheckMenu(BuildInitDiceMenu(), "initiative dice") > 0);
  CHECK(CheckMenu(BuildCombatTextMenu(), "combat text") > 0);
  CHECK(CheckMenu(kPortraitLua, "bg3 portraits") == 1);
  CHECK(CheckMenu(kClassicLua, "classic bar 8") == 1);
}

TEST_CASE("lua syntax: the other modules' menus") {
  CHECK(CheckMenu(pstf::menu::RevealMenu(true), "reveal button") >= 5);
  CHECK(CheckMenu(pstf::menu::BioPictureMenu(true), "biography picture") >= 3);
  CHECK(CheckMenu(pstf::menu::SaveSearchLua(true), "save search") == 1);
  CHECK(CheckMenu(pstf::menu::WaitMenu(), "wait") >= 3);
  {  // the expressions and actions the transform puts into the game's LOAD and SAVE menus
    const std::string list = "\tlist\n\t{\n\t\tcolumn\n\t\t{\n\t\t\tlabel\n\t\t\t{\n\t\t\t\tarea 0 0 9 9\n"
                             "\t\t\t\ttext lua \"gameSaves.files[rowNumber].slotName\"\n\t\t\t}\n\t\t}\n\t\tarea -3 80 1024 598\n"
                             "\t\ttable \"gameSaves.files\"\n\t\tvar currentSave\n\t\taction \"x = 1\"\n\t}\n";
    const std::string ui = "menu\n{\n\tname 'LOAD'\n" + list + "}\nmenu\n{\n\tname 'SAVE'\n" + list + "}\n";
    std::string done;
    const std::string out = pstf::menu::AddSaveSearch(ui, nullptr, &done);
    CHECK(done == "LOAD SAVE" && CheckMenu(out, "save search in LOAD and SAVE") >= 20);
  }
  CHECK(CheckMenu(pstf::dlgroll::DialogueRollLua(), "dialogue rolls") >= 1);
  CHECK(CheckMenu(pstf::locks::LockRollLua(), "lock rolls") >= 1);
  CHECK(CheckMenu(pstf::rolls::RollPanelMenu(true), "roll panel") > 10);
  CHECK(CheckMenu(pstf::rolls::RollPanelMenu(false), "roll panel 2d") > 10);
  CHECK(CheckMenu(pstf::options::OptionsWindowMenu(), "options window") > 10);
  CHECK(CheckMenu(pstf::voice::NarrationLua(true, true), "narration") >= 1);
  CHECK(CheckMenu(pstf::voice::NarrationLua(false, false), "narration off") >= 1);
  CHECK(CheckMenu(pstf::voice::TextVoiceLua(pstf::voice::TextVoiceOptions{}), "text voice") >= 1);
}

namespace {

// Every menu text the DLL hands to the game, in one string.
std::string AllMenus() {
  using namespace pstf::tbc;
  return BuildHudMenu(true, 6, "Home") + BuildHudMenu(false, 8, "") + BuildSaveBannerMenu() + BuildInitDiceMenu() +
         BuildCombatTextMenu() + kPortraitLua + kClassicLua + pstf::menu::RevealMenu(true) + pstf::menu::BioPictureMenu(true) + pstf::menu::WaitMenu() +
         pstf::dlgroll::DialogueRollLua() + pstf::locks::LockRollLua() + pstf::rolls::RollPanelMenu(true) +
         pstf::options::OptionsWindowMenu() + pstf::voice::NarrationLua(true, true) +
         pstf::voice::TextVoiceLua(pstf::voice::TextVoiceOptions{});
}

}  // namespace

TEST_CASE("lua syntax: the multiplayer screens (data/mp/mp_ui.menu, from tools/mp/build_mp_menu.ps1) and the start buttons") {
  std::ifstream f(PSTF_SOURCE_DIR "/data/mp/mp_ui.menu", std::ios::binary);
  const std::string m((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  CHECK(m.size() > 100000);
  CHECK(CheckMenu(m, "mp_ui.menu") > 100);
  CHECK(m.find("--PSTF-MP-SPLIT--") == std::string::npos && m.find("name 'START_MAIN'") == std::string::npos);  // the stand-in stays out
  std::string b;
  for (const auto& l : pstf::mp::StartButtons()) b += l + "\n";
  CHECK(CheckMenu("\nmenu\n{\n" + b + "}\n", "mp start buttons") >= 3);  // Multiplayer and the two status lines
  // every function the start screen calls is in the generated file
  for (const char* fn : {"mpHostPilot", "mpJoinPilot", "mpPilotLine", "mpStartDebugLine", "mpStartMenuVisible", "mpStartOnOpen",
                         "mpIsVoteRow", "mpVoteDialog", "mpVoteDebug", "mpVoteDebugOnce", "mpOnDialogLine", "mpDecorateVote"})
    CHECK_MSG(m.find(std::string("function ") + fn + "(") != std::string::npos, fn);
}

TEST_CASE("lua syntax: the character maker's panel") {
  pstf::chargen::Race r;
  r.id = "x", r.name = "It's \"X\"";
  CHECK(CheckMenu(pstf::chargen::PanelMenu({r}), "chargen panel") > 15);
  // the record screen with Customize in place of Biography for our characters (both buttons' conditions and actions)
  const auto e = pstf::chargen::EditMenu(
      "\r\nmenu\r\n{\r\n\tname 'CHARACTER'\r\n\tlabel\r\n\t{\r\n\t\tmosaic lua \"characters[currentID].pstPortrait\"\r\n\t}\r\n"
      "\tbutton\r\n\t{\r\n\t\tenabled \"not e:IsMultiplayer()\"\r\n\t\ttext \"BIOGRAPHY_BUTTON\"\r\n\t\taction\r\n\t\t\"\r\n"
      "\t\t\tInfinity_PushMenu('CHARACTER_BIOGRAPHY')\r\n\t\t\"\r\n\t}\r\n}\r\n");
  CHECK(e.customize && CheckMenu(e.text, "chargen record screen") == 6);
}

TEST_CASE("lua syntax: the texts table compiles and pstfTx fills it in, any translation included") {
  CHECK(CheckMenu("`\n" + pstf::TextLua() + "`\n", "text table") == 1);
  pstf::SetActiveText("xx", {{"tbc.too_far", "`]] \" \\ '\nline"}, {"tbc.turn_of", "{1} / {0}"}});
  const std::string lua = pstf::TextLua();
  pstf::SetActiveText("en_US", {});
  CHECK(CheckMenu("`\n" + lua + "`\n", "text table, hostile translation") == 1);
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  const std::string code = lua + "return pstfTx('tbc.turn_of', 3, 'Morte') .. '|' .. pstfTx('tbc.too_far') .. '|' .. "
                                 "pstfTx('no.such') .. '|' .. pstfTf('{0}{1}{0}', 'a')";
  std::string got;
  if (luaL_loadbuffer(L, code.data(), code.size(), "texts") == LUA_OK && lua_pcall(L, 0, 1, 0) == LUA_OK) got = lua_tostring(L, -1);
  else got = std::string("error: ") + lua_tostring(L, -1);
  lua_close(L);
  CHECK_MSG(got == "Morte / 3|`]] \" \\ '\nline|no.such|a{1}a", got.c_str());
}

TEST_CASE("lua syntax: every pstfTx key the menus use is a text of this build") {
  std::set<std::string> keys;
  for (size_t i = 0; i < pstf::kTextCount; ++i) keys.insert(pstf::kTexts[i].key);
  const std::string m = AllMenus();
  int n = 0;
  for (size_t at = m.find("pstfTx('"); at != std::string::npos; at = m.find("pstfTx('", at + 1)) {
    const size_t b = at + 8, e = m.find('\'', b);
    const std::string k = m.substr(b, e - b);
    CHECK_MSG(keys.count(k) == 1, ("unknown text key in a menu: " + k).c_str());
    ++n;
  }
  CHECK(n > 40);
  // no English left inline in the turn-based HUD's player texts (they come from pstfTx)
  for (const char* old : {"'Too far!'", "'Action available'", "'Turn-based combat'", "'ROLL FOR INITIATIVE!'",
                          "tooltip \"End Turn (End key)\"", "'Reveal details: on (click to turn off)'",
                          "'Total Bonus  '", "text \"Roll Dice\"", "'Journal entry'"})
    CHECK_MSG(m.find(old) == std::string::npos, old);
}
