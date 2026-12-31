// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for src/modules/tbc/conditions.h: STATE bits + running effects -> Paralyzed, Unconscious, ...; what the combat
// text announces and strikes through.
#include "mini_test.h"
#include "modules/tbc/conditions.h"
#include "modules/tbc/hud.h"

using namespace pstf::tbc;

namespace {
std::string Names(uint32_t state, const std::vector<ConditionEffect>& fx) {
  std::string s;
  for (const Condition& c : FindConditions(state, fx)) s += std::string(s.empty() ? "" : ",") + c.def->name;
  return s;
}
}  // namespace

TEST_CASE("conditions: helpless is Paralyzed or Unconscious by the effect behind it") {
  CHECK(Names(0x20, {{109, 4096, 300, "M3CTEETH"}}) == "Paralyzed");
  CHECK(Names(0x20, {{185, 4096, 300, "SPWI307"}}) == "Paralyzed");
  CHECK(Names(0x20, {{39, 4096, 300, "SPWI401"}}) == "Unconscious");
  CHECK(Names(0x20, {{109, 4096, 750, "SPWI108"}, {39, 4096, 675, "SPWI108"}}) == "Paralyzed,Unconscious");  // Pacify
  CHECK(Names(0x20, {}) == "");                          // helpless by design: a lying body
  CHECK(Names(0, {{185, 4096, 300, "SPWI307"}}) == "");  // a hold that does not take (not undead)
  CHECK(Names(0x20, {{39, 6, 450, "SPWI401"}}) == "");   // Blacksphere: still on its way
  CHECK(Names(0x820, {{109, 4096, 300, "X"}}) == "");    // dead
}

TEST_CASE("conditions: the other states, with or without an effect") {
  CHECK(Names(0x8, {{45, 4096, 150, "DDMACE"}}) == "Stunned");
  CHECK(Names(0x4, {}) == "Panic");
  CHECK(Names(0x80000000u | 0x40000u, {}) == "Confused,Blinded");
  CHECK(Names(0x8000 | 0x10 | 0x800000, {}) == "");  // hasted, invisible, blessed: their spells' names say it
}

TEST_CASE("conditions: Morte's taunt is Taunted, its short stun has no name of its own") {
  const ConditionEffect taunt{358, 4096, 150, "SPIN101"}, stun{45, 4096, 30, "SPIN101"};
  CHECK(Names(0x8, {taunt, stun}) == "Taunted");
  CHECK(Names(0, {taunt}) == "Taunted");             // the stun is over
  CHECK(Names(0x8, {stun}) == "Stunned");            // it made its save: no taunt
  CHECK(Names(0x8, {taunt, stun, {45, 4096, 60, "DDMACE"}}) == "Taunted,Stunned");  // a mace on top
  CHECK(Names(0, {{358, 6, 150, "SPIN101"}}) == "");  // still on its way
  CHECK(Names(0x800, {taunt}) == "");
  CHECK(ConditionOpcode(358));
  CHECK(ConditionSources({taunt}).count("SPIN101") == 1);  // "Litany of Curses" is not said beside it
}

TEST_CASE("conditions: time left is the longest effect's, none for one without an end") {
  auto c = FindConditions(0x4000, {{25, 4096, 100, "IRON3"}, {25, 4096, 240, "FDAG"}, {25, 4096, 90, "IRON3"}});
  CHECK(c.size() == 1 && c[0].left == 240);
  CHECK(c[0].sources.size() == 2 && c[0].sources[0] == "IRON3" && c[0].sources[1] == "FDAG");
  c = FindConditions(0x40000, {{74, 2, 0, "LENS07"}, {74, 4096, 60, "SPWI115"}});  // Lens of the Bat, worn
  CHECK(c.size() == 1 && c[0].left == 0);
}

TEST_CASE("conditions: the pulse is for paralysis only") {
  CHECK(IsParalyzed(0x20, {{109, 4096, 300, ""}}));
  CHECK(!IsParalyzed(0x20, {{39, 4096, 300, ""}}));
  CHECK(!IsParalyzed(0x8, {{45, 4096, 300, ""}}));
  CHECK(!IsParalyzed(0, {{109, 4096, 300, ""}}));
}

TEST_CASE("conditions: only the unconscious lie down") {
  CHECK(IsUnconscious(0x20, {{39, 4096, 300, ""}}));
  CHECK(IsUnconscious(0x20, {{109, 4096, 300, ""}, {39, 4096, 300, ""}}));
  CHECK(!IsUnconscious(0x20, {{109, 4096, 300, ""}}));
  CHECK(!IsUnconscious(0, {{39, 4096, 300, ""}}));
}

TEST_CASE("conditions: a spell that gives a condition is covered by it") {
  const auto s = ConditionSources({{74, 4096, 60, "SPWI115"}, {54, 4096, 60, "SPPR101"}, {39, 6, 450, "SPWI401"}, {45, 4096, 9, ""}});
  CHECK(s.size() == 1 && s.count("SPWI115"));
}

