// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for [gameplay] enemy_items (src/core/foe_items.h): who carries what, how often, what is left and when it is used.
#include <cmath>
#include <set>
#include <string>

#include "core/foe_items.h"
#include "core/options_catalog.h"
#include "mini_test.h"
#include "modules/tbc/party_ai.h"

using namespace pstf::foe;

namespace {
Person Thug() {
  Person p;
  p.general = 1, p.race = 1, p.anim = 0xF006, p.cls = 2, p.ea = 128, p.max_hp = 14, p.level = 2, p.alive = true;
  return p;
}
Need Hurt(int hp, int max_hp, bool near = true) {
  Need n;
  n.hp = hp, n.max_hp = max_hp, n.foe_near = near;
  return n;
}
int It(const char* res) { return FindItem(res); }
}  // namespace

TEST_CASE("enemy items: people carry them; ghouls, undead, fiends, rats, animals, constructs and monsters do not") {
  CHECK(CanCarry(Thug()));
  for (int race : {1, 2, 29, 30, 63, 64, 73}) {  // human, aasimar, githyanki, githzerai, Thokola, tiefling, bariaur
    Person p = Thug();
    p.race = race;
    CHECK(CanCarry(p));
  }
  for (int race : {27, 69, 70, 10, 11, 15, 16, 17, 18, 44, 52, 3, 4, 5, 7, 9, 21, 31, 39, 46, 49, 62, 0, -1}) {
    Person p = Thug();
    p.race = race;
    CHECK_MSG(!CanCarry(p), std::to_string(race).c_str());
  }
  for (int general : {2, 3, 4, 255, 0, -1}) {  // animal, dead, undead (zombie workers are HUMAN), monster
    Person p = Thug();
    p.general = general;
    CHECK_MSG(!CanCarry(p), std::to_string(general).c_str());
  }
}

TEST_CASE("enemy items: not the party and its allies, not the dead, not the story's own figures") {
  Person p = Thug();
  p.party = true;
  CHECK(!CanCarry(p));
  p = Thug(), p.ea = 4;  // ALLY
  CHECK(!CanCarry(p));
  p = Thug(), p.alive = false;
  CHECK(!CanCarry(p));
  p = Thug(), p.max_hp = 10000;  // Trias, the last Transcendent One, plot guards
  CHECK(!CanCarry(p));
  for (int anim : {0xF041, 0xF044, 0xF060, 0xF061, 0xF024, 0xF027, 0xF002, 0xF00D}) {
    p = Thug(), p.anim = anim;
    CHECK(!CanCarry(p));
  }
}

TEST_CASE("enemy items: a neutral with a fighting class is given its items beforehand, townsfolk only as enemies") {
  Person p = Thug();
  CHECK(MayStock(p));
  p.cls = kNoClass;
  CHECK(CanCarry(p) && !MayStock(p));
  p.ea = 255;
  CHECK(MayStock(p));
}

TEST_CASE("enemy items: every row is a real item, a group never adds up to more than 100 %, at any setting") {
  std::set<std::string> seen;
  for (int i = 0; i < kItemCount; ++i) {
    CHECK(seen.insert(kItems[i].res).second);
    CHECK(FindItem(kItems[i].res) == i);
    if (i) CHECK(static_cast<int>(kItems[i].group) >= static_cast<int>(kItems[i - 1].group));  // the table's titles need it
  }
  CHECK(FindItem("NOTHING") == -1);
  for (int scale = 0; scale <= 200; scale += 10)
    for (int band = 0; band < kBands; ++band)
      for (int g = 0; g < static_cast<int>(Group::Count); ++g) {
        int sum = 0;
        for (int i = 0; i < kItemCount; ++i)
          if (kItems[i].group == static_cast<Group>(g)) sum += Chance(i, band, scale);
        CHECK(sum <= 100);
        if (!scale) CHECK(sum == 0);
      }
}

