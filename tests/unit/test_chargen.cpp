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
#include "modules/chargen/chargen_cre.h"
#include "modules/chargen/chargen_rules.h"
#include "modules/chargen/chargen_screens.h"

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
  CHECK(Problem(b, r) == "spells_left");  // a mage picks spells too
  FillSpells(&b, r);
  CHECK(Problem(b, r).empty());
  r.casts = false;
  CHECK(Problem(b, r) == "no_caster");
  b.cls = Class::Priest;
  CHECK(Problem(b, r) == "no_caster");
  r.casts = true;
  b.stars = {0, 0, 0, 1, 1};
  CHECK(Problem(b, r) == "too_many");  // a mage's spells
  FillSpells(&b, r);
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

TEST_CASE("chargen: abilities are a roll of 75 or more, 3 to 18 each, moved about as the player likes") {
  Build b;
  Race r;
  FillStars(&b);
  CHECK(Total(b) == 54 && Problem(b, r) == "points_left");  // nothing rolled
  b.bought = {9, 9, 3, 0, 0, 0};
  CHECK(Total(b) == 75 && Problem(b, r).empty());
  b.bought = {9, 9, 9, 0, 0, -6};  // a dump stat pays for another
  CHECK(Total(b) == 75 && Problem(b, r).empty());
  b.bought[kCha] = -7;
  CHECK(Problem(b, r) == "too_many");
  b.bought = {10, 9, 9, 0, 0, 0};
  CHECK(Problem(b, r) == "too_many");
  b.bought = {9, 9, 9, 9, 9, 9};  // a lucky one
  CHECK(Problem(b, r).empty());
  b.extra = 101;
  CHECK(Problem(b, r) == "too_many");
}

TEST_CASE("chargen: only a fighter's strength of exactly 18 has the roll's 18/xx") {
  Build b;
  Race r;
  b.bought = {9, 9, 3, 0, 0, 0}, b.extra = 57;
  CHECK(StrengthExtra(b, r) == 57 && BuildCre(r, b, kFaces[0], "x")[0x239] == 57);
  r.adj[kStr] = -1;
  CHECK(StrengthExtra(b, r) == 0 && BuildCre(r, b, kFaces[0], "x")[0x239] == 0);
  r.adj[kStr] = 0, b.cls = Class::Thief;
  CHECK(StrengthExtra(b, r) == 0);
}

