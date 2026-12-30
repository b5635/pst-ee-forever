// SPDX-License-Identifier: GPL-2.0-or-later
// core/rec_changes.h: a changed recommendation is offered once, to players still on the old one.
#include <fstream>
#include <map>
#include <sstream>

#include "core/rec_changes.h"
#include "mini_test.h"

using namespace pstf;

namespace {
std::vector<IniEntry> ShippedIni() {
  std::ifstream f(PSTF_SOURCE_DIR "/data/pst_forever.ini", std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  return ParseIniEntries(ss.str());
}
}  // namespace

TEST_CASE("recommended changes: offered on the old value only, until answered") {
  const auto ini = ShippedIni();
  std::map<std::string, std::string> val{{"lighting.highlight_keep", "60"}};
  auto get = [&](const std::string& id) { return val[id]; };
  auto offers = RecOffers(RecChanges(), ini, get, "");
  CHECK(offers.size() == 1);
  CHECK(offers[0].id == "lighting.highlight_keep" && offers[0].value == "0" && offers[0].name == "Keep highlights");
  CHECK(offers[0].head == "New recommended setting: Keep highlights is now 0%. Yours is 60%.");
  CHECK(offers[0].mark == "lighting.highlight_keep=0" && !offers[0].why.empty());
  const std::string answered = AddAnswer("other.key=1", offers[0].mark);
  CHECK(answered == "other.key=1|lighting.highlight_keep=0");
  CHECK(AddAnswer(answered, offers[0].mark) == answered);
  CHECK(RecOffers(RecChanges(), ini, get, answered).empty());                             // never again
  CHECK(RecOffers(RecChanges(), ini, get, "lighting.highlight_keep=30").size() == 1);     // answered another change
  for (const char* v : {"0", "40"}) {  // has it already (a new install), or picked their own
    val["lighting.highlight_keep"] = v;
    CHECK(RecOffers(RecChanges(), ini, get, "").empty());
  }
  CHECK(MarkFor(RecChanges(), ini, "lighting.highlight_keep") == offers[0].mark);
  CHECK(MarkFor(RecChanges(), ini, "lighting.ambient").empty());
}

TEST_CASE("recommended changes: three copies of one sound, offered to who still has the old one") {
  const auto ini = ShippedIni();
  auto offers = [&](const char* v) {
    return RecOffers(RecChanges(), ini, [&](const std::string& id) { return id == "sound.same_sound_copies" ? v : ""; }, "");
  };
  CHECK(offers("1").size() == 1);
  CHECK(offers("1")[0].value == "3");
  CHECK(offers("1")[0].head == "New recommended setting: Copies of one sound is now 3. Yours is 1.");
  CHECK(offers("2").empty());
  CHECK(offers("3").empty());
}

TEST_CASE("recommended changes: spells and shadows closer to the original game") {
  const auto ini = ShippedIni();
  const std::map<std::string, std::string> was{{"lighting.fx_soften", "1"}, {"lighting.fx_boost", "15"}, {"lighting.bloom_strength", "35"},
                                               {"lighting.key_shadow_strength", "75"}, {"lighting.sprite_shadow_strength", "100"}};
  const std::map<std::string, std::string> now{{"lighting.fx_soften", "0"}, {"lighting.fx_boost", "5"}, {"lighting.bloom_strength", "25"},
                                               {"lighting.key_shadow_strength", "60"}, {"lighting.sprite_shadow_strength", "75"}};
  const auto from = [&](const std::map<std::string, std::string>& m) {
    return RecOffers(RecChanges(), ini, [&](const std::string& id) { return m.count(id) ? m.at(id) : ""; }, "");
  };
  const auto offers = from(was);
  CHECK(offers.size() == was.size());
  for (const auto& o : offers) CHECK_MSG(now.at(o.id) == o.value, o.id.c_str());
  CHECK(from(now).empty());
}

TEST_CASE("recommended changes: the attack die is off, offered to who still has it on") {
  const auto ini = ShippedIni();
  auto offers = [&](const char* v) {
    return RecOffers(RecChanges(), ini, [&](const std::string& id) { return id == "tbc.dice_panel" ? v : ""; }, "");
  };
  CHECK(offers("1").size() == 1);
  CHECK(offers("1")[0].head == "New recommended setting: Attack dice is now off. Yours is on.");
  CHECK(offers("0").empty());
}

TEST_CASE("recommended changes: every row is a shipped key with a new default and a name") {
  const auto ini = ShippedIni();
  for (const RecChange& c : RecChanges()) {
    const auto offers = RecOffers(RecChanges(), ini, [&](const std::string& id) { return id == c.id ? c.old : ""; }, "");
    CHECK_MSG(offers.size() == 1 && offers[0].name != c.id, c.id);
  }
}