TEST_CASE("status watch: on, off after two looks, nothing for what was there before") {
  StatusWatch w;
  const std::map<std::string, std::string> none, bless = {{"SPPR101", "@1"}}, both = {{"SPPR101", "@1"}, {"#Paralyzed", "Paralyzed"}};
  CHECK(w.Step(7, 1000, none, {}).empty());
  CHECK(w.Step(7, 1010, bless, {}).empty());  // just met: was there before
  auto e = w.Step(7, 1020, both, {});
  CHECK(e.size() == 1 && e[0].on && e[0].key == "#Paralyzed" && e[0].label == "Paralyzed");
  CHECK(w.Step(7, 1030, both, {}).empty());
  CHECK(w.Step(7, 1040, bless, {}).empty());  // one look without it: may come back
  CHECK(w.Step(7, 1050, both, {}).empty());
  CHECK(w.Step(7, 1060, bless, {}).empty());
  e = w.Step(7, 1070, bless, {});
  CHECK(e.size() == 1 && !e[0].on && e[0].key == "#Paralyzed");
  e = w.Step(7, 1080, none, {});  // a spell ends at the first look; there before we met, its end is still news
  CHECK(e.size() == 1 && !e[0].on && e[0].label == "@1");
}

TEST_CASE("status watch: a covered spell is silent to its end; forgotten and loaded creatures start over") {
  StatusWatch w;
  const std::map<std::string, std::string> none, horror = {{"SPWI213", "@2"}};
  w.Step(1, 0, none, {});
  CHECK(w.Step(1, 20, horror, {"SPWI213"}).empty());
  CHECK(w.Step(1, 30, horror, {}).empty());  // the fear is over, the spell still glows
  CHECK(w.Step(1, 40, none, {}).empty());
  CHECK(w.Step(1, 50, none, {}).empty());
  w.EndLook();
  w.EndLook();  // not looked at in between
  CHECK(w.Step(1, 60, horror, {}).empty());
  CHECK(w.Step(1, 5, none, {}).empty());  // the clock went back: a load
  CHECK(w.Step(1, 8, horror, {}).empty());
}

TEST_CASE("status watch: two spells of one name are said once, and end when the last one does") {
  StatusWatch w;
  const std::map<std::string, std::string> none, one = {{"SPWI102", "@5"}}, two = {{"SPWI102", "@5"}, {"SPWI102A", "@5"}},
                                           other = {{"SPWI102A", "@5"}};
  w.Step(3, 0, none, {});
  auto e = w.Step(3, 20, two, {});  // both in one look
  CHECK(e.size() == 1 && e[0].on && e[0].label == "@5");
  CHECK(w.Step(3, 30, one, {}).empty());  // one of them ends, the name stays
  CHECK(w.Step(3, 40, two, {}).empty());  // and a look later the sub-spell again
  CHECK(w.Step(3, 50, other, {}).empty());
  e = w.Step(3, 60, none, {});
  CHECK(e.size() == 1 && !e[0].on && e[0].label == "@5");
  w.Step(3, 70, two, {"SPWI102"});  // a silent one does not hide the other
  e = w.Step(3, 80, none, {});
  CHECK(e.size() == 1 && !e[0].on && e[0].key == "SPWI102A");
}

TEST_CASE("status sounds: paralysis starting, anything ending, once a look") {
  StatusWatch w;
  const std::map<std::string, std::string> none, held = {{"SPWI307", "@3"}, {"#Paralyzed", "Paralyzed"}}, bless = {{"SPPR101", "@1"}},
                                           blind = {{"#Blinded", "@4"}};
  const auto look = [&](int64_t now, const std::map<std::string, std::string>& have, const std::set<std::string>& quiet = {}) {
    StatusSounds s;
    for (const StatusEvent& e : w.Step(9, now, have, quiet)) s.Add(e);
    return s;
  };
  look(0, none);
  StatusSounds s = look(20, held, {"SPWI307"});
  CHECK(s.paralyzed && !s.wore_off);
  s = look(24, held, {"SPWI307"});  // it goes on: silent
  CHECK(!s.paralyzed && !s.wore_off);
  s = look(28, none);  // a condition has ended after two looks
  CHECK(!s.paralyzed && !s.wore_off);
  s = look(32, none);
  CHECK(!s.paralyzed && s.wore_off);
  s = look(36, bless);  // a buff that starts makes neither
  CHECK(!s.paralyzed && !s.wore_off);
  s = look(40, blind);  // it ends; another condition starts
  CHECK(!s.paralyzed && s.wore_off);
  StatusWatch met;  // paralyzed before the party met it: no news
  StatusSounds m;
  for (const StatusEvent& e : met.Step(9, 0, held, {})) m.Add(e);
  CHECK(!m.paralyzed && !m.wore_off);
}

TEST_CASE("conditions: the hover card gets a label where the game has no word") {
  StatusIconView v;
  v.bam = "SP032C";
  v.label = "Paralyzed";
  v.debuff = true;
  HoverView h;
  h.icons.push_back(v);
  CHECK(BuildStatusLua({}, h).find("{b=\"SP032C\",t=\"Paralyzed\",n=-1,r=0,d=true") != std::string::npos);
}