TEST_CASE("enemy items: a stronger enemy carries stronger things") {
  CHECK(BandOf(1) == 0 && BandOf(2) == 0 && BandOf(3) == 1 && BandOf(5) == 1 && BandOf(6) == 2 && BandOf(8) == 2 && BandOf(9) == 3 &&
        BandOf(25) == 3);
  double worth[kBands] = {};
  for (int b = 0; b < kBands; ++b)
    for (int i = 0; i < kItemCount; ++i)
      if (kItems[i].group == Group::Healing) worth[b] += kItems[i].amount * Chance(i, b, 100) / 100.0;
  CHECK(worth[0] < worth[1] && worth[1] < worth[2] && worth[2] < worth[3]);
  CHECK(Chance(It("CLOTCHRM"), 0, 100) == 25);
  CHECK(Chance(It("CLOTCHRM"), 0, 200) == 50);
  CHECK(Chance(It("CLOTCHRM"), 0, 10) == 3);
  CHECK(Chance(It("HEARCHRM"), 0, 200) == 0);
  // level 6 to 8 at 200 %: 40 + 80 + 30 would be 150, so the 100 is shared out in the same proportion
  CHECK(Chance(It("CLOTCHRM"), 2, 200) == 26 && Chance(It("BLOOCHRM"), 2, 200) == 53 && Chance(It("HEARCHRM"), 2, 200) == 20);
}

TEST_CASE("enemy items: the die gives each item exactly as often as the table says") {
  for (int scale : {10, 100, 150, 200})
    for (int band = 0; band < kBands; ++band) {
      int got[kItemCount] = {}, want = 0, have = 0;
      for (int g = 0; g < static_cast<int>(Group::Count); ++g)
        for (int d = 1; d <= 100; ++d)
          if (const int i = RollItem(static_cast<Group>(g), band, scale, d); i >= 0) ++got[i];
      for (int i = 0; i < kItemCount; ++i) {
        want += Chance(i, band, scale), have += got[i];
        CHECK(got[i] == Chance(i, band, scale));
      }
      CHECK(want == have);
    }
}

TEST_CASE("enemy items: mages carry a candy of Armor and no charm of protection or strength, priests only heal") {
  CHECK(CallingOf(1) == Calling::Mage && CallingOf(14) == Calling::Mage && CallingOf(3) == Calling::Priest);
  CHECK(CallingOf(2) == Calling::Fighter && CallingOf(4) == Calling::Fighter && CallingOf(7) == Calling::Fighter &&
        CallingOf(kNoClass) == Calling::Fighter);
  for (Calling c : {Calling::Fighter, Calling::Mage, Calling::Priest}) CHECK(GroupFits(Group::Healing, c));
  CHECK(GroupFits(Group::MageArmor, Calling::Mage) && !GroupFits(Group::Protection, Calling::Mage) && !GroupFits(Group::Might, Calling::Mage));
  CHECK(!GroupFits(Group::MageArmor, Calling::Priest) && !GroupFits(Group::Protection, Calling::Priest) && !GroupFits(Group::Might, Calling::Priest));
  CHECK(!GroupFits(Group::MageArmor, Calling::Fighter) && GroupFits(Group::Protection, Calling::Fighter) && GroupFits(Group::Might, Calling::Fighter));
}

TEST_CASE("enemy items: 25 % of the leftovers can be taken by default, none at 0, all at 100") {
  int n = 0, none = 0, all = 0;
  for (int d = 1; d <= 100; ++d) n += CanRecover(d, kDefaultRecover), none += CanRecover(d, 0), all += CanRecover(d, 100);
  CHECK(n == 25 && none == 0 && all == 100);
}

