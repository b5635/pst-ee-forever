// SPDX-License-Identifier: GPL-2.0-or-later
// The options window's catalog: every featured key exists in the shipped ini, nothing is claimed twice,
// every category is real, tuning keys are numbers, and unclaimed keys fall to Advanced.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include "core/options_catalog.h"
#include "mini_test.h"

using namespace pstf;

namespace {
std::vector<IniEntry> Shipped() {
  std::ifstream f(PSTF_SOURCE_DIR "/data/pst_forever.ini", std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  return ParseIniEntries(ss.str());
}
bool IsIni(const std::string& id) { return id.compare(0, 4, "lua:") != 0 && id.compare(0, 7, "action:") != 0; }
}  // namespace

TEST_CASE("catalog: every ini id exists, none is claimed twice, categories exist") {
  const auto entries = Shipped();
  std::set<std::string> ini;
  for (const auto& e : entries) ini.insert(e.Id());
  std::set<std::string> cats;
  for (const auto& c : Categories()) cats.insert(c.id);
  std::set<std::string> seen;
  for (const Feature& f : Features()) {
    CHECK_MSG(cats.count(f.category) == 1, f.id);
    CHECK_MSG(seen.insert(f.id).second, f.id);
    if (IsIni(f.id)) CHECK_MSG(ini.count(f.id) == 1, f.id);
    CHECK_MSG(f.preview == Preview::None || *f.media, f.id);
    for (const TuneKey& t : f.tune) {
      CHECK_MSG(ini.count(t.id) == 1, t.id);
      CHECK_MSG(t.lo < t.hi && t.step > 0, t.id);
      if (std::string(t.id) != f.id) CHECK_MSG(seen.insert(t.id).second, t.id);
    }
    for (const SubKey& sk : f.subs) {
      CHECK_MSG(ini.count(sk.id) == 1, sk.id);
      CHECK_MSG(seen.insert(sk.id).second, sk.id);
    }
  }
}

TEST_CASE("catalog: every HD effect the mod ships is known as its own, the download's are not") {
  int n = 0;
  for (const auto& f : std::filesystem::directory_iterator(PSTF_SOURCE_DIR "/data/hires/effects")) {
    CHECK_MSG(ShippedHdEffect(f.path().filename().string()), f.path().filename().string());
    ++n;
  }
  CHECK(n > 0);
  for (const char* s : {"SPMAGMIS.HDS", "SPBLOOD.HDS", "SPCHUNKS.HDS", "P"}) CHECK(!ShippedHdEffect(std::string(s)));
  CHECK(ShippedHdEffect(std::wstring(L"pffireh.hds")));
}

TEST_CASE("catalog: tune keys are numbers and every feature switch is a switch or a number") {
  const auto entries = Shipped();
  for (const Feature& f : Features())
    for (const TuneKey& t : f.tune)
      for (const auto& e : entries)
        if (e.Id() == t.id) {
          CHECK_MSG(e.kind == IniKind::Int, t.id);
          const int def = std::atoi(e.value.c_str());
          CHECK_MSG(def >= t.lo && def <= t.hi, t.id);  // the shipped default is on the slider
        }
}

TEST_CASE("catalog: unclaimed ids are the rest, claimed ones are gone") {
  const auto entries = Shipped();
  const auto rest = UnclaimedIds(entries);
  const std::set<std::string> r(rest.begin(), rest.end());
  CHECK(r.count("tbc.enabled") == 0);
  CHECK(r.count("lighting.light_gain") == 0);
  CHECK(r.count("lighting.height_map") == 1);
  CHECK(r.count("statusfx.fear") == 0);  // a sub switch of the status effect card
  CHECK(rest.size() < entries.size());
}

TEST_CASE("catalog: badges say what we suggest, from the default unless the catalog says otherwise") {
  CHECK(BadgeFor(Rec::Default, "1") == Badge::Recommended);
  CHECK(BadgeFor(Rec::Default, "0") == Badge::Optional);
  CHECK(BadgeFor(Rec::Default, "6144") == Badge::Recommended);  // a number
  CHECK(BadgeFor(Rec::Recommended, "0") == Badge::Recommended);  // Baldur.lua rows we suggest on
  CHECK(BadgeFor(Rec::NotRecommended, "1") == Badge::NotRecommended);
  CHECK(std::string(BadgeText(Badge::NotRecommended)) == "Not recommended");
}

TEST_CASE("catalog: sub switches are switches, removed keys stay removed") {
  const auto entries = Shipped();
  std::set<std::string> ids;
  for (const auto& e : entries) ids.insert(e.Id());
  for (const Feature& f : Features())
    for (const SubKey& s : f.subs)
      for (const auto& e : entries)
        if (e.Id() == s.id) CHECK_MSG(e.kind == IniKind::Bool, s.id);
  CHECK(ids.count("dialogue.roll_sounds") == 0);  // the roll sounds come with the rolls
  CHECK(ids.count("locks.roll_sounds") == 0);
  CHECK(ids.count("tbc.save_sound_ms") == 0);
  CHECK(FindFeature("tbc.auto_party") == nullptr);  // a testing switch: the Advanced page
  CHECK(AdvancedCategory("tbc.auto_party") == "advanced");
  for (const auto& e : entries)
    if (e.Id() == "cinematic.flash_strength") CHECK(e.value == "40");
}

TEST_CASE("catalog: every unclaimed key has a plain label and lands on a real page") {
  const auto entries = Shipped();
  std::set<std::string> cats;
  for (const auto& c : Categories()) cats.insert(c.id);
  for (const std::string& id : UnclaimedIds(entries)) {
    CHECK_MSG(FindRowInfo(id) != nullptr, id.c_str());
    CHECK_MSG(cats.count(AdvancedCategory(id)) == 1, id.c_str());
  }
  for (const RowInfo& r : RowInfos()) {  // no stale rows: each names a key that exists and no card claims
    bool there = false;
    for (const auto& e : entries) there |= e.Id() == r.id;
    CHECK_MSG(there, r.id);
    const auto rest = UnclaimedIds(entries);
    CHECK_MSG(std::find(rest.begin(), rest.end(), std::string(r.id)) != rest.end(), r.id);
  }
  CHECK(AdvancedCategory("statusfx.repeat") == "fx");
  CHECK(AdvancedCategory("atmosphere.rain_chance") == "atmosphere");
  CHECK(AdvancedCategory("lighting.atmosphere_strength") == "atmosphere");
  CHECK(AdvancedCategory("dev.lua") == "advanced");
}