TEST_CASE("chargen: the dice: three each, again until 75 and the class's main ability at 9, then 1 to 100 for 18/xx") {
  uint32_t seed = 1;
  auto die = [&](int n) { return static_cast<int>((seed = seed * 1103515245u + 12345u) / 65536 % static_cast<uint32_t>(n)) + 1; };
  int high = 0, least = 100, most = 0;
  bool differ = false;
  for (int i = 0; i < 2000; ++i) {
    const Class c = static_cast<Class>(i % kClasses);
    const Rolled r = RollAbilities(c, die);
    int total = 0;
    for (int v : r.score) {
      CHECK(v >= 3 && v <= 18);
      total += v, high += v == 18, differ |= v != r.score[0];
    }
    CHECK(total >= 75 && r.score[Prime(c)] >= 9 && r.extra >= 1 && r.extra <= 100);
    least = (std::min)(least, r.extra), most = (std::max)(most, r.extra);
  }
  CHECK(high > 50 && differ && least <= 2 && most >= 99);
  const Rolled broken = RollAbilities(Class::Mage, [](int) { return 1; });  // never good enough: an end all the same
  CHECK(broken.score[kInt] == 12 && broken.score[kStr] == 13);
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


TEST_CASE("chargen panel: rules and races come from the C++ side, braces balance") {
  const std::string m = PanelMenu(ParseRaces(ReadRaces()));
  CHECK(m.find("base = 9, least = 75, low = 3, high = 18, prime = 9, min = 3, max = 25") != std::string::npos);
  CHECK(m.find("{ id = 'yuanti', casts = false, fighter = false, woman = false, face = 'WMPNAM1', voice = 1, faceNo = 1, doll = 'IVPNOF', adj = {0, 1, 0, 1, 0, -2} }") != std::string::npos);
  int depth = 0, ticks = 0;
  for (char c : m) {
    depth += c == '{' ? 1 : c == '}' ? -1 : 0;
    ticks += c == '`';
  }
  CHECK(depth == 0 && ticks == 2);
  CHECK(m.find("actionHold \"pstfCgHold(1, 6)\"") != std::string::npos && m.find("name 'PSTF_CHARGEN'") != std::string::npos);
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
                         "' ') return REPLY or '', LINE end\nfunction PSTF_CgSend(t) chat = t end\n"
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
  // another look brings its own face, picture and voice; a hero's art missing changes nobody else's face
  luaL_dostring(L, "pstfCgFresh() pstfCgPick('race', 16) pstfCg.stars = {0,2,0,0,0}");
  CHECK(str("pstfCgRace().id .. pstfCgRace().face .. pstfCgRace().faceNo .. pstfCgDoll()") == "amazonWMPAMZ9IVPALF");
  luaL_dostring(L, "pstfCg.voice = 7 pstfCgPick('race', 17)");
  CHECK(str("pstfCgRace().face .. pstfCg.voice .. pstfCgDoll()") == "WMPASN7IVPSLF");
  luaL_dostring(L, "pstfCgPick('race', 23)");
  CHECK(str("pstfCgRace().face .. pstfCg.voice .. pstfCgDoll()") == "WMPWRL5IVPWLF");
  luaL_dostring(L, "pstfCg.voice = pstfCgNoVoice pstfCgPick('race', 22)");
  CHECK(str("pstfCgRace().face .. pstfCg.voice") == "WMPSOR10");
  {
    std::string two = PanelLua({rs[19], rs[21]}, true);  // necromancer and sorceress only
    luaL_dostring(L, ("e = nil function PSTF_CgVoice() end " + two).c_str());
    CHECK(str("pstfCgRace().face .. pstfCgRace().faceNo .. pstfCg.voice") == "WMPNEC132");
    luaL_dostring(L, "pstfCgPick('race', 2)");
    CHECK(str("pstfCgRace().face .. pstfCgRace().faceNo .. pstfCg.voice") == "WMPSOR159");
    luaL_dostring(L, "e = {IsMultiplayer = function() return MP end, IsHosting = function() return HOST end}");
    luaL_dostring(L, lua.c_str());
  }
  const std::string kael = "pstfCgName = 'Kael' pstfCg.race = 2 pstfCg.cls = 1 pstfCg.bought = {9,9,3,0,0,0} pstfCg.stars = {0,2,1,1,1} pstfCg.align = 3\n";
  // a guest's game asks the host's for the character
  luaL_dostring(L, (kael + "MP = true\npstfCgCreate()").c_str());
  CHECK(str("tostring(sent) .. '|' .. asked") == "nil|human_m 1 1 Kael 9 9 3 0 0 0 0 3 0 2 1 1 1 0 0,0,0,0   0");
  CHECK(str("chat .. '|' .. popped .. '|' .. shown") == "[PFCQ:1]|PSTF_CHARGEN|cg.asked");
  luaL_dostring(L, (kael + "chat = nil popped = nil asked = nil ASKREPLY = 'no_name' pstfCgCreate()").c_str());
  CHECK(str("pstfCg.msg .. '|' .. tostring(chat) .. '|' .. tostring(popped)") == "cg.no_name|nil|nil");
  luaL_dostring(L, (kael + "HOST = true\nREPLY = 'party_full'\npstfCgCreate()").c_str());
  CHECK(str("pstfCg.msg .. '|' .. tostring(popped)") == "cg.party_full|nil");
  CHECK(str("tostring(chat)") == "nil");
  luaL_dostring(L, "REPLY = '' LINE = '[PFCG:1]'\npstfCgCreate()");
  CHECK(str("chat") == "[PFCG:1]");
  CHECK(str("sent") == "human_m 1 1 Kael 9 9 3 0 0 0 1 3 0 2 1 1 1 0 0,0,0,0   0");
  CHECK(str("popped .. pstfCgLeft() .. (pstfCgProblem())") == "PSTF_CHARGEN21points_left");
  lua_close(L);
}

TEST_CASE("chargen screens: a mage picks spells to know and to memorise, a priest to memorise, as the C++ rules count them") {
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
  // the game has every spell of the lists; its texts are their numbers in brackets
  std::string spells;
  int n = 100;
  for (const char* x : kWizardSpells) spells += std::string(x) + "," + std::to_string(SpellLevel(x)) + "," + std::to_string(n++) + ",-1,I" + x + ";";
  for (const char* x : kPriestSpells) spells += std::string(x) + "," + std::to_string(SpellLevel(x)) + "," + std::to_string(n++) + ",900,I" + x + ";";
  run("function pstfTx(k, ...) return table.concat({k, ...}, ' ') end e = {IsMultiplayer = function() return false end} stack = {}\n"
      "function Infinity_SetToken(k, v) token = token or {} token[k] = v end function Infinity_FetchString(n) return '[' .. n .. ']' end\n"
      "function getUiString(k) return k end function PSTF_CgRoll() rolls = (rolls or 0) + 1 return 18, 12, 14, 13, 11, 9, 57 end\n"
      "function Infinity_PushMenu(m) stack[#stack + 1] = m end\n"
      "function Infinity_PopMenu(m) for i = #stack, 1, -1 do if stack[i] == m then table.remove(stack, i) return end end error('not open: ' .. m) end\n"
      "function Infinity_FocusTextEdit() end function PSTF_CgVoice() end function PSTF_CgSpells() return '" + spells + "' end");
  run("function PSTF_CgFight() return FIGHT or 0 end");
  run(lua);
  const std::string at = "table.concat(stack, ',')";
  // a mage: the book, four of the first and two of the second level, a screen each; then two and one to memorise from it
  run("pstfCgOpen() pstfCg.cls = 3 pstfCg.done = 3 pstfCg.bought = {0, 9, 3, 9, 0, 0} pstfCgHubGo(4) pstfCgMore(3) pstfCgDone()");
  CHECK(str(at) == "PSTF_CHARGEN,PSTF_CG_SPELLS" && str("pstfCg.screen .. pstfCgSpellTitle()") == "known[69328]: Level_label 1");
  CHECK(str("pstfCgSpellTip(1) .. pstfCgSpellIcon(1) .. pstfCgSpellTip(17) .. tostring(pstfCgSpellAt(18))") == "[100]ISPWI101[116]nil");
  CHECK(str("pstfCgSpellAbout() .. pstfCgSpellsToPick() .. tostring(pstfCgMayDone())") == "[68774]4false");
  run("for i = 1, 5 do pstfCgSpellPick(i) end");  // the fifth does not fit
  CHECK(str("#pstfCg.known .. pstfCgSpellsToPick() .. pstfCgSpellLit(5) .. pstfCgSpellLit(1)") == "4001");
  run("pstfCgSpellPick(2) pstfCgSpellPick(6)");  // put one back, pick another
  CHECK(str("table.concat(pstfCg.known, ',')") == "SPWI101,SPWI103,SPWI104,SPWI107");
  CHECK(str("pstfCgSpellAbout()") == "[105]");  // a spell without a text shows its name
  run("pstfCgDone()");
  CHECK(str(at) == "PSTF_CHARGEN,PSTF_CG_SPELLS" && str("pstfCg.screen .. pstfCgSp.level .. pstfCgSpellsToPick()") == "known22");
  run("pstfCgSpellPick(1) pstfCgSpellPick(3) pstfCgDone()");  // on to memorise: only the known ones
  CHECK(str("pstfCgSpellTitle() .. pstfCgSpellTip(1) .. pstfCgSpellTip(4) .. tostring(pstfCgSpellAt(5))") == "[69425]: Level_label 1[100][105]nil");
  run("pstfCgSpellPick(2) pstfCgSpellPick(2)");  // a second click takes it out again
  CHECK(str("#pstfCg.mem .. pstfCgSpellsToPick() .. pstfCgSpellLit(2)") == "020");
  run("pstfCgSpellPick(2) pstfCgSpellPick(3) pstfCgSpellPick(1) pstfCgDone() pstfCgSpellPick(2)");
  CHECK(str("table.concat(pstfCg.mem, ',') .. pstfCgSp.level .. tostring(pstfCgMayDone())") == "SPWI103,SPWI104,SPWI2032true");
  run("pstfCgBack()");  // one screen back each time, with what was picked there
  CHECK(str("pstfCg.screen .. pstfCgSp.level .. #pstfCg.known .. #pstfCg.mem") == "memorise162");
  run("pstfCgBack()");
  CHECK(str("pstfCg.screen .. pstfCgSp.level .. #pstfCg.known") == "known26");
  run("pstfCgBack()");
  CHECK(str("pstfCg.screen .. pstfCgSp.level .. #pstfCg.known") == "known14");
  run("for i = 1, 7 do if pstfCgSpellLit(i) == 1 then pstfCgSpellPick(i) end end pstfCgSpellPick(1) pstfCgSpellAuto() pstfCgSpellAuto()");  // picks the rest: good ones first
  CHECK(str("table.concat(pstfCg.known, ',') .. tostring(pstfCgMayDone())") == "SPWI101,SPWI107,SPWI105,SPWI102true");
  run("for i = 1, 7 do if pstfCgSpellLit(i) == 1 then pstfCgSpellPick(i) end end for _, i in ipairs({1, 3, 4, 6}) do pstfCgSpellPick(i) end pstfCgDone()");
  CHECK(str("table.concat(pstfCg.known, ',')") == "SPWI101,SPWI103,SPWI104,SPWI107");
  run("pstfCgSpellPick(1) pstfCgSpellPick(3) pstfCgDone() pstfCgSpellPick(1) pstfCgSpellPick(2) pstfCgDone() pstfCgSpellPick(1) pstfCgDone()");
  CHECK(str(at) == "PSTF_CHARGEN" && str("pstfCg.done .. (pstfCgProblem())") == "4no_name");
  {  // the same as the C++ rules
    Build b;
    b.cls = Class::Mage, b.bought = {0, 9, 3, 9, 0, 0}, b.stars = {0, 0, 1, 0, 0};
    b.known = {"SPWI101", "SPWI103", "SPWI104", "SPWI107", "SPWI201", "SPWI203"};
    b.memorised = {"SPWI101", "SPWI103", "SPWI201"};
    CHECK(str("table.concat(pstfCg.known, ',') .. '|' .. table.concat(pstfCg.mem, ',')") ==
          "SPWI101,SPWI103,SPWI104,SPWI107,SPWI201,SPWI203|SPWI101,SPWI103,SPWI201");
    CHECK(Problem(b, heroes[0]).empty());
  }
  // a priest with wisdom 18: no book, 4 and 3 to memorise from every priest spell
  run("pstfCgFresh() pstfCgOpen() pstfCg.cls = 4 pstfCg.done = 3 pstfCg.bought = {3, 0, 9, 0, 9, 0} pstfCgHubGo(4) pstfCgMore(4) pstfCgMore(5) pstfCgDone()");
  CHECK(str("pstfCg.screen .. pstfCgSpellTitle() .. pstfCgSpellsToPick() .. pstfCgSpellTip(1) .. tostring(pstfCgSpellAt(7))") == "memorise[69426]: Level_label 14[133]nil");
  CHECK(str("pstfCgSpellAbout() .. token.number") == "[68868]4");
  run("for i = 1, 4 do pstfCgSpellPick(i) end pstfCgDone()");
  CHECK(str("pstfCgSp.level .. pstfCgSpellsToPick()") == "23");
  run("pstfCgSpellPick(3)");
  CHECK(str("pstfCgSpellAbout() .. pstfCgSpellsToPick()") == "[900]2");
  run("function Infinity_FetchString(n) return n == 68774 and '' or n == 68868 and ' Pick <number> now.\\nMore.' or '[' .. n .. ']' end pstfCgSp.about = nil");
  CHECK(str("pstfCgSpellAbout()") == "Pick 3 now.");
  CHECK(str("pstfCgPickForMe()") == "[69108]");
  run("pstfCg.screen = 'known'");
  CHECK(str("pstfCgSpellAbout()") == "cg.known_about 2");  // German and Korean have no such line
  run("pstfCg.screen = 'memorise' pstfCgBack()");
  run("pstfCgBack()");  // a priest goes back to the weapons
  CHECK(str("pstfCg.screen .. #pstfCg.mem") == "skills0");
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
      "function getUiString(k) return k end function PSTF_CgRoll() rolls = (rolls or 0) + 1 return 18, 12, 14, 13, 11, 9, 57 end\n"
      "function Infinity_PushMenu(m) stack[#stack + 1] = m end\n"
      "function Infinity_PopMenu(m) for i = #stack, 1, -1 do if stack[i] == m then table.remove(stack, i) return end end error('not open: ' .. m) end\n"
      "function Infinity_FocusTextEdit() end function PSTF_CgVoice() end function PSTF_CgWait(v) waits = v end\n"
      "function Infinity_DisplayString(t) said = t end function PSTF_CgCreate(...) sent = table.concat({...}, ' ') return REPLY or '', '' end");
  run("function PSTF_CgFight() return FIGHT or 0 end");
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
  CHECK(str("pstfCgPointName(2) .. pstfCgPointValue(2) .. pstfCgPoints()") == "cg.dex120");  // rolled as the screen opened
  CHECK(str("pstfCgTotal() .. pstfCgPointsAbout()") == "77[18492]");
  run("pstfCgAt(5)");
  CHECK(str("pstfCgPointsAbout()") == "[18490]\n\ncg.minimum 3\ncg.maximum 18");
  CHECK(str("token.PRO_HESHE") == "");  // "he" is taken back after each text
  CHECK(str("pstfCgPointValue(1) .. tostring(pstfCgMayMore(2)) .. tostring(pstfCgMayDone())") == "18falsetrue");  // a thief: no 18/xx
  run("for i = 1, 20 do pstfCgLess(2) pstfCgLess(6) end");
  CHECK(str("pstfCgPointValue(2) .. pstfCgPointValue(6) .. pstfCgPoints() .. tostring(pstfCgMayDone())") == "939false");  // its main ability stops at 9
  run("pstfCgStore() pstfCgReroll()");
  CHECK(str("rolls .. pstfCgPointValue(2) .. pstfCgPoints() .. pstfCgTotal()") == "212077");
  // plus held down (the engine calls once it has been down a while): one after the other; letting go adds none, a plain click adds one
  run("clock = 5000 oldClock = Infinity_GetClockTicks function Infinity_GetClockTicks() return clock end was = {pstfCgMore, pstfCgLess}");
  run("count = 0 function pstfCgMore(i) count = count + 1 end function pstfCgLess(i) count = count - 1 end");
  run("for i = 1, 35 do pstfCgHold(1, 2) clock = clock + 20 end");
  CHECK(str("count >= 8 and count <= 11") == "true");
  run("held = count pstfCgPress(1, 2)");
  CHECK(str("count - held") == "0");
  run("clock = clock + 30 pstfCgPress(1, 2)");
  CHECK(str("count - held") == "1");
  run("clock = clock + 30 pstfCgPress(-1, 2)");
  CHECK(str("count - held") == "0");
  run("pstfCgMore, pstfCgLess = was[1], was[2] Infinity_GetClockTicks = oldClock");
  run("pstfCgRecall() pstfCgMore(3) pstfCgRecall()");  // as stored, as often as wanted
  CHECK(str("pstfCgPointValue(2) .. pstfCgPointValue(3) .. pstfCgPoints()") == "9149");
  run("pstfCg.cls = 1");
  CHECK(str("pstfCgPointValue(1)") == "18/57");
  run("pstfCg.extra = 100");
  CHECK(str("pstfCgPointValue(1)") == "18/00");
  run("pstfCg.extra = 7 pstfCgLess(1)");
  CHECK(str("pstfCgPointValue(1)") == "17");
  run("pstfCgMore(1)");  // the same 18/xx again: it belongs to the roll
  CHECK(str("pstfCgPointValue(1)") == "18/07");
  run("pstfCg.cls = 2 pstfCg.extra = 57 for i = 1, 9 do pstfCgMore(2) end");
  CHECK(str("pstfCgPoints() .. tostring(pstfCgMayDone())") == "0true");
  run("pstfCgDone() pstfCgHubGo(4)");
  CHECK(str("tostring(pstfCgPipShown(1, 1)) .. tostring(pstfCgPipShown(3, 1)) .. tostring(pstfCgPipShown(3, 2)) .. tostring(pstfCgPointShown(6))") == "falsetruefalsefalse");
  run("pstfCgMore(3) pstfCgMore(5) pstfCgDone()");  // a thief's step goes on with the thieving points
  CHECK(str(at) == "PSTF_CHARGEN,PSTF_CG_POINTS" && str("pstfCg.screen .. pstfCgPointName(1) .. pstfCgPoints()") == "thiefcg.thief_locks40");
  CHECK(str("tostring(pstfCgMayDone()) .. tostring(pstfCgPointShown(5)) .. pstfCgPointValue(1)") == "falsefalse0");
  run("pstfCgMore(1) pstfCgBack()");  // back to the weapons, as they were spent
  CHECK(str(at) == "PSTF_CHARGEN,PSTF_CG_POINTS" && str("pstfCg.screen .. pstfCg.thief[1] .. pstfCg.stars[3] .. pstfCg.stars[5]") == "skills011");
  run("pstfCgDone() for i = 1, 8 do pstfCgMore(i % 4 + 1) end");
  CHECK(str("pstfCgPoints() .. tostring(pstfCgMayMore(1)) .. tostring(pstfCgMayDone())") == "0falsetrue");
  run("pstfCgDone()");
  CHECK(str(at) == "PSTF_CHARGEN" && str("pstfCg.done .. #pstfCg.keeps") == "40");
  // the appearance and the voice set on one screen, Customize's
  run("pstfCgHubGo(5)");
  CHECK(str(at) == "PSTF_CHARGEN,PSTF_CG_CUSTOM" && str("pstfCuDoll() .. pstfCuTitle()") == "IVPALFcg.step_race");
  run("pstfCuTurn(-1)");
  CHECK(str("pstfCuLook().id .. pstfCu.voice") == "warlock5");  // each look has its voice
  run("looks = '' for i = 1, 8 do looks = looks .. pstfCuLook().id .. pstfCu.voice .. ' ' pstfCuTurn(1) end");
  CHECK(str("looks") == "warlock5 amazon6 assassin7 barbarian1 druid3 necromancer2 paladin4 sorceress9 ");
  run("pstfCuTurn(1) pstfCuTurn(1) pstfCuVoice(7)");
  CHECK(str("pstfCuLook().id .. pstfCu.voice .. pstfCuRowLit(7)") == "assassin71");
  run("pstfCuClose()");  // Back: nothing kept
  CHECK(str(at) == "PSTF_CHARGEN" && str("pstfCgRace().id .. pstfCg.done") == "amazon4");
  run("pstfCgHubGo(5) pstfCuTurn(1) pstfCuVoice(7) pstfCuDone()");
  CHECK(str(at) == "PSTF_CHARGEN" && str("pstfCgRace().id .. pstfCg.voice .. pstfCg.done") == "assassin75");
  run("pstfCgHubGo(6) pstfCgDone()");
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
  // nobody new during a fight: the button does nothing and says why
  run("was = #stack FIGHT = 1 pstfCgOpen()");
  CHECK(str("#stack - was .. pstfCgButtonTip()") == "0cg.in_fight");
  run("FIGHT = 0");
  CHECK(str("pstfCgButtonTip()") == "cg.button");
  run("REPLY = '' pstfCgOpen() pstfCgAccept()");
  CHECK(str("sent") == "assassin 2 10 Vesh 9 9 5 4 2 -6 0 8 0 0 1 0 1 7 10,10,10,10   57" && str(at) == "" && str("pstfCg.done") == "0");
  run("function Infinity_FetchString() return ' A: one.\\nB\\n\\226\\128\\148 c\\n\\226\\128\\148 d\\nMin: 9\\nMax: 18' end");
  CHECK(str("pstfCgRef(1)") == "A: one.\n\nB\n\xE2\x80\x94 c\n\xE2\x80\x94 d\n\nMin: 9\n\nMax: 18");
  // a class and the intro are our own texts, in every language; an alignment is Torment's line without its name again
  CHECK(str("pstfCgAboutClass(4) .. pstfCgIntro()") == "cg.about_priestcg.intro");
  run("function Infinity_FetchString() return 'Lawful Good. \\n\\nLawful Good characters believe in order.' end");
  CHECK(str("pstfCgAboutAlign(1)") == "Lawful Good characters believe in order.");
  run("function Infinity_FetchString() return 'One paragraph only.' end");
  CHECK(str("pstfCgAboutAlign(1)") == "One paragraph only.");
  run("function Infinity_FetchString() return 'A first paragraph much longer than any alignment name could be.\\nAnd a second.' end");
  CHECK(str("pstfCgAboutAlign(1)") == "A first paragraph much longer than any alignment name could be.\n\nAnd a second.");
  run("function Infinity_FetchString(n) return 'slot' .. n end pstfCg.screen = 'skills' pstfCg.cls = 2");
  CHECK(str("pstfCgPointsAbout() .. token.DOTS2 .. '|' .. token.DOTS3") == "slot68886++ slot69260|");
  run("pstfCg.cls = 1");
  CHECK(str("pstfCgPointsAbout() .. token.DOTS3") == "slot68886+++ slot69261");
  run("pstfCg.screen = 'abilities' pstfCgAt(3)");
  CHECK(str("string.sub(pstfCgPointsAbout(), 1, 15)") == "cg.about_con\n\nc");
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
  CHECK(inc.find("PSTF_TEXT(cg, race_") == std::string::npos);  // the looks have no names on any screen (the user's rule)
  for (const char* k : {"str", "dex", "con", "int", "wis", "cha", "fighter", "thief", "mage", "priest", "points_left", "too_many", "prime",
                        "no_caster", "no_name", "party_full", "busy", "asked", "ask_failed", "fighter_only", "no_lawful",
                        "stars_left", "known_about", "minimum", "maximum", "step_race", "step_class", "step_alignment", "step_abilities", "step_skills", "step_voice", "step_name",
                        "customize", "in_fight", "not_ours", "custom_failed", "thief_left", "spells_left", "step_thief", "step_known", "step_memorise"})
    CHECK_MSG(has(k), k);
  for (const auto& s : kSkillFacts) CHECK_MSG(has(std::string("skill_") + s.key), s.key);
  for (const char* k : kThiefKeys) CHECK_MSG(has(std::string("thief_") + k), k);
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
  CHECK(f[0x234] == kStartLevel && f[0x52] == 18 && u16(f, 0x24) == 22 && f[0x54] == 13 && f[0x67] == 0);  // a third level fighter
  b.cls = Class::Mage;
  b.known = {"SPWI107", "SPWI111", "SPWI101", "SPWI102", "SPWI201", "SPWI211"};
  b.memorised = {"SPWI201", "SPWI107", "SPWI107"};  // written first level first
  const auto m = BuildCre(rs[1], b, kFaces[0], std::string(60, 'n'));
  CHECK(m.size() == f.size() && u32(m, 0x2A4) == 6 && u32(m, 0x2B4) == 3);
  const size_t known = u32(m, 0x2A0), info = u32(m, 0x2A8), mem = u32(m, 0x2B0);
  CHECK(std::string(&m[known + 12 * 4], &m[known + 12 * 4] + 7) == "SPWI201" && u16(m, known + 12 * 4 + 8) == 1 && u16(m, known + 12 * 4 + 10) == 1);
  CHECK(std::string(&m[mem], &m[mem] + 7) == "SPWI107" && std::string(&m[mem + 24], &m[mem + 24] + 7) == "SPWI201");
  CHECK(u16(m, info + 7 * 16 + 2) == 2 && u32(m, info + 7 * 16 + 8) == 0 && u32(m, info + 7 * 16 + 12) == 2);  // two first level wizard slots
  CHECK(u16(m, info + 8 * 16) == 1 && u16(m, info + 8 * 16 + 2) == 1 && u32(m, info + 8 * 16 + 8) == 2 && u32(m, info + 8 * 16 + 12) == 1);
  CHECK(m[0x52] == 20 && u16(m, 0x24) == 10);
  CHECK(m[0x29F] == 0);                             // the script name stays ended
  CHECK(std::string(&m[0x34], &m[0x3A]) == "AMPNM1" && SheetFor("WMPNAM1") == "STPNOF" && SheetFor("WMPXYZ").empty());
}