TEST_CASE("enemy items: it heals below half its hit points, with what isn't wasted") {
  Need n = Hurt(30, 60);
  n.held[It("CLOTCHRM")] = n.held[It("HEARCHRM")] = 1;
  CHECK(PickUse(n) == -1);  // half is not below half
  n.hp = 29;                // 31 missing: the big one
  CHECK(PickUse(n) == It("HEARCHRM"));
  n = Hurt(9, 20);          // 11 missing: 27 would be mostly wasted
  n.held[It("CLOTCHRM")] = n.held[It("HEARCHRM")] = 1;
  CHECK(PickUse(n) == It("CLOTCHRM"));
  n.held[It("CLOTCHRM")] = 0;  // but it uses what it has
  CHECK(PickUse(n) == It("HEARCHRM"));
  n = Hurt(2, 6);           // a level 1 thug
  n.held[It("CLOTCHRM")] = 1;
  CHECK(PickUse(n) == It("CLOTCHRM"));
  n = Hurt(1, 3);           // a rat of a man: nothing to gain
  n.held[It("CLOTCHRM")] = 1;
  CHECK(PickUse(n) == -1);
  n = Hurt(0, 60);          // down
  n.held[It("CLOTCHRM")] = 1;
  CHECK(PickUse(n) == -1);
}

TEST_CASE("enemy items: protection first, then strength, each once, and only with an enemy close") {
  Need n = Hurt(60, 60);
  n.held[It("BONECHRM")] = 3, n.held[It("KNOTCHRM")] = 1, n.held[It("CLOTCHRM")] = 1;
  CHECK(PickUse(n) == It("BONECHRM"));
  n.active = 1u << static_cast<int>(Group::Protection);
  CHECK(PickUse(n) == It("KNOTCHRM"));
  n.active |= 1u << static_cast<int>(Group::Might);
  CHECK(PickUse(n) == -1);
  n.active = 0, n.foe_near = false;
  CHECK(PickUse(n) == -1);
  n.foe_near = true, n.held[It("ROCHCHRM")] = 1;
  CHECK(PickUse(n) == It("ROCHCHRM"));  // the stronger of two of a kind
  n = Hurt(20, 60);                     // hurt and nothing to heal with: it fights on
  n.held[It("BONECHRM")] = 1;
  CHECK(PickUse(n) == -1);
}

TEST_CASE("enemy items: the amounts are the ones the party's own AI counts with") {
  for (const Item& it : kItems) {
    const pstf::tbc::ai::Ability* a = pstf::tbc::ai::Find(it.res);
    if (!a || !it.amount) continue;
    CHECK_MSG(static_cast<int>(std::lround(a->base)) == it.amount, it.res);
  }
}

TEST_CASE("enemy items: the options' table has a title for each group and one line per item, with the slider's chances") {
  int heads = 0, items = 0;
  for (int r = 0; r < kTableRows; ++r) {
    const TableRow row = TableRowAt(r, 100);
    CHECK(!row.text.empty());
    if (row.head) {
      ++heads;
      CHECK(row.cell[0].empty());
    } else {
      ++items;
      for (const std::string& c : row.cell) CHECK(c == "-" || c.back() == '%');
    }
  }
  CHECK(heads == static_cast<int>(Group::Count) && items == kItemCount);
  CHECK(TableRowAt(0, 100).head);
  const TableRow clot = TableRowAt(1, 100);
  CHECK(clot.text == "Clot Charm (heals 9)" && clot.cell[0] == "25%" && clot.cell[1] == "40%" && clot.cell[3] == "-");
  CHECK(TableRowAt(1, 200).cell[0] == "50%");
  CHECK(BandText(0) == "1-2" && BandText(1) == "3-5" && BandText(2) == "6-8" && BandText(3) == "9+");
}

TEST_CASE("enemy items: one page of its own with the switch, both sliders and the table") {
  const auto fs = pstf::FeaturesOf("foeitems");
  CHECK(fs.size() == 1);
  if (fs.empty()) return;
  CHECK(std::string(fs[0]->id) == kKeyOn && HasTable(fs[0]->id));
  std::set<std::string> keys;
  for (const auto& t : fs[0]->tune) keys.insert(t.id);
  CHECK(keys.count(kKeyChance) && keys.count(kKeyRecover));
  CHECK(pstf::OptionValueName(kKeyRecover, 0) == "Never" && pstf::OptionValueName(kKeyRecover, 25).empty());
}
