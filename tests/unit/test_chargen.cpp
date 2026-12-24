// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for the character maker's rules (src/modules/chargen/chargen_rules.h) and data/chargen/races.tsv.
#include <algorithm>
#include <array>
#include <fstream>
#include <set>
#include <sstream>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include "mini_test.h"
#include "modules/chargen/chargen_body.h"
#include "modules/chargen/chargen_rules.h"

using namespace pstf::chargen;

namespace {
std::string ReadRaces() {
  std::ifstream f(PSTF_SOURCE_DIR "/data/chargen/races.tsv", std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}
}  // namespace

TEST_CASE("chargen: the shipped races.tsv parses whole") {
  std::vector<std::string> bad;
  const auto rs = ParseRaces(ReadRaces(), &bad);
  CHECK(bad.empty());
  CHECK(rs.size() == 23);
  CHECK(rs[0].id == "nameless" && rs[0].anim == 0xF061 && rs[0].weapons.empty() && rs[0].needs.empty());
  CHECK(rs[13].id == "yuanti" && rs[13].anim == 0xED00 && rs[13].weapons == "ACS" && rs[13].adj[kDex] == 1);
  CHECK(!rs[13].casts && rs[13].needs == "MYU1SC");
  for (const auto& r : rs) {
    CHECK_MSG(r.anim != 0, r.id);
    const bool own = HeroNamed(r.id) >= 0;
    CHECK_MSG((r.anim >= 0xF000 && !own) == r.needs.empty(), r.id);  // PST's own bodies are always there
    CHECK_MSG(own || r.weapons.empty() == r.needs.empty(), r.id);    // only the ported ones have layers here
    CHECK_MSG(!r.fighter_only && (r.casts || !own), r.id);  // every hero can be any class
  }
}

TEST_CASE("chargen: a ported body is offered only with its BAMs, and a mage needs a casting pose") {
  const auto rs = ParseRaces(ReadRaces());
  CHECK(Available(rs, [](const std::string&) { return false; }).size() == 11);
  CHECK(Available(rs, [](const std::string& b) { return b == "MSKTSC"; }).back().id == "deadwarrior");
  Build b;
  b.cls = Class::Mage;
  b.bought = {3, 0, 0, 9, 9, 0};
  FillStars(&b);
  Race r;
  CHECK(Problem(b, r).empty());
  r.casts = false;
  CHECK(Problem(b, r) == "no_caster");
  b.cls = Class::Priest;
  CHECK(Problem(b, r) == "no_caster");
  r.casts = true;
  b.stars = {0, 0, 0, 1, 1};
  CHECK(Problem(b, r).empty());
  b.stars = {0, 1, 0, 1, 0};  // no axes for a priest
  CHECK(Problem(b, r) == "too_many");
  b.stars = {0, 0, 0, 1, 1};
  b.bought = {9, 9, 3, 0, 0, 0};
  r.adj[kWis] = -1;
  CHECK(Problem(b, r) == "prime");
}

TEST_CASE("chargen: a short row or a bad number is reported, the rest kept") {
  std::vector<std::string> bad;
  const auto rs = ParseRaces("a\tA\t0\t-\tyes\t-\t0\t0\t0\t0\t0\t0\t1\t1\t2\t00010203040506\tany\nb\tB\t0\n"
                             "c\tC\t0x1\tS\tno\tX\t0\tx\t0\t0\t0\t0\t1\t1\t1\t00010203040506\tany\r\n"
                             "d\tD\t0x1\tS\tno\tX\t0\t0\t0\t0\t0\t0\t1\t1\t1\t0001\tany\r\n", &bad);
  CHECK(rs.size() == 1 && bad.size() == 3 && rs[0].gender == 2 && rs[0].colours[6] == 6);
}

TEST_CASE("chargen: point buy from 9, 21 points, 18 at most") {
  Build b;
  CHECK(PointsLeft(b) == 21 && CanRaise(b, kStr) && !CanLower(b, kStr));
  b.bought[kStr] = 9;
  CHECK(!CanRaise(b, kStr));  // 18
  b.bought[kDex] = 9;
  b.bought[kCon] = 3;
  CHECK(PointsLeft(b) == 0 && !CanRaise(b, kInt));
  Race r;
  FillStars(&b);
  CHECK(Problem(b, r).empty());
  b.bought[kCon] = 2;
  CHECK(Problem(b, r) == "points_left");
  b.bought[kCon] = 4;
  CHECK(Problem(b, r) == "too_many");
}

TEST_CASE("chargen: race adjusts, clamped 3..25, and the class needs its main ability at 9") {
  Race r;
  r.adj[kInt] = -1;
  Build b;
  b.cls = Class::Mage;
  b.bought = {9, 9, 3, 0, 0, 0};
  CHECK(Final(b, r, kInt) == 8);
  CHECK(Problem(b, r) == "prime");
  b.cls = Class::Fighter;
  FillStars(&b);
  CHECK(Problem(b, r).empty() && Final(b, r, kStr) == 18);
  r.adj[kCha] = -20;
  CHECK(Final(b, r, kCha) == 3);
}

TEST_CASE("chargen: weapons a body shows") {
  Race y;
  y.weapons = "ACS";
  Race pst;
  CHECK(ShowsWeapon(y, 'A') && ShowsWeapon(y, 'S') && !ShowsWeapon(y, 'M'));
  CHECK(ShowsWeapon(pst, 'M'));
}

#include "modules/chargen/chargen_cre.h"
#include "modules/chargen/chargen_screens.h"

TEST_CASE("chargen panel: rules and races come from the C++ side, braces balance") {
  const std::string m = PanelMenu(ParseRaces(ReadRaces()));
  CHECK(m.find("base = 9, pool = 21, buyMax = 18, min = 3, max = 25") != std::string::npos);
  CHECK(m.find("{ id = 'yuanti', casts = false, fighter = false, woman = false, face = 'WMPNAM1', faceNo = 1, doll = 'IVPNOF', adj = {0, 1, 0, 1, 0, -2} }") != std::string::npos);
  int depth = 0, ticks = 0;
  for (char c : m) {
    depth += c == '{' ? 1 : c == '}' ? -1 : 0;
    ticks += c == '`';
  }
  CHECK(depth == 0 && ticks == 2);
  CHECK(m.find("pstfCgMore(6)") != std::string::npos && m.find("name 'PSTF_CHARGEN'") != std::string::npos);
  CHECK(LuaQuote("it's \"x\"`") == "'it\\'s x'");
}

TEST_CASE("chargen panel: its Lua gives the same answers as the C++ rules, and Create hands the choices over") {
  const auto rs = ParseRaces(ReadRaces());
  std::string lua = PanelLua(rs);
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  auto str = [&](const std::string& expr) {
    if (luaL_dostring(L, ("return " + expr).c_str()) != 0) return std::string("ERR ") + lua_tostring(L, -1);
    const char* s = lua_tostring(L, -1);
    std::string r = s ? s : "nil";
    lua_settop(L, 0);
    return r;
  };
  CHECK(luaL_dostring(L, "function pstfTx(k) return k end\ne = {IsMultiplayer = function() return MP end, IsHosting = function() return "
                         "HOST end}\nfunction Infinity_FocusTextEdit() end\nfunction Infinity_PopMenu(m) popped = m end\nfunction PSTF_CgCreate(...) sent = table.concat({...}, "
                         "' ') return REPLY or '', LINE end\nfunction Infinity_SendChatMessage(t, system) chat = t .. '|' .. "
                         "tostring(system) end\nfunction PSTF_CgReceive(t, h) got = t .. h return RLINE, RKIND, RNAME, RWHY end\nfunction mpOnChatMessage(t) before = t end\n"
                         "function PSTF_CgAsk(...) asked = table.concat({...}, ' ') return ASKREPLY or '', '[PFCQ:1]' end\n"
                         "function Infinity_DisplayString(t) shown = t end") == 0);
  CHECK(luaL_dostring(L, lua.c_str()) == 0);
  for (size_t r = 0; r < rs.size(); ++r)
    for (int c = 0; c < kClasses; ++c)
      for (const auto& bought : {std::array<int, 6>{9, 9, 3, 0, 0, 0}, {0, 0, 3, 9, 9, 0}, {0, 9, 0, 9, 0, 0}}) {
        Build b;
        b.bought = bought;
        b.cls = static_cast<Class>(c);
        std::string t;
        for (int v : bought) t += std::to_string(v) + ",";
        luaL_dostring(L, ("pstfCgName = 'x' pstfCg.race = " + std::to_string(r + 1) + " pstfCg.cls = " + std::to_string(c + 1) +
                          " pstfCg.bought = {" + t + "}").c_str());
        CHECK_MSG(str("(pstfCgProblem())") == Problem(b, rs[r]), rs[r].id);
        for (int align = 0; align < 9; ++align) {  // every alignment, with the weapon points spent
          b.align = align;
          b.stars = {};
          FillStars(&b);
          t.clear();
          for (int v : b.stars) t += std::to_string(v) + ",";
          luaL_dostring(L, ("pstfCg.align = " + std::to_string(align + 1) + " pstfCg.stars = {" + t + "}").c_str());
          CHECK_MSG(str("(pstfCgProblem())") == Problem(b, rs[r]), rs[r].id);
          CHECK_MSG(str("pstfCgStarsLeft()") == "0", rs[r].id);
        }
        luaL_dostring(L, "pstfCg.align = 5 pstfCg.stars = {0,0,0,0,0}");
        CHECK_MSG(str("pstfCgFinal(1)") == std::to_string(Final(b, rs[r], 0)), rs[r].id);
      }
  // another look brings its own face, picture, and a man's or a woman's voice; a hero's art missing changes nobody else's face
  luaL_dostring(L, "pstfCgFresh() pstfCgPick('race', 16) pstfCg.stars = {0,2,0,0,0}");
  CHECK(str("pstfCgRace().id .. pstfCgRace().face .. pstfCgRace().faceNo .. pstfCgDoll()") == "amazonWMPAMZ9IVPALF");
  luaL_dostring(L, "pstfCg.voice = 7 pstfCgPick('race', 17)");
  CHECK(str("pstfCgRace().face .. pstfCg.voice .. pstfCgDoll()") == "WMPASN7IVPSLF");
  luaL_dostring(L, "pstfCgPick('race', 23)");
  CHECK(str("pstfCgRace().face .. pstfCg.voice .. pstfCgDoll()") == "WMPWRL1IVPWLF");
  luaL_dostring(L, "pstfCg.voice = pstfCgNoVoice pstfCgPick('race', 22)");
  CHECK(str("pstfCgRace().face .. pstfCg.voice") == "WMPSOR10");
  {
    std::string two = PanelLua({rs[19], rs[21]}, true);  // necromancer and sorceress only
    luaL_dostring(L, ("e = nil function PSTF_CgVoice() end " + two).c_str());
    CHECK(str("pstfCgRace().face .. pstfCgRace().faceNo .. pstfCg.voice") == "WMPNEC131");
    luaL_dostring(L, "pstfCgPick('race', 2)");
    CHECK(str("pstfCgRace().face .. pstfCgRace().faceNo .. pstfCg.voice") == "WMPSOR156");
    luaL_dostring(L, "e = {IsMultiplayer = function() return MP end, IsHosting = function() return HOST end}");
    luaL_dostring(L, lua.c_str());
  }
  const std::string kael = "pstfCgName = 'Kael' pstfCg.race = 2 pstfCg.cls = 1 pstfCg.bought = {9,9,3,0,0,0} pstfCg.stars = {0,2,1,0,1} pstfCg.align = 7\n";
  // a guest's game asks the host's for the character
  luaL_dostring(L, (kael + "MP = true\npstfCgCreate()").c_str());
  CHECK(str("tostring(sent) .. '|' .. asked") == "nil|human_m 1 1 Kael 9 9 3 0 0 0 0 7 0 2 1 0 1 0");
  CHECK(str("chat .. '|' .. popped .. '|' .. shown") == "cg.ask [PFCQ:1]|false|PSTF_CHARGEN|cg.asked");
  luaL_dostring(L, (kael + "chat = nil popped = nil asked = nil ASKREPLY = 'no_name' pstfCgCreate()").c_str());
  CHECK(str("pstfCg.msg .. '|' .. tostring(chat) .. '|' .. tostring(popped)") == "cg.no_name|nil|nil");
  luaL_dostring(L, (kael + "HOST = true\nREPLY = 'party_full'\npstfCgCreate()").c_str());
  CHECK(str("pstfCg.msg .. '|' .. tostring(popped)") == "cg.party_full|nil");
  CHECK(str("tostring(chat)") == "nil");
  luaL_dostring(L, "REPLY = '' LINE = '[PFCG:1]'\npstfCgCreate()");
  CHECK(str("chat") == "cg.announce [PFCG:1]|true");
  luaL_dostring(L, "chat = nil mpOnChatMessage('hi')");
  CHECK(str("got .. before .. tostring(chat)") == "hi1hinil");  // Passenger Co-Op's own use of the lines goes on
  // the host makes a guest's character or change and passes it on; a refused one is said on the host's screen
  luaL_dostring(L, "RLINE = '[PFCG:2]' RKIND = 'character' RNAME = 'Vesh' mpOnChatMessage('Ann: [PFCQ:..]')");
  CHECK(str("chat") == "cg.announce [PFCG:2]|true");
  luaL_dostring(L, "RLINE = '[PFCU:3]' RKIND = 'custom' mpOnChatMessage('Ann: [PFCV:..]')");
  CHECK(str("chat") == "cg.custom_announce [PFCU:3]|true");
  luaL_dostring(L, "chat = nil RLINE = '' RKIND = 'character' RWHY = 'party_full' mpOnChatMessage('Ann: [PFCQ:..]')");
  CHECK(str("tostring(chat) .. '|' .. shown") == "nil|cg.ask_failed cg.party_full");
  luaL_dostring(L, "RWHY = nil HOST = false mpOnChatMessage('x')");
  CHECK(str("got") == "x0");
  CHECK(str("sent") == "human_m 1 1 Kael 9 9 3 0 0 0 1 7 0 2 1 0 1 0");
  CHECK(str("popped .. pstfCgLeft() .. (pstfCgProblem())") == "PSTF_CHARGEN21points_left");
  lua_close(L);
}

TEST_CASE("chargen screens: Level Up opens as part of the making, on the new character's record screen") {
  std::string lua = PanelLua(ParseRaces(ReadRaces()), true) + ScreensLua();
  lua.erase(std::remove(lua.begin(), lua.end(), '`'), lua.end());
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  auto run = [&](const std::string& s) { CHECK_MSG(luaL_dostring(L, s.c_str()) == 0, s); lua_settop(L, 0); };
  auto str = [&](const std::string& expr) {
    if (luaL_dostring(L, ("return tostring(" + expr + ")").c_str()) != 0) return std::string("ERR ") + lua_tostring(L, -1);
    const std::string r = lua_tostring(L, -1);
    lua_settop(L, 0);
    return r;
  };
  run("function pstfTx(k, ...) return table.concat({k, ...}, ' ') end did = ''\n"
      "function Infinity_FetchString(n) return '' end function Infinity_PushMenu() end function Infinity_PopMenu() end\n"
      "function PSTF_CgLevel(open, why) answer = tostring(open) .. ' ' .. tostring(why) end\n"
      "worldScreen = {OnLeftPanelButtonClick = function(self, n) did = did .. 'panel' .. n .. ' ' active = characterScreen end}\n"
      "optionsScreen = {} active = optionsScreen e = {GetActiveEngine = function() return active end}\n"
      "characterScreen = {IsLevelUpButtonClickable = function() return canLevel end,\n"
      "  OnLevelUpButtonClick = function() did = did .. 'levelup' end}\n"
      "function Infinity_OnPortraitLClick(n) did = did .. 'portrait' .. n .. ' ' currentID = ids[n] end ids = {[2] = 77} currentID = 5");
  run(lua);
  run("pstfCgLevelStep(77, 2)");
  CHECK(str("did .. tostring(answer)") == "nil");  // another screen: it waits
  run("active = worldScreen pstfCgLevelStep(77, 2) pstfCgLevelStep(77, 2) canLevel = true pstfCgLevelStep(77, 2)");
  CHECK(str("did") == "panel4 portrait2 levelup" && str("answer") == "1 nil");
  run("did = '' answer = nil canLevel = false for i = 1, 3 do pstfCgLevelStep(77, 2) end");
  CHECK(str("tostring(answer)") == "nil");  // the sheet may need a moment
  run("pstfCgLevelStep(77, 2)");
  CHECK(str("answer") == "0 no Level Up on the record screen" && str("did") == "");
  run("answer = nil pstfCgLevelAuto = false active = worldScreen pstfCgLevelStep(77, 2)");
  CHECK(str("answer") == "0 " && str("did") == "");  // off for tests: nothing opens, nothing is said
  lua_close(L);
}

TEST_CASE("chargen screens: one step after the other, Back undoes, Done waits for a choice") {
  const auto all = ParseRaces(ReadRaces());
  std::vector<Race> heroes;
  for (const auto& r : all)
    if (HeroNamed(r.id) >= 0) heroes.push_back(r);
  CHECK(heroes.size() == 8);
  std::string lua = PanelLua(heroes, true) + ScreensLua();
  lua.erase(std::remove(lua.begin(), lua.end(), '`'), lua.end());
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  auto run = [&](const std::string& s) { CHECK_MSG(luaL_dostring(L, s.c_str()) == 0, s); lua_settop(L, 0); };
  auto str = [&](const std::string& expr) {
    if (luaL_dostring(L, ("return tostring(" + expr + ")").c_str()) != 0) return std::string("ERR ") + lua_tostring(L, -1);
    const std::string r = lua_tostring(L, -1);
    lua_settop(L, 0);
    return r;
  };
  run("function pstfTx(k, ...) return table.concat({k, ...}, ' ') end e = {IsMultiplayer = function() return false end} stack = {} said = '' waits = -1\n"
      "function Infinity_SetToken(k, v) token = token or {} token[k] = v end function Infinity_FetchString(n) return '[' .. n .. ']' end\n"
      "function Infinity_PushMenu(m) stack[#stack + 1] = m end\n"
      "function Infinity_PopMenu(m) for i = #stack, 1, -1 do if stack[i] == m then table.remove(stack, i) return end end error('not open: ' .. m) end\n"
      "function Infinity_FocusTextEdit() end function PSTF_CgVoice() end function PSTF_CgReceive() end function PSTF_CgWait(v) waits = v end\n"
      "function Infinity_DisplayString(t) said = t end function PSTF_CgCreate(...) sent = table.concat({...}, ' ') return REPLY or '', '' end");
  run(lua);
  const std::string at = "table.concat(stack, ',')";
  run("pstfCgOpen(true) pstfCgHubGo(2) pstfCgHubBack()");
  CHECK(str(at) == "PSTF_CHARGEN" && str("pstfCg.done") == "0");  // only the step whose turn it is
  run("pstfCgHubGo(1) pstfCgDone()");
  CHECK(str(at) == "PSTF_CHARGEN,PSTF_CG_LIST");  // nothing picked: Done does nothing
  CHECK(str("pstfCgRowLit(1)") == "0" && str("pstfCgListAbout()") == "[68777]");
  run("pstfCgRowPick(2) pstfCgBack()");
  CHECK(str("pstfCg.cls .. pstfCg.done .. tostring(pstfCg.picked['class'])") == "10nil");
  run("pstfCgHubGo(1) pstfCgRowPick(2) pstfCgDone() pstfCgHubGo(2) pstfCgRowPick(1)");
  CHECK(str("pstfCgRowOk(1)") == "false" && str("pstfCgMayDone()") == "false");  // no lawful thieves
  run("pstfCgRowPick(8) pstfCgDone() pstfCgHubGo(3)");
  CHECK(str("pstfCgPointName(2) .. pstfCgPointValue(2) .. pstfCgPoints()") == "cg.dex921");
  CHECK(str("pstfCgTotal() .. pstfCgPointsAbout()") == "54[18492]");
  run("pstfCgAt(5)");
  CHECK(str("pstfCgPointsAbout()") == "[18490]\n\ncg.minimum 9\ncg.maximum 18");
  CHECK(str("token.PRO_HESHE") == "");  // "he" is taken back after each text
  run("for i = 1, 9 do pstfCgMore(1) pstfCgMore(3) end for i = 1, 3 do pstfCgMore(4) end pstfCgMore(4)");
  CHECK(str("pstfCgPoints() .. tostring(pstfCgMayDone())") == "0true");
  run("pstfCgDone() pstfCgHubGo(4)");
  CHECK(str("tostring(pstfCgPipShown(1, 1)) .. tostring(pstfCgPipShown(3, 1)) .. tostring(pstfCgPipShown(3, 2)) .. tostring(pstfCgPointShown(6))") == "falsetruefalsefalse");
  run("pstfCgMore(3) pstfCgMore(5) pstfCgDone() pstfCgHubGo(5)");
  CHECK(str(at) == "PSTF_CHARGEN,PSTF_CG_LOOK" && str("pstfCgDoll()") == "IVPALF");
  run("pstfCgTurn(-1)");
  CHECK(str("pstfCgRace().id .. pstfCg.voice") == "warlock1");
  run("pstfCgTurn(1) pstfCgTurn(1) pstfCgDone()");
  CHECK(str(at) == "PSTF_CHARGEN,PSTF_CG_LIST" && str("pstfCgRace().id") == "assassin");
  run("pstfCgBack()");  // from the voice back to the look
  CHECK(str(at) == "PSTF_CHARGEN,PSTF_CG_LOOK" && str("pstfCgRace().id") == "assassin");
  run("pstfCgDone() pstfCgRowPick(7) pstfCgDone() pstfCgHubGo(6) pstfCgDone()");
  CHECK(str(at) == "PSTF_CHARGEN,PSTF_CG_NAME" && str("pstfCg.done") == "5");
  run("pstfCgName = 'Vesh' pstfCgDone()");
  CHECK(str("pstfCgReady()") == "true");
  // from the main menu: waits, and can still be changed; a full party keeps the character
  run("pstfCgAccept()");
  CHECK(str(at) == "" && str("waits .. pstfCgStartLine()") == "1cg.waiting Vesh" && str("sent") == "nil");
  run("pstfCgOpen(true)");
  CHECK(str("waits .. pstfCgStartLine()") == "0" && str("pstfCgReady()") == "true");
  run("pstfCgAccept() REPLY = 'party_full' pstfCgArrive()");
  CHECK(str("said") == "Vesh: cg.party_full" && str("pstfCgReady()") == "true");
  run("REPLY = '' pstfCgOpen() pstfCgAccept()");
  CHECK(str("sent") == "assassin 2 10 Vesh 9 0 9 3 0 0 0 8 0 0 1 0 1 7" && str(at) == "" && str("pstfCg.done") == "0");
  run("function Infinity_FetchString() return ' A: one.\\nB\\n\\226\\128\\148 c\\n\\226\\128\\148 d\\nMin: 9\\nMax: 18' end");
  CHECK(str("pstfCgRef(1)") == "A: one.\n\nB\n\xE2\x80\x94 c\n\xE2\x80\x94 d\n\nMin: 9\n\nMax: 18");
  // what Icewind Dale says about its own rules is replaced
  run("function Infinity_FetchString() return 'CLERIC: The Cleric prays\\195\\162\\226\\130\\172\\226\\128\\157. Evil Clerics too.\\nCLASS FEATURES:\\nMay Turn Undead.' end");
  CHECK(str("pstfCgAboutClass(4)") == "PRIEST: The Priest prays\xE2\x80\x94. Evil Priests too.\n\ncg.features\ncg.feat_priest\n\ncg.prime_requisite cg.wis");
  run("function Infinity_FetchString() return 'the same one up to five times. It varies; check the manual for more information).' end");
  CHECK(str("pstfCgFixed(pstfCgRef(1), 'skills')") == "the same one up to five times (twice at level 1). It varies).");
  lua_close(L);
}

TEST_CASE("chargen: names keep whole characters and fit the save") {
  CHECK(CleanName("  Kael \n") == "Kael" && CleanName(" \t ").empty());
  CHECK(CleanName(std::string(40, 'a')).size() == 31);
  CHECK(CleanName(std::string(30, 'a') + "\xC3\xA9") == std::string(30, 'a'));
}

TEST_CASE("chargen: every race, class, ability and problem has its text") {
  std::string inc;
  {
    std::ifstream f(PSTF_SOURCE_DIR "/src/core/text_en.inc", std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    inc = ss.str();
  }
  auto has = [&](const std::string& k) { return inc.find("PSTF_TEXT(cg, " + k + ",") != std::string::npos; };
  for (const auto& r : ParseRaces(ReadRaces())) CHECK_MSG(has("race_" + r.id), r.id);
  for (const char* k : {"str", "dex", "con", "int", "wis", "cha", "fighter", "thief", "mage", "priest", "points_left", "too_many", "prime",
                        "no_caster", "no_name", "party_full", "busy", "announce", "ask", "asked", "ask_failed", "fighter_only", "no_lawful",
                        "stars_left", "features", "feat_fighter", "feat_thief", "feat_mage", "feat_priest", "prime_requisite", "minimum", "maximum", "step_race", "step_class", "step_alignment", "step_abilities", "step_skills", "step_voice", "step_name",
                        "customize", "custom_as_is", "custom_ask", "custom_announce", "not_ours", "custom_failed", "level_up"})
    CHECK_MSG(has(k), k);
  for (const auto& s : kSkillFacts) CHECK_MSG(has(std::string("skill_") + s.key), s.key);
  for (const char* k : kAlignmentKeys) CHECK_MSG(has(std::string("align_") + k), k);
}

TEST_CASE("chargen: the creature file") {
  const auto rs = ParseRaces(ReadRaces());
  const int kBarb = HeroNamed("barbarian");
  const Race& barb = rs[17];
  CHECK(barb.id == "barbarian");
  auto u16 = [](const std::vector<uint8_t>& f, size_t o) { return f[o] | f[o + 1] << 8; };
  auto u32 = [](const std::vector<uint8_t>& f, size_t o) { return uint32_t(f[o] | f[o + 1] << 8 | f[o + 2] << 16) | uint32_t(f[o + 3]) << 24; };
  Build b;
  b.bought = {9, 9, 3, 0, 0, 0};
  const auto f = BuildCre(rs[4], b, kFaces[1], "PFCG_1", 0, true);  // tiefling woman, Annah's face
  CHECK(std::string(f.begin(), f.begin() + 8) == "CRE V1.0" && f.size() == kCreSize);
  CHECK(CreName(0) == "PFCGN00" && CreName(0x1C) == "PFCGN1C" && CreName(kCreFiles - 1) == "PFCGNFF");
  CHECK(u32(f, 0x08) == 0xFFFFFFFF && u32(f, 0x28) == 0xF053);
  CHECK(std::string(&f[0x34], &f[0x3A]) == "AMPANN" && std::string(&f[0x3C], &f[0x42]) == "WMPANN");
  CHECK(f[0x238] == 17 && f[0x23A] == 10 && f[0x23B] == 8 && f[0x23C] == 18 && f[0x23D] == 12 && f[0x23E] == 10);
  CHECK(f[0x272] == 64 && f[0x273] == 2 && f[0x275] == 2 && f[0x237] == 2);
  CHECK(u32(f, 0x2A4) == 0 && u32(f, 0x2B4) == 0 && u32(f, 0x2AC) == 17 && u32(f, 0x2C0) == 1);
  const size_t slots = u32(f, 0x2B8), items = u32(f, 0x2BC);
  CHECK(slots + 80 == f.size() && u16(f, slots + 18) == 0 && u16(f, slots) == 0xFFFF && u16(f, slots + 76) == 0);
  CHECK(std::string(&f[items], &f[items + 2]) == "AX");
  b.cls = Class::Mage;
  const auto m = BuildCre(rs[1], b, kFaces[0], std::string(60, 'n'));
  CHECK(m.size() == f.size() && u32(m, 0x2A4) == 1 && u32(m, 0x2B4) == 1);
  CHECK(std::string(&m[u32(m, 0x2B0)], &m[u32(m, 0x2B0)] + 7) == "SPWI107");
  CHECK(u16(m, u32(m, 0x2A8) + 7 * 16 + 2) == 1);  // one first level wizard slot
  CHECK(m[0x29F] == 0);                             // the script name stays ended
  CHECK(std::string(&m[0x34], &m[0x3A]) == "AMPNM1" && SheetFor("WMPNAM1") == "STPNOF" && SheetFor("WMPXYZ").empty());
}

TEST_CASE("chargen: the host's chat line brings the whole character, and a bad one is refused") {
  Announcement a, b;
  a.file = 0x1C, a.face = 2, a.script = 0x725F4B0, a.race = "tiefling_f", a.name = "Kae: [x] Moor";
  a.build.cls = Class::Mage;
  a.build.bought = {0, 3, 0, 9, 9, 0};
  a.build.align = 7;
  a.build.stars = {0, 0, 1, 0, 0};
  a.build.voice = 4;
  const std::string line = Announce(a);
  CHECK(line == "[PFCG:28:0725F4B0:tiefling_f:3:2:0,3,0,9,9,0:8001004:Kae: [x] Moor]");
  CHECK(ReadAnnouncement("^0xff00ff00The host is making a new character. " + line + "^-", 256, &b));
  CHECK(b.file == a.file && b.face == 2 && b.script == a.script && b.race == a.race && b.name == a.name);
  CHECK(b.build.cls == Class::Mage && b.build.bought == a.build.bought);
  CHECK(b.build.align == 7 && b.build.stars == a.build.stars);
  Announcement longest = a;
  longest.file = 255, longest.race = "yuanti_elite", longest.name = std::string(kNameBytes, 'n');
  CHECK(Announce(longest).size() < 120);  // a chat line holds 255 bytes
  for (const char* t : {"hello", "[PFCG:28:0725F4B0:tiefling_f:3:2:0,3,0,9,9,0:5001000:Kaelith", "[PFCG:256:0725F4B0:x:3:2:0,3,0,9,9,0:5001000:K]",
                        "[PFCG:-1:0725F4B0:x:3:2:0,3,0,9,9,0:5001000:K]", "[PFCG:1:0725F4B0:x:5:2:0,3,0,9,9,0:5001000:K]", "[PFCG:1:0725F4B0:x:0:2:0,3,0,9,9,0:5001000:K]",
                        "[PFCG:1:0725F4B0:x:3:17:0,3,0,9,9,0:5001000:K]", "[PFCG:1:0725F4B0:x:3:2:0,3,0,9,9:5001000:K]", "[PFCG:1:0725F4B0:x:3:2:0,3,0,9,9,0,0:5001000:K]",
                        "[PFCG:1:0725F4B0:x:3:2:0,3,0,9,9,99:5001000:K]", "[PFCG:1:ZZ:x:3:2:0,3,0,9,9,0:5001000:K]", "[PFCG:1:0725F4B0:x:3:2:0,3,0,9,9,0:5001000: ]", "[PFCG:1:0725F4B0:x:3:2:0,3,0,9,9,0:0001000:K]", "[PFCG:1:0725F4B0:x:3:2:0,3,0,9,9,0:5001:K]", "][PFCG:"})
    CHECK_MSG(!ReadAnnouncement(t, 256, &b), t);
}

TEST_CASE("chargen: the priest's line, and the panel has no face to pick") {
  Announcement a, b;
  a.race = "paladin", a.name = "Tessel", a.face = 14;
  a.build.cls = Class::Priest;
  a.build.stars = {0, 0, 0, 1, 1};
  CHECK(ReadAnnouncement(Announce(a), 256, &b) && b.build.cls == Class::Priest && b.build.stars == a.build.stars);
  const std::string m = PanelMenu(ParseRaces(ReadRaces()));
  CHECK(m.find("pstfCg_face") == std::string::npos && m.find("cg.face") == std::string::npos);
}

TEST_CASE("chargen: UI.MENU edits") {
  const auto e = EditMenu("menu\n{\n\tname \"ESC_MENU\"\n\tbutton\n\t{\n\t}\n}\nmenu\n{\n\tname \"CHARACTER\"\n\tlabel\n\t{\n\t\tmosaic lua "
                          "\"characters[currentID].pstPortrait\"\n\t}\n}\n");
  CHECK(e.button && e.sheet);
  CHECK(e.text.find("PSTF_CHARGEN_BUTTON") < e.text.find("\"CHARACTER\""));
  CHECK(e.text.find("PSTF_CgSheet(currentID, characters[currentID].pstPortrait)") != std::string::npos);
  CHECK(!EditMenu("menu\n{\n}\n").button);
  const auto s = EditMenu("menu\r\n{\r\n\tname 'START_MAIN'\r\n\tlabel\r\n\t{\r\n\t}\r\n}\r\nmenu\r\n{\r\n\tname 'NEXT'\r\n}\r\n");
  CHECK(!s.button && s.text.find("PSTF_CHARGEN") == std::string::npos);  // no button on the main menu
}

TEST_CASE("chargen: a hero's sets go by weapon, and RESDATA.INI gets one section each") {
  const int kBarb = HeroNamed("barbarian");
  CHECK(kBarb >= 0 && BodyFor(kBarb, "") == 0x200 && BodyFor(kBarb, "AX") == 0x201 && BodyFor(kBarb, "WH") == 0x204 && BodyFor(kBarb, "CB") == 0x200);
  CHECK(BodyLetters(0x200) == "BLF" && BodyLetters(0x207) == "BCC" && BodyLetters(0x20E) == "BPH");
  CHECK(BodyOf(0xF200) == 0x200 && BodyOf(0xE240) == -1 && BodyOf(0x200) == -1);
  CHECK(HeroOf(0x20E) == kBarb && HeroOf(0x20F) == -1 && HeroOf(0x1FF) == -1 && HeroOf(-1) == -1);
  std::set<std::string> sets;  // no two heroes share a set, a number or a letter; races.tsv has the same numbers and first BAM
  const auto rs = ParseRaces(ReadRaces());
  for (int h = 0; h < kHeroCount; ++h) {
    const auto r = std::find_if(rs.begin(), rs.end(), [&](const Race& x) { return x.id == kHeroes[h].id; });
    CHECK_MSG(r != rs.end() && static_cast<int>(r->anim) == 0xF000 + kHeroes[h].first && r->needs == "DWLK" + BodyLetters(kHeroes[h].first) + "B", kHeroes[h].id);
    CHECK_MSG(std::string(kFaces[FaceOfHero(h) - 1].sheet) == BodyLetters(kHeroes[h].first), kHeroes[h].id);
    for (int i = 0; i < kBodies; ++i) {
      CHECK(HeroOf(kHeroes[h].first + i) == h);
      sets.insert(BodyLetters(kHeroes[h].first + i));
    }
  }
  CHECK(sets.size() == 120 && FaceOfHero(kHeroCount - 1) == kFaceCount);
  const std::string t = WithBodies("[47]\r\nwalk=x");
  CHECK(t.rfind("[47]\r\nwalk=x\r\n[768]\r\nwalk=dwlkalf\r\n", 0) == 0);
  int n = 0;
  for (size_t p = 0; (p = t.find("armor=", p)) != std::string::npos; ++p) ++n;
  CHECK(n == 120 && t.find("[526]") != std::string::npos && t.find("walk=dwlkbph\r\n") != std::string::npos);
  CHECK(BodyIniName(0x200) == "F200.INI" && BodyIniName(0x20E) == "F20E.INI");
  const std::string fists = BodyIni(0x200), hammer = BodyIni(0x20E);
  CHECK(fists.find("animation_type=F000") != std::string::npos && fists.find("walk=dwlkblf\r\n") != std::string::npos);
  CHECK(fists.find("weapon_clown_range") == std::string::npos && hammer.find("weapon_clown_range=0") != std::string::npos);
  CHECK(fists.find("hitsound") == std::string::npos);  // no Nameless One's cries
  CHECK(CrySlot(7, 4) == 18 && CrySlot(4, 4) == -1 && CrySlot(4, 5) == 19 && CrySlot(4, 7) == -1);
  CHECK(fists.find("at1frame=5\r\n") != std::string::npos && fists.find("at2frame=5\r\n") != std::string::npos);  // as [47]..[51]
  // plate and hammer without sprites of their own: the leather body with the hammer; its RESDATA section stays plate's
  const std::string bare = BodyIni(0x20E, false);
  CHECK(bare.find("run=drunblh\r\n") != std::string::npos && bare.find("blp") == std::string::npos && bare.find("drunbph") == std::string::npos);
  CHECK(bare.find("at1sound=swi_08b\r\n") != std::string::npos);
  CHECK(BodyIni(0x203, false) == BodyIni(0x203) && BodyIni(0x20D, false) == BodyIni(0x203));
  CHECK(BodyIniName(0x36E) == "F36E.INI" && BodyIni(0x36E).find("run=drunwph\r\n") != std::string::npos);
  CHECK(hammer.find("spell2=dsp2bph\r\n") != std::string::npos && hammer.find("at1sound=swi_08b\r\n") != std::string::npos);
}

TEST_CASE("chargen: everyone without a race of their own is human") {
  CHECK(WithHumans("2DA V1.0\r\n0\r\n\t\t\tRACE\r\nNAMELESS\t19746\r\nANNAH\t\t21489\r\n") ==
        "2DA V1.0\r\n19746\r\n\t\t\tRACE\r\nNAMELESS\t19746\r\nANNAH\t\t21489\r\n");
  CHECK(WithHumans("2DA V1.0\r\n0\r\n\tRACE\r\nANNAH\t21489\r\n").empty() && WithHumans("").empty());
}

TEST_CASE("chargen: the Barbarian's creature file") {
  const auto rs = ParseRaces(ReadRaces());
  const int kBarb = HeroNamed("barbarian");
  const Race& barb = rs[17];
  CHECK(barb.id == "barbarian");
  auto u16 = [](const std::vector<uint8_t>& f, size_t o) { return f[o] | f[o + 1] << 8; };
  auto u32 = [&](const std::vector<uint8_t>& f, size_t o) { return uint32_t(u16(f, o)) | uint32_t(u16(f, o + 2)) << 16; };
  Build b;
  b.bought = {9, 3, 9, 0, 0, 0};
  b.stars = {0, 1, 0, 2, 1};
  b.align = 7;
  const auto f = BuildCre(barb, b, kFaces[FaceOfHero(kBarb) - 1], "PFCG_1", 0, true);
  CHECK(f.size() == kCreSize && u32(f, 0x28) == 0xF200 && f[0x27B] == 0x32);
  const size_t slots = u32(f, 0x2B8), items = u32(f, 0x2BC), fx = u32(f, 0x2C4);
  auto item = [&](int slot) {
    const int i = u16(f, slots + 2 * slot);
    return i == 0xFFFF ? std::string() : std::string(reinterpret_cast<const char*>(&f[items + 20 * i]));
  };
  CHECK(item(1).empty() && item(9) == "HAMMER" && item(10) == "AX" && item(11) == "KNIFE" && item(12) == "CLUB");
  CHECK(item(21).empty() && u32(f, 0x2C0) == 4);
  CHECK(u32(f, 0x2C8) == 3 && u32(f, fx + 8) == 233 && u32(f, fx + 0x14) == 1 && u32(f, fx + 0x18) == 92);
  CHECK(u32(f, fx + 264 + 0x14) == 2 && u32(f, fx + 264 + 0x18) == 97);
  CHECK(u32(f, 0xA4 + 4 * 26) == 0xFFFFFFFF);
  b.voice = 4;
  const auto spoken = BuildCre(barb, b, kFaces[FaceOfHero(kBarb) - 1], "PFCG_1");
  CHECK(u32(spoken, 0xA4 + 4 * 26) == 0x00F5C100 + 326 && u32(spoken, 0xA4 + 4 * 82) == 0x00F5C100 + 382);
  CHECK(u32(spoken, 0xA4 + 4 * 9) == 0xFFFFFFFF && spoken.size() == f.size());
  b.stars = {2, 1, 1, 0, 0};  // fists first: nothing in hand, all four weapons with him
  const auto g = BuildCre(barb, b, kFaces[FaceOfHero(kBarb) - 1], "PFCG_1", 0, true);
  const size_t gs = u32(g, 0x2B8);
  CHECK(u16(g, gs + 18) == 0xFFFF && u32(g, 0x2C0) == 4);
  // as a player gets it ([dev] starting_gear=0): no item, in any slot, for a hero or another body
  for (const Race& r : {barb, rs[0]}) {
    const auto bare = BuildCre(r, b, kFaces[0], "PFCG_1");
    CHECK(bare.size() == f.size() && u32(bare, 0x2C0) == 0);
    for (int i = 0; i < 38; ++i) CHECK(u16(bare, u32(bare, 0x2B8) + 2 * i) == 0xFFFF);
  }
}

TEST_CASE("chargen: a hero as a thief, a mage and a priest") {
  const Race barb = ParseRaces(ReadRaces())[17];
  auto u16 = [](const std::vector<uint8_t>& f, size_t o) { return f[o] | f[o + 1] << 8; };
  auto u32 = [&](const std::vector<uint8_t>& f, size_t o) { return uint32_t(u16(f, o)) | uint32_t(u16(f, o + 2)) << 16; };
  auto text = [](const std::vector<uint8_t>& f, size_t o) { return std::string(reinterpret_cast<const char*>(&f[o]), strnlen(reinterpret_cast<const char*>(&f[o]), 8)); };
  // every slot's item, "slot:ITM "
  auto items = [&](const std::vector<uint8_t>& f) {
    std::string s;
    for (int i = 0; i < 38; ++i)
      if (const int n = u16(f, u32(f, 0x2B8) + 2 * i); n != 0xFFFF) s += std::to_string(i) + ":" + text(f, u32(f, 0x2BC) + 20 * n) + " ";
    return s;
  };
  auto make = [&](Class c, std::array<int, 6> bought) {
    Build b;
    b.cls = c;
    b.bought = bought;
    FillStars(&b);
    CHECK(Problem(b, barb).empty());
    return BuildCre(barb, b, kFaces[10], "PFCG_1", 0, true);
  };
  const auto thief = make(Class::Thief, {3, 9, 9, 0, 0, 0}), mage = make(Class::Mage, {0, 9, 3, 9, 0, 0});
  CHECK(items(thief) == "9:KNIFE 10:CLUB " && thief[0x273] == 4 && thief[0x24] == 6);
  CHECK(items(mage) == "9:KNIFE " && mage[0x273] == 1 && mage[0x24] == 4);
  const auto priest = make(Class::Priest, {3, 0, 9, 0, 9, 0});  // wisdom 18: one spell and two more
  CHECK(items(priest) == "9:HAMMER 10:CLUB ");
  CHECK(priest.size() == kCreSize && priest[0x273] == 3 && priest[0x24] == 8);
  CHECK(priest[0x54] == 10 && priest[0x55] == 14 && priest[0x56] == 13 && priest[0x57] == 16 && priest[0x58] == 15);  // SAVEPRS.2DA
  CHECK(u32(priest, 0x2A4) == 6 && u32(priest, 0x2B4) == 3);
  for (int i = 0; i < 6; ++i) {
    const size_t o = u32(priest, 0x2A0) + 12 * i;
    CHECK(text(priest, o) == "SPPR10" + std::to_string(i + 1) && u16(priest, o + 8) == 0 && u16(priest, o + 10) == 0);
  }
  const size_t info = u32(priest, 0x2A8), mem = u32(priest, 0x2B0);
  CHECK(u16(priest, info + 2) == 1 && u16(priest, info + 4) == 3 && u32(priest, info + 12) == 3);
  CHECK(u16(priest, info + 7 * 16 + 2) == 0 && u32(priest, info + 16 + 8) == 3);  // no wizard slots
  CHECK(text(priest, mem) == "SPPR102" && text(priest, mem + 12) == "SPPR101" && u32(priest, mem + 24 + 8) == 1);
  CHECK(PriestBonus(9) == 0 && PriestBonus(13) == 1 && PriestBonus(14) == 2 && PriestBonus(18) == 2 && PriestBonus(19) == 3);
}

TEST_CASE("chargen: a new character carries the experience of level 3") {
  int found = -1;
  const std::string table = "2DA V1.0\r\n0\r\n          1     2     3     4\r\nMAGE      0  2500  5000 10000\r\nFIGHTER   0  2000  4000  8000\r\n"
                            "CLERIC    0  1500  3100  6000\r\nTHIEF     0  1250  2600  5000\r\n";
  auto xp = XpForLevel(table, kStartLevel, &found);
  CHECK(kStartLevel == 3 && found == 4);
  CHECK(xp[0] == 4000 && xp[1] == 2600 && xp[2] == 5000 && xp[3] == 3100);  // fighter, thief, mage, priest (CLERIC there)
  xp = XpForLevel("2DA V1.0\n0\n 1 2 3\nMAGE 0 2500 x\nPRIEST 0 1500 2900\n", 3, &found);
  CHECK(found == 1 && xp[2] == kStartXpDefault[2] && xp[3] == 2900 && xp[0] == kStartXpDefault[0]);
  xp = XpForLevel("", 3, &found);
  CHECK(found == 0 && xp[0] == 4000 && xp[1] == 2500 && xp[2] == 5000 && xp[3] == 3000);
  CHECK(XpForLevel("2DA V1.0\n0\n 1 2\nMAGE 0 2500\n", 3, &found)[2] == 5000 && found == 0);  // no column 3
  const auto rs = ParseRaces(ReadRaces());
  Build b;
  b.bought = {9, 9, 3, 0, 0, 0};
  const auto f = BuildCre(rs[17], b, kFaces[FaceOfHero(HeroNamed("barbarian")) - 1], "PFCG_1", 4000);
  CHECK((f[0x18] | f[0x19] << 8 | f[0x1A] << 16 | f[0x1B] << 24) == 4000);
  CHECK(f[0x234] == 1);  // still a first level file: the engine's Level Up takes it to 3
  CHECK(BuildCre(rs[17], b, kFaces[0], "PFCG_1")[0x18] == 0);
}

TEST_CASE("chargen: the voice set a creature has, from its first voice slot") {
  for (int v = 1; v <= kVoiceCount; ++v) CHECK(VoiceOf(kVoiceText + (v - 1) * kSoundSlots + kVoiceSlots[0]) == v);
  CHECK(VoiceOf(0xFFFFFFFF) == 0 && VoiceOf(0) == 0 && VoiceOf(kVoiceText + kVoiceSlots[0] + 1) == 0 && VoiceOf(kVoiceText) == 0);
  CHECK(VoiceOf(kVoiceText + kVoiceCount * kSoundSlots + kVoiceSlots[0]) == 0);
}

TEST_CASE("chargen: a Customize change goes to the other players, and a bad line is refused") {
  Customization c, d;
  c.script = 0x725F4B0, c.race = "warlock", c.voice = 7;
  const std::string line = AnnounceCustom(c);
  CHECK(line == "[PFCU:0725F4B0:warlock:7]");
  CHECK(ReadCustom("^0xff00ff00The host changed a character. " + line + "^-", &d) && d.script == c.script && d.race == "warlock" && d.voice == 7);
  c.race = "", c.voice = 0;
  CHECK(ReadCustom(AnnounceCustom(c), &d) && d.race.empty() && d.voice == 0);
  for (const char* t : {"hello", "[PFCU:0725F4B0:warlock:7", "[PFCU:725F4B0:warlock:7]", "[PFCU:0725F4B0:warlock:a]", "[PFCU:0725F4B0:warlock:10]",
                        "[PFCU:0725F4B0:Warlock:1]", "[PFCU:0725F4B0:war:lock:1]", "[PFCU:0725F4ZZ:warlock:1]", "[PFCU:0725F4B0:warlock]", "][PFCU:"})
    CHECK_MSG(!ReadCustom(t, &d), t);
}

namespace {
// The record screen as PST:EE's UI.MENU lays it out, cut down: the sheet picture, a Biography button, and the Biography window.
const char* kRecord =
    "`\nfunction x() return 'it''s' end -- a Lua part { with braces\n`\n"
    "menu\n{\n\tname 'CHARACTER'\n\tlabel\n\t{\n\t\tmosaic lua \"characters[currentID].pstPortrait\"\n\t}\n"
    "\tbutton\n\t{\n\t\tarea 600 640 140 40\n\t\tbam GUIBUTMT\n\t\ttext \"BIOGRAPHY_BUTTON\"\n\t\ttext style \"button\"\n"
    "\t\taction\n\t\t\"\n\t\t\tInfinity_PushMenu('CHARACTER_BIOGRAPHY') -- {\n\t\t\"\n\t}\n"
    "\tbutton\n\t{\n\t\tenabled \"characters[currentID].canLevelUp\"\n\t\ttext \"LEVEL_UP_BUTTON\"\n\t\taction \"characterScreen:OnLevelUpButtonClick()\"\n\t}\n}\n"
    "menu\n{\n\tname 'CHARACTER_BIOGRAPHY'\n\tbutton\n\t{\n\t\ttext \"DONE_BUTTON\"\n\t\taction \"Infinity_PopMenu('CHARACTER_BIOGRAPHY')\"\n\t}\n}\n";
}  // namespace

TEST_CASE("chargen: the record screen's Biography button becomes Customize for our characters only") {
  std::string why;
  const auto e = EditMenu(kRecord, &why);
  CHECK(e.customize && e.sheet && why.empty());
  const std::string& t = e.text;
  const size_t bio = t.find("BIOGRAPHY_BUTTON"), ours = t.find("PSTF_CG_CUSTOMIZE");
  CHECK(bio != std::string::npos && ours != std::string::npos && bio < ours && ours < t.find("LEVEL_UP_BUTTON"));
  // the Biography button is kept for everyone else; the copy has its place and art, our text and action
  CHECK(t.find("enabled \"not pstfCgCustomizable()\"") < bio);
  const std::string copy = t.substr(t.rfind("button", ours), t.find("\n\t}", ours) - t.rfind("button", ours));
  CHECK(copy.find("area 600 640 140 40") != std::string::npos && copy.find("bam GUIBUTMT") != std::string::npos);
  CHECK(copy.find("text lua \"pstfTx('cg.customize')\"") != std::string::npos && copy.find("text style \"button\"") != std::string::npos);
  CHECK(copy.find("\"pstfCgCustomOpen()\"") != std::string::npos && copy.find("CHARACTER_BIOGRAPHY") == std::string::npos);
  CHECK(copy.find("enabled \"pstfCgCustomizable()\"") != std::string::npos);
  CHECK(t.find("DONE_BUTTON") != std::string::npos && t.find("pstfCgCustomizable", t.find("name 'CHARACTER_BIOGRAPHY'")) == std::string::npos);
  // an enabled line of its own is kept, with ours after it
  std::string with_on = kRecord;
  with_on.replace(with_on.find("\t\tarea 600"), 0, "\t\tenabled \"not e:IsMultiplayer()\"\n");
  const auto w = EditMenu(with_on);
  CHECK(w.customize && w.text.find("enabled \"(not e:IsMultiplayer()) and not pstfCgCustomizable()\"") != std::string::npos);
  CHECK(w.text.find("enabled \"(not e:IsMultiplayer()) and pstfCgCustomizable()\"") != std::string::npos);
  // a record screen with no such button, or with two, is left alone and says why
  std::string none = kRecord;
  none.replace(none.find("BIOGRAPHY_BUTTON"), 16, "NOTES_BUTTON");
  none.replace(none.find("Infinity_PushMenu('CHARACTER_BIOGRAPHY')"), 40, "Infinity_PushMenu('NOTES')");
  const auto n = EditMenu(none, &why);
  CHECK(!n.customize && why == "no Biography button" && n.text.find("PSTF_CG_CUSTOMIZE") == std::string::npos);
  std::string two = kRecord;
  two.replace(two.find("LEVEL_UP_BUTTON"), 15, "BIOGRAPHY_TOO");
  CHECK(!EditMenu(two, &why).customize && why == "2 Biography buttons");
  // elsewhere than the sheet's menu: the button that opens the Biography window
  std::string apart = kRecord;
  apart.replace(apart.find("BIOGRAPHY_BUTTON"), 16, "STORY_BUTTON");
  const std::string sheet = "characters[currentID].pstPortrait";
  apart.replace(apart.find(sheet), sheet.size(), "nothing");
  const auto a = EditMenu(apart, &why);
  CHECK(a.customize && a.text.find("STORY_BUTTON") < a.text.find("PSTF_CG_CUSTOMIZE"));
}

TEST_CASE("chargen: no None voice set, and the Customize screen changes only the look and the voice") {
  const auto all = ParseRaces(ReadRaces());
  std::vector<Race> heroes;
  for (const auto& r : all)
    if (HeroNamed(r.id) >= 0) heroes.push_back(r);
  std::string lua = PanelLua(heroes, true) + ScreensLua();
  lua.erase(std::remove(lua.begin(), lua.end(), '`'), lua.end());
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  auto run = [&](const std::string& s) { CHECK_MSG(luaL_dostring(L, s.c_str()) == 0, s); lua_settop(L, 0); };
  auto str = [&](const std::string& expr) {
    if (luaL_dostring(L, ("return tostring(" + expr + ")").c_str()) != 0) return std::string("ERR ") + lua_tostring(L, -1);
    const std::string r = lua_tostring(L, -1);
    lua_settop(L, 0);
    return r;
  };
  run("function pstfTx(k, ...) return table.concat({k, ...}, ' ') end e = {IsMultiplayer = function() return MP end, IsHosting = function() return HOST end}\n"
      "stack = {} played = '' function Infinity_PushMenu(m) stack[#stack + 1] = m end\n"
      "function Infinity_PopMenu(m) for i = #stack, 1, -1 do if stack[i] == m then table.remove(stack, i) return end end error('not open: ' .. m) end\n"
      "function Infinity_SetToken() end function Infinity_FetchString(n) return '[' .. n .. ']' end function Infinity_FocusTextEdit() end\n"
      "function PSTF_CgVoice(v) played = played .. v end function PSTF_CgReceive() end function PSTF_CgWait() end\n"
      "function Infinity_SendChatMessage(t) chat = t end\n"
      "function PSTF_CgOurs(id) if id == 7 then return 1, 'barbarian', 2 elseif id == 8 then return 1, '', 0 end return 0, '', 0 end\n"
      "function PSTF_CgCustomize(...) sent = table.concat({...}, ' ') return REPLY or '', '[PFCU:x]' end\n"
      "function PSTF_CgCustomAsk(...) asked = table.concat({...}, ' ') return ASKREPLY or '', '[PFCV:x]' end");
  run(lua);
  // the voice step lists the nine voice sets and nothing else
  run("pstfCg.screen = 'voice'");
  CHECK(str("pstfCgListCount()") == "9" && str("pstfCgRowShown(10)") == "false" && str("pstfCgRowOk(10)") == "false" && str("pstfCgRowOk(9)") == "true");
  CHECK(str("pstfCgRowText(1) .. '|' .. pstfCgRowText(6)") == "cg.voice_male 1|cg.voice_female 1");
  CHECK(str("pstfCgVoiceOk(0) or pstfCgVoiceOk(pstfCgNoVoice)") == "false");
  // the record screen: only our characters have the button
  run("currentID = 3");
  CHECK(str("pstfCgCustomizable()") == "false");
  run("pstfCgCustomOpen()");
  CHECK(str("#stack") == "0");
  run("currentID = 7 pstfCgCustomOpen()");
  CHECK(str("table.concat(stack, ',')") == "PSTF_CG_CUSTOM" && str("pstfCuLook().id .. pstfCu.voice .. pstfCuDoll()") == "barbarian2IVPBLF");
  CHECK(str("pstfCuRowLit(2) .. pstfCuRowLit(3) .. tostring(pstfCuRowShown(10))") == "10false");
  run("pstfCuDone()");  // nothing changed: just closes
  CHECK(str("#stack .. tostring(sent)") == "0nil");
  run("played = '' pstfCgCustomOpen() pstfCuTurn(1) pstfCuVoice(6)");
  CHECK(str("pstfCuLook().id .. pstfCuLookName() .. played") == "druidcg.race_druid6");
  run("pstfCuDone()");
  CHECK(str("sent") == "7 druid 6" && str("#stack .. tostring(chat)") == "0nil");  // single player: no chat line
  run("pstfCgCustomOpen() pstfCuVoice(4) sent = nil pstfCuDone()");
  CHECK(str("sent") == "7  4");  // the voice alone: the look stays as it is
  run("pstfCgCustomOpen() pstfCuTurn(-1) pstfCuTurn(-1) pstfCuClose()");  // Back changes nothing
  CHECK(str("#stack") == "0");
  // a body the screen does not offer stays as it is until an arrow is pressed
  run("currentID = 8 pstfCgCustomOpen()");
  CHECK(str("pstfCu.race .. pstfCuDoll() .. pstfCuLookName()") == "0cg.custom_as_is");
  run("sent = nil pstfCuVoice(1) pstfCuDone()");
  CHECK(str("sent") == "8  1");
  run("pstfCgCustomOpen() pstfCuTurn(-1)");
  CHECK(str("pstfCuLook().id") == "warlock");
  // a refused change keeps the screen open with the reason; multiplayer: the host tells the others, a guest can't change it
  run("REPLY = 'custom_failed' pstfCuDone()");
  CHECK(str("pstfCu.msg .. #stack") == "cg.custom_failed1");
  run("REPLY = nil MP = true sent = nil pstfCuDone()");  // a guest: the host's game makes it
  CHECK(str("asked .. '|' .. chat .. '|' .. #stack .. tostring(sent)") == "8 warlock 0|cg.custom_ask [PFCV:x]|0nil");
  run("pstfCgCustomOpen() pstfCuTurn(1) ASKREPLY = 'custom_failed' pstfCuDone()");
  CHECK(str("pstfCu.msg .. #stack") == "cg.custom_failed1");
  run("ASKREPLY = nil HOST = true pstfCuDone()");
  CHECK(str("chat") == "cg.custom_announce [PFCU:x]" && str("#stack") == "0");
  lua_close(L);
}

TEST_CASE("chargen: the Customize screen is in the panel and its Lua compiles") {
  const std::string m = PanelMenu(ParseRaces(ReadRaces()), true);
  CHECK(m.find("name 'PSTF_CG_CUSTOM'") != std::string::npos && m.find("pstfCu_row_9") != std::string::npos && m.find("pstfCu_row_10") == std::string::npos);
  CHECK(m.find("pstfCg_row_10") == std::string::npos);  // no tenth row for "None"
}

TEST_CASE("chargen: a guest's character and change go to the host, who announces them") {
  Announcement a, b;
  a.file = 9, a.script = 0x1234, a.face = 11, a.race = "barbarian", a.name = "Bul-Kathos";
  a.build.bought = {9, 3, 9, 0, 0, 0};
  a.build.align = 7, a.build.stars = {0, 2, 0, 2, 0}, a.build.voice = 4;
  const std::string ask = Ask(a);
  CHECK(ask == "[PFCQ:0:00000000:barbarian:1:11:9,3,9,0,0,0:8020204:Bul-Kathos]");
  CHECK(ReadAsk("Ann: I made a new character: Bul-Kathos. " + ask, &b) && b.file == 0 && b.script == 0 && b.race == "barbarian" && b.face == 11);
  CHECK(b.name == "Bul-Kathos" && b.build.bought == a.build.bought && b.build.stars == a.build.stars && b.build.voice == 4 && b.build.align == 7);
  CHECK(!ReadAsk(Announce(a), &b) && !ReadAsk("[PFCQ:3:00000000:barbarian:1:11:9,3,9,0,0,0:8020204:B]", &b));  // the host picks the file
  CHECK(!ReadAnnouncement(ask, 256, &b));  // an ask is never taken for an announcement
  Customization c, d;
  c.script = 0x725F4B0, c.race = "warlock", c.voice = 7;
  const std::string line = AnnounceCustom(c, kCustomAskMark);
  CHECK(line == "[PFCV:0725F4B0:warlock:7]" && ReadCustom("Ann: " + line, &d, kCustomAskMark) && d.race == "warlock" && d.voice == 7);
  CHECK(!ReadCustom(line, &d) && !ReadCustom(AnnounceCustom(c), &d, kCustomAskMark));  // a guest's ask is not the host's change
}
