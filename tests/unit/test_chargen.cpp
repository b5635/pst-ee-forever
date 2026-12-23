// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for the character maker's rules (src/modules/chargen/chargen_rules.h) and data/chargen/races.tsv.
#include <algorithm>
#include <array>
#include <fstream>
#include <sstream>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include "mini_test.h"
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
  CHECK(rs.size() == 15);
  CHECK(rs[0].id == "nameless" && rs[0].anim == 0xF061 && rs[0].weapons.empty() && rs[0].needs.empty());
  CHECK(rs[13].id == "yuanti" && rs[13].anim == 0xED00 && rs[13].weapons == "ACS" && rs[13].adj[kDex] == 1);
  CHECK(!rs[13].casts && rs[13].needs == "MYU1SC");
  for (const auto& r : rs) {
    CHECK_MSG(r.anim != 0, r.id);
    CHECK_MSG((r.anim >= 0xF000) == r.needs.empty(), r.id);    // PST's own bodies are always there
    CHECK_MSG(r.weapons.empty() == r.needs.empty(), r.id);     // only the ported ones have layers here
  }
}

TEST_CASE("chargen: a ported body is offered only with its BAMs, and a mage needs a casting pose") {
  const auto rs = ParseRaces(ReadRaces());
  CHECK(Available(rs, [](const std::string&) { return false; }).size() == 11);
  CHECK(Available(rs, [](const std::string& b) { return b == "MSKTSC"; }).back().id == "deadwarrior");
  Build b;
  b.cls = Class::Mage;
  b.bought = {3, 0, 0, 9, 9, 0};
  Race r;
  CHECK(Problem(b, r).empty());
  r.casts = false;
  CHECK(Problem(b, r) == "no_mage");
}

TEST_CASE("chargen: a short row or a bad number is reported, the rest kept") {
  std::vector<std::string> bad;
  const auto rs = ParseRaces("a\tA\t0\t-\tyes\t-\t0\t0\t0\t0\t0\t0\t1\t1\t2\t00010203040506\nb\tB\t0\n"
                             "c\tC\t0x1\tS\tno\tX\t0\tx\t0\t0\t0\t0\t1\t1\t1\t00010203040506\r\n"
                             "d\tD\t0x1\tS\tno\tX\t0\t0\t0\t0\t0\t0\t1\t1\t1\t0001\r\n", &bad);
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
#include "modules/chargen/chargen_menu.h"

TEST_CASE("chargen panel: rules and races come from the C++ side, braces balance") {
  const std::string m = PanelMenu(ParseRaces(ReadRaces()));
  CHECK(m.find("base = 9, pool = 21, buyMax = 18, min = 3, max = 25") != std::string::npos);
  CHECK(m.find("{ id = 'yuanti', casts = false, adj = {0, 1, 0, 1, 0, -2} }") != std::string::npos);
  int depth = 0, ticks = 0;
  for (char c : m) {
    depth += c == '{' ? 1 : c == '}' ? -1 : 0;
    ticks += c == '`';
  }
  CHECK(depth == 0 && ticks == 2);
  CHECK(m.find("pstfCgRaise(6)") != std::string::npos && m.find("name 'PSTF_CHARGEN'") != std::string::npos);
  CHECK(LuaQuote("it's \"x\"`") == "'it\\'s x'");
}

TEST_CASE("chargen panel: its Lua gives the same answers as the C++ rules, and Create hands the choices over") {
  const auto rs = ParseRaces(ReadRaces());
  std::string lua = PanelLua(rs);
  lua.erase(std::remove(lua.begin(), lua.end(), '`'), lua.end());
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
                         "HOST end}\nfunction Infinity_PopMenu(m) popped = m end\nfunction PSTF_CgCreate(...) sent = table.concat({...}, "
                         "' ') return REPLY or '', LINE end\nfunction Infinity_SendChatMessage(t, system) chat = t .. '|' .. "
                         "tostring(system) end\nfunction PSTF_CgReceive(t) got = t end\nfunction mpOnChatMessage(t) before = t end") == 0);
  CHECK(luaL_dostring(L, lua.c_str()) == 0);
  for (size_t r = 0; r < rs.size(); ++r)
    for (int c = 0; c < 3; ++c)
      for (const auto& bought : {std::array<int, 6>{9, 9, 3, 0, 0, 0}, {0, 0, 3, 9, 9, 0}, {0, 9, 0, 9, 0, 0}}) {
        Build b;
        b.bought = bought;
        b.cls = static_cast<Class>(c);
        std::string t;
        for (int v : bought) t += std::to_string(v) + ",";
        luaL_dostring(L, ("pstfCgName = 'x' pstfCg.race = " + std::to_string(r + 1) + " pstfCg.cls = " + std::to_string(c + 1) +
                          " pstfCg.bought = {" + t + "}").c_str());
        CHECK_MSG(str("pstfCgProblem()") == Problem(b, rs[r]), rs[r].id);
        CHECK_MSG(str("pstfCgFinal(1)") == std::to_string(Final(b, rs[r], 0)), rs[r].id);
      }
  luaL_dostring(L, "pstfCgName = 'Kael' pstfCg.race = 2 pstfCg.cls = 1 pstfCg.face = 3 pstfCg.bought = {9,9,3,0,0,0}\nMP = true\npstfCgCreate()");
  CHECK(str("tostring(sent) .. '|' .. pstfCgNote()") == "nil|cg.host_only");
  luaL_dostring(L, "HOST = true\nREPLY = 'party_full'\npstfCgCreate()");
  CHECK(str("pstfCgNote() .. '|' .. tostring(popped)") == "cg.party_full|nil");
  CHECK(str("tostring(chat)") == "nil");
  luaL_dostring(L, "REPLY = '' LINE = '[PFCG:1]'\npstfCgCreate()");
  CHECK(str("chat") == "cg.announce [PFCG:1]|true");
  luaL_dostring(L, "mpOnChatMessage('hi')");
  CHECK(str("got .. before") == "hihi");  // Passenger Co-Op's own use of the lines goes on
  CHECK(str("sent") == "human_m 1 3 Kael 9 9 3 0 0 0 1");
  CHECK(str("popped .. pstfCgLeft() .. pstfCgProblem()") == "PSTF_CHARGEN21points_left");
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
  for (const char* k : {"str", "dex", "con", "int", "wis", "cha", "fighter", "thief", "mage", "points_left", "too_many", "prime",
                        "no_mage", "no_name", "party_full", "busy", "host_only", "announce"})
    CHECK_MSG(has(k), k);
}