TEST_CASE("chargen: the host's chat line brings the whole character, and a bad one is refused") {
  Announcement a, b;
  a.file = 0x1C, a.face = 2, a.script = 0x725F4B0, a.race = "tiefling_f", a.name = "Kae: [x] Moor";
  a.build.cls = Class::Mage;
  a.build.bought = {0, 3, 0, 9, 9, 0};
  a.build.align = 5;
  a.build.stars = {0, 0, 1, 0, 0};
  a.build.voice = 4;
  a.build.known = {"SPWI107", "SPWI111", "SPWI101", "SPWI102", "SPWI201", "SPWI211"};
  a.build.memorised = {"SPWI107", "SPWI107", "SPWI201"};
  const std::string line = Announce(a);
  CHECK(line == "[PFCG:28:0725F4B0:tiefling_f:3:2:9,12,9,18,18,9,0:6001004:0,0,0,0/W107.W111.W101.W102.W201.W211/W107.W107.W201:Kae: [x] Moor]");
  CHECK(ReadAnnouncement("^0xff00ff00The host is making a new character. " + line + "^-", 256, &b));
  CHECK(b.file == a.file && b.face == 2 && b.script == a.script && b.race == a.race && b.name == a.name);
  CHECK(b.build.cls == Class::Mage && b.build.bought == a.build.bought && b.build.extra == 0);
  CHECK(b.build.align == 5 && b.build.stars == a.build.stars && b.build.known == a.build.known && b.build.memorised == a.build.memorised);
  a.build.cls = Class::Thief, a.build.bought[kCha] = -6, a.build.extra = 100, a.build.thief = {20, 0, 15, 5}, a.build.known.clear(), a.build.memorised.clear();
  CHECK(ReadAnnouncement(Announce(a), 256, &b) && b.build.thief == a.build.thief && b.build.known.empty() && b.build.bought[kCha] == -6 && b.build.extra == 100);
  for (const char* t : {"[PFCG:1:0725F4B0:x:3:2:9,12,9,18,18,9,0:5001000:0,0,0/W107/:K]", "[PFCG:1:0725F4B0:x:3:2:9,12,9,18,18,9,0:5001000:0,0,0,0/W107:K]",
                        "[PFCG:1:0725F4B0:x:3:2:9,12,9,18,18,9,0:5001000:0,0,0,0/X107/:K]", "[PFCG:1:0725F4B0:x:3:2:9,12,9,18,18,9,0:5001000:0,0,0,0/W1077/:K]",
                        "[PFCG:1:0725F4B0:x:3:2:9,12,9,18,18,9,0:5001000:0,0,0,99/W107/:K]"})
    CHECK_MSG(!ReadAnnouncement(t, 256, &b), t);
  Announcement longest = a;
  longest.file = 255, longest.race = "yuanti_elite", longest.name = std::string(kNameBytes, 'n');
  longest.build.known.assign(6, "SPWI101");
  longest.build.memorised.assign(8, "SPPR101");
  CHECK(Announce(longest).size() < 200);  // a chat line holds 255 bytes, with the line's own words
  for (const char* t : {"hello", "[PFCG:28:0725F4B0:tiefling_f:3:2:9,12,9,18,18,9,0:5001000:Kaelith", "[PFCG:256:0725F4B0:x:3:2:9,12,9,18,18,9,0:5001000:K]",
                        "[PFCG:-1:0725F4B0:x:3:2:9,12,9,18,18,9,0:5001000:K]", "[PFCG:1:0725F4B0:x:5:2:9,12,9,18,18,9,0:5001000:K]", "[PFCG:1:0725F4B0:x:0:2:9,12,9,18,18,9,0:5001000:K]",
                        "[PFCG:1:0725F4B0:x:3:17:9,12,9,18,18,9,0:5001000:K]", "[PFCG:1:0725F4B0:x:3:2:0,3,0,9,9:5001000:K]", "[PFCG:1:0725F4B0:x:3:2:0,3,0,9,9,0,0:5001000:K]",
                        "[PFCG:1:0725F4B0:x:3:2:0,3,0,9,9,99:5001000:K]", "[PFCG:1:ZZ:x:3:2:9,12,9,18,18,9,0:5001000:K]", "[PFCG:1:0725F4B0:x:3:2:9,12,9,18,18,9,0:5001000: ]", "[PFCG:1:0725F4B0:x:3:2:9,12,9,18,18,9,0:0001000:K]", "[PFCG:1:0725F4B0:x:3:2:9,12,9,18,18,9,0:5001:K]", "][PFCG:"})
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
  CHECK(fists.find("bestiary") == std::string::npos);  // not the Nameless One's entry, and no number of ours in the engine's array
  CHECK(CardPicture(0xF200) == "PFTCBAR" && CardPicture(0xF31E) == "PFTCASS" && CardPicture(0xF36E) == "PFTCWAR");
  CHECK(CardPicture(0xF02F).empty() && CardPicture(0x6000).empty() && CardPicture(-1).empty());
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
  b.align = 5;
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
    FillThief(&b);
    FillSpells(&b, barb);
    CHECK(Problem(b, barb).empty());
    return BuildCre(barb, b, kFaces[10], "PFCG_1", 0, true);
  };
  const auto thief = make(Class::Thief, {3, 9, 9, 0, 0, 0}), mage = make(Class::Mage, {0, 9, 3, 9, 0, 0});
  CHECK(items(thief) == "9:KNIFE 10:CLUB " && thief[0x273] == 4 && thief[0x24] == 14 && thief[0x52] == 19);
  CHECK(thief[0x67] == 10 && thief[0x6A] == 10 && thief[0x69] == 10 && thief[0x68] == 10);  // 40 thieving points, spread
  CHECK(items(mage) == "9:KNIFE " && mage[0x273] == 1 && mage[0x24] == 10 && u32(mage, 0x2A4) == 6 && u32(mage, 0x2B4) == 3);
  const auto priest = make(Class::Priest, {3, 0, 9, 0, 9, 0});  // wisdom 18: 2 + 2 first level spells, 1 + 2 second level ones
  CHECK(items(priest) == "9:HAMMER 10:CLUB ");
  CHECK(priest.size() == kCreSize && priest[0x273] == 3 && priest[0x24] == 18 && priest[0x234] == 3);
  CHECK(priest[0x54] == 10 && priest[0x55] == 14 && priest[0x56] == 13 && priest[0x57] == 16 && priest[0x58] == 15);  // SAVEPRS.2DA
  CHECK(u32(priest, 0x2A4) == 9 && u32(priest, 0x2B4) == 7);  // every first and second level priest spell known
  for (int i = 0; i < 9; ++i) {
    const size_t o = u32(priest, 0x2A0) + 12 * i;
    CHECK(text(priest, o) == kPriestSpells[i] && u16(priest, o + 8) == (i < 6 ? 0 : 1) && u16(priest, o + 10) == 0);
  }
  const size_t info = u32(priest, 0x2A8), mem = u32(priest, 0x2B0);
  CHECK(u16(priest, info + 2) == 2 && u16(priest, info + 4) == 4 && u32(priest, info + 12) == 4);
  CHECK(u16(priest, info + 16 + 2) == 1 && u16(priest, info + 16 + 4) == 3 && u32(priest, info + 16 + 8) == 4 && u32(priest, info + 16 + 12) == 3);
  CHECK(u16(priest, info + 7 * 16 + 2) == 0 && u32(priest, info + 2 * 16 + 8) == 7);  // no wizard slots
  CHECK(text(priest, mem) == "SPPR102" && text(priest, mem + 12) == "SPPR101" && u32(priest, mem + 24 + 8) == 1);
  CHECK(text(priest, mem + 12 * 4) == "SPPR202" && text(priest, mem + 12 * 6) == "SPPR204");
  CHECK(PriestBonus(9) == 0 && PriestBonus(13) == 1 && PriestBonus(14) == 2 && PriestBonus(18) == 2 && PriestBonus(19) == 3);
  CHECK(PriestBonus(14, 2) == 0 && PriestBonus(15, 2) == 1 && PriestBonus(18, 2) == 2);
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
  CHECK(f[0x234] == 3 && f[0x235] == 1);  // made at level 3: no Level Up waits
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
      "function PSTF_CgVoice(v) played = played .. v end function PSTF_CgWait() end\n"
      "function PSTF_CgSend(t) chat = t end\n"
      "function PSTF_CgOurs(id) if id == 7 then return 1, 'barbarian', 2 elseif id == 8 then return 1, '', 0 end return 0, '', 0 end\n"
      "function PSTF_CgCustomize(...) sent = table.concat({...}, ' ') return REPLY or '', '[PFCU:x]' end\n"
      "function PSTF_CgCustomAsk(...) asked = table.concat({...}, ' ') return ASKREPLY or '', '[PFCV:x]' end");
  run("function PSTF_CgFight() return FIGHT or 0 end");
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
  CHECK(str("pstfCuLook().id .. played") == "druid6");
  run("pstfCuDone()");
  CHECK(str("sent") == "7 druid 6" && str("#stack .. tostring(chat)") == "0nil");  // single player: no chat line
  run("pstfCgCustomOpen() pstfCuVoice(4) sent = nil pstfCuDone()");
  CHECK(str("sent") == "7  4");  // the voice alone: the look stays as it is
  run("pstfCgCustomOpen() pstfCuTurn(-1) pstfCuTurn(-1) pstfCuClose()");  // Back changes nothing
  CHECK(str("#stack") == "0");
  // a body the screen does not offer stays as it is until an arrow is pressed
  run("currentID = 8 pstfCgCustomOpen()");
  CHECK(str("pstfCu.race .. pstfCuDoll()") == "0");
  run("sent = nil pstfCuVoice(1) pstfCuDone()");
  CHECK(str("sent") == "8  1");
  run("pstfCgCustomOpen() pstfCuTurn(-1)");
  CHECK(str("pstfCuLook().id") == "warlock");
  // a refused change keeps the screen open with the reason; multiplayer: the host tells the others, a guest can't change it
  run("REPLY = 'custom_failed' pstfCuDone()");
  CHECK(str("pstfCu.msg .. #stack") == "cg.custom_failed1");
  run("REPLY = nil MP = true sent = nil pstfCuDone()");  // a guest: the host's game makes it
  CHECK(str("asked .. '|' .. chat .. '|' .. #stack .. tostring(sent)") == "8 warlock 0|[PFCV:x]|0nil");
  run("pstfCgCustomOpen() pstfCuTurn(1) ASKREPLY = 'custom_failed' pstfCuDone()");
  CHECK(str("pstfCu.msg .. #stack") == "cg.custom_failed1");
  run("ASKREPLY = nil HOST = true pstfCuDone()");
  CHECK(str("chat") == "[PFCU:x]" && str("#stack") == "0");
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
  a.build.align = 5, a.build.stars = {0, 2, 0, 2, 0}, a.build.voice = 4;
  const std::string ask = Ask(a);
  CHECK(ask == "[PFCQ:0:00000000:barbarian:1:11:18,12,18,9,9,9,0:6020204:0,0,0,0//:Bul-Kathos]");
  CHECK(ReadAsk("Ann: I made a new character: Bul-Kathos. " + ask, &b) && b.file == 0 && b.script == 0 && b.race == "barbarian" && b.face == 11);
  CHECK(b.name == "Bul-Kathos" && b.build.bought == a.build.bought && b.build.stars == a.build.stars && b.build.voice == 4 && b.build.align == 5);
  CHECK(!ReadAsk(Announce(a), &b) && !ReadAsk("[PFCQ:3:00000000:barbarian:1:11:18,12,18,9,9,9,0:8020204:0,0,0,0//:B]", &b));  // the host picks the file
  CHECK(!ReadAnnouncement(ask, 256, &b));  // an ask is never taken for an announcement
  Customization c, d;
  c.script = 0x725F4B0, c.race = "warlock", c.voice = 7;
  const std::string line = AnnounceCustom(c, kCustomAskMark);
  CHECK(line == "[PFCV:0725F4B0:warlock:7]" && ReadCustom("Ann: " + line, &d, kCustomAskMark) && d.race == "warlock" && d.voice == 7);
  CHECK(!ReadCustom(line, &d) && !ReadCustom(AnnounceCustom(c), &d, kCustomAskMark));  // a guest's ask is not the host's change
}
