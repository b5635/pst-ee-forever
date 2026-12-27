// SPDX-License-Identifier: GPL-2.0-or-later
// The start choice (core/start_choice.h): what each pick writes, the party switch with either pick, and when the
// window opens at a start.
#include <fstream>
#include <map>
#include <sstream>

#include "core/presets.h"
#include "core/start_choice.h"
#include "mini_test.h"

using namespace pstf;

namespace {
std::vector<IniEntry> Ini() {
  std::ifstream f(PSTF_SOURCE_DIR "/data/pst_forever.ini", std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  return ParseIniEntries(ss.str());
}
std::map<std::string, std::string> Values(StartPick p, bool party, const std::vector<IniEntry>& ini) {
  std::map<std::string, std::string> m;
  for (const auto& [id, v] : StartChoiceValues(p, party, ini)) {
    CHECK_MSG(!m.count(id), id.c_str());  // each key once
    m[id] = v;
  }
  return m;
}
std::map<std::string, std::string> PresetMap(Preset p, const std::vector<IniEntry>& ini) {
  std::map<std::string, std::string> m;
  for (const auto& [id, v] : PresetValues(p, ini)) m[id] = v;
  return m;
}
}  // namespace

TEST_CASE("start choice: the shipped ini asks, and the presets leave the question alone") {
  const auto ini = Ini();
  bool found = false;
  for (const IniEntry& e : ini)
    if (e.Id() == kStartChoiceId) {
      found = true;
      CHECK(e.value == "1" && e.kind == IniKind::Bool);
    }
  CHECK(found);
  CHECK(GroupOf(kStartChoiceId) == PresetGroup::Kept);
  for (Preset p : Presets()) CHECK(!PresetMap(p, ini).count(kStartChoiceId));
}

TEST_CASE("start choice: each pick is its preset, the party follows the switch, the question is answered") {
  const auto ini = Ini();
  for (StartPick p : {StartPick::Graphics, StartPick::Recommended})
    for (bool party : {false, true}) {
      const auto v = Values(p, party, ini);
      const auto pre = PresetMap(p == StartPick::Graphics ? Preset::VanillaGraphics : Preset::Recommended, ini);
      for (const auto& [id, val] : pre)
        if (id.compare(0, 6, "party.") != 0) CHECK_MSG(v.at(id) == val, id.c_str());
      CHECK(v.at(kStartChoiceId) == "0");
      CHECK(v.at("party.enabled") == (party ? "1" : "0"));
      CHECK(v.at("party.size") == (party ? "8" : "6"));  // 8 = the shipped size (the Nameless One and the seven)
      CHECK(v.at("party.formation8") == (party ? "1" : "0"));
      CHECK(v.size() == pre.size() + 1);  // the preset's keys (party included) and the question
    }
  // The graphics pick keeps the game's combat and interface, the other one turns them on.
  CHECK(Values(StartPick::Graphics, true, ini).at("tbc.enabled") == "0");
  CHECK(Values(StartPick::Graphics, false, ini).at("hires.areas") == "1");
  CHECK(Values(StartPick::Recommended, false, ini).at("tbc.enabled") == "1");
  CHECK(StartPartyDefault(StartPick::Recommended) && !StartPartyDefault(StartPick::Graphics));
  CHECK(std::string(StartPickName(StartPick::Graphics)) == "graphics");
}

TEST_CASE("start choice: when the window opens") {
  const IniMap ask{{"menu.start_choice", "1"}}, answered{{"menu.start_choice", "0"}};
  CHECK(StartChoiceWanted(ask, "", ""));
  CHECK(!StartChoiceWanted(answered, "", ""));
  CHECK(!StartChoiceWanted(IniMap{}, "", ""));        // no key (an ini nobody could write): never
  CHECK(!StartChoiceWanted(ask, "1", ""));            // tests and dev scripts go straight into a save
  CHECK(StartChoiceWanted(ask, "0", ""));
  CHECK(!StartChoiceWanted({{"menu.start_choice", "1"}, {"dev.autoload", "1"}}, "", ""));
  CHECK(!StartChoiceWanted(ask, "", "0"));            // PSTF_START_CHOICE=0: never
  CHECK(StartChoiceWanted(answered, "1", "1"));       // =1: always (pictures of the window, tests)
}
