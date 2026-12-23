// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for the character maker's rules (src/modules/chargen/chargen_rules.h) and data/chargen/races.tsv.
#include <fstream>
#include <sstream>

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
  CHECK(Problem(b, r) == "this race cannot be a mage: its body has no casting animation");
}

TEST_CASE("chargen: a short row or a bad number is reported, the rest kept") {
  std::vector<std::string> bad;
  const auto rs = ParseRaces("a\tA\t0\t-\tyes\t-\t0\t0\t0\t0\t0\t0\nb\tB\t0\nc\tC\t0x1\tS\tno\tX\t0\tx\t0\t0\t0\t0\r\n", &bad);
  CHECK(rs.size() == 1 && bad.size() == 2);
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
  CHECK(Problem(b, r) == "points left to spend");
  b.bought[kCon] = 4;
  CHECK(Problem(b, r) == "too many points spent");
}

TEST_CASE("chargen: race adjusts, clamped 3..25, and the class needs its main ability at 9") {
  Race r;
  r.adj[kInt] = -1;
  Build b;
  b.cls = Class::Mage;
  b.bought = {9, 9, 3, 0, 0, 0};
  CHECK(Final(b, r, kInt) == 8);
  CHECK(Problem(b, r) == "the class's main ability is below 9");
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

#include "modules/chargen/chargen_menu.h"

TEST_CASE("chargen panel: rules and races come from the C++ side, braces balance, no stray quotes") {
  const auto rs = ParseRaces(ReadRaces());
  const std::string m = PanelMenu(rs);
  CHECK(m.find("base = 9, pool = 21, buyMax = 18, min = 3, max = 25") != std::string::npos);
  CHECK(m.find("{ id = 'yuanti', name = 'Yuan-Ti', anim = 60672, weapons = 'ACS', casts = false, adj = {0, 1, 0, 1, 0, -2} }") !=
        std::string::npos);
  int depth = 0, ticks = 0;
  for (char c : m) {
    depth += c == '{' ? 1 : c == '}' ? -1 : 0;
    ticks += c == '`';
  }
  CHECK(depth == 0 && ticks == 2);
  CHECK(m.find("pstfCgRaise(6)") != std::string::npos && m.find("name 'PSTF_CHARGEN'") != std::string::npos);
  CHECK(LuaQuote("it's \"x\"`") == "'it\\'s x'");
}