TEST_CASE("chargen: the creature file") {
  const auto rs = ParseRaces(ReadRaces());
  auto u16 = [](const std::vector<uint8_t>& f, size_t o) { return f[o] | f[o + 1] << 8; };
  auto u32 = [](const std::vector<uint8_t>& f, size_t o) { return uint32_t(f[o] | f[o + 1] << 8 | f[o + 2] << 16) | uint32_t(f[o + 3]) << 24; };
  Build b;
  b.bought = {9, 9, 3, 0, 0, 0};
  const auto f = BuildCre(rs[4], b, kFaces[1], "PFCG_1");  // tiefling woman, Annah's face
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
  const std::string line = Announce(a);
  CHECK(line == "[PFCG:28:0725F4B0:tiefling_f:3:2:0,3,0,9,9,0:Kae: [x] Moor]");
  CHECK(ReadAnnouncement("^0xff00ff00The host is making a new character. " + line + "^-", 256, &b));
  CHECK(b.file == a.file && b.face == 2 && b.script == a.script && b.race == a.race && b.name == a.name);
  CHECK(b.build.cls == Class::Mage && b.build.bought == a.build.bought);
  Announcement longest = a;
  longest.file = 255, longest.race = "yuanti_elite", longest.name = std::string(kNameBytes, 'n');
  CHECK(Announce(longest).size() < 120);  // a chat line holds 255 bytes
  for (const char* t : {"hello", "[PFCG:28:0725F4B0:tiefling_f:3:2:0,3,0,9,9,0:Kaelith", "[PFCG:256:0725F4B0:x:3:2:0,3,0,9,9,0:K]",
                        "[PFCG:-1:0725F4B0:x:3:2:0,3,0,9,9,0:K]", "[PFCG:1:0725F4B0:x:4:2:0,3,0,9,9,0:K]", "[PFCG:1:0725F4B0:x:0:2:0,3,0,9,9,0:K]",
                        "[PFCG:1:0725F4B0:x:3:9:0,3,0,9,9,0:K]", "[PFCG:1:0725F4B0:x:3:2:0,3,0,9,9:K]", "[PFCG:1:0725F4B0:x:3:2:0,3,0,9,9,0,0:K]",
                        "[PFCG:1:0725F4B0:x:3:2:0,3,0,9,9,99:K]", "[PFCG:1:ZZ:x:3:2:0,3,0,9,9,0:K]", "[PFCG:1:0725F4B0:x:3:2:0,3,0,9,9,0: ]", "][PFCG:"})
    CHECK_MSG(!ReadAnnouncement(t, 256, &b), t);
}

TEST_CASE("chargen: UI.MENU edits") {
  const auto e = EditMenu("menu\n{\n\tname \"ESC_MENU\"\n\tbutton\n\t{\n\t}\n}\nmenu\n{\n\tname \"CHARACTER\"\n\tlabel\n\t{\n\t\tmosaic lua "
                          "\"characters[currentID].pstPortrait\"\n\t}\n}\n");
  CHECK(e.button && e.sheet);
  CHECK(e.text.find("PSTF_CHARGEN_BUTTON") < e.text.find("\"CHARACTER\""));
  CHECK(e.text.find("PSTF_CgSheet(currentID, characters[currentID].pstPortrait)") != std::string::npos);
  CHECK(!EditMenu("menu\n{\n}\n").button);
}
