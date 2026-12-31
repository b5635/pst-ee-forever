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
Target T(int32_t id, int hp, int max_hp, bool undead = false, double feet = 10, bool seen = true,
         Calling calling = Calling::Fighter) {
  Target t;
  t.id = id, t.hp = hp, t.max_hp = max_hp, t.undead = undead, t.feet = feet, t.seen = seen, t.calling = calling;
  return t;
}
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
  for (int g = 0; g < static_cast<int>(Group::Count); ++g) {
    bool has = false;
    for (int i = 0; i < kItemCount; ++i) has = has || kItems[i].group == static_cast<Group>(g);
    CHECK_MSG(has, std::to_string(g).c_str());
  }
  for (int i = 0; i < kItemCount; ++i) {
    CHECK(seen.insert(kItems[i].res).second);
    CHECK(FindItem(kItems[i].res) == i);
    if (i) CHECK(static_cast<int>(kItems[i].group) >= static_cast<int>(kItems[i - 1].group));  // the table's titles need it
    if (kItems[i].use == Use::Heal) CHECK(kItems[i].amount > 0);
    if (kItems[i].use == Use::Area) CHECK(kItems[i].radius > 0);
    if (kItems[i].use == Use::Embalm) CHECK(kItems[i].ally);
  }
  CHECK(FindItem("NOTHING") == -1);
  CHECK(It("PFEJAR") >= 0 && kItems[It("PFEJAR")].use == Use::Embalm && kItems[It("PFEJAR")].ally);
  CHECK(It("EMBCHRM") >= 0 && kItems[It("EMBCHRM")].use == Use::Embalm);
  CHECK(It("SPICE") >= 0 && kItems[It("SPICE")].use == Use::Heal);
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
  CHECK(Chance(It("CLOTCHRM"), 0, 200) == 39);   // the group is 65 at 200 %: the 100 is shared out in proportion
  CHECK(Chance(It("CLOTCHRM"), 0, 10) == 3);
  CHECK(Chance(It("HEARCHRM"), 0, 200) == 0);
  CHECK(Chance(It("CLOTCHRM"), 1, 100) == 40);
  CHECK(Chance(It("CLOTCHRM"), 1, 200) == 45 && Chance(It("BLOOCHRM"), 1, 200) == 17);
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
  for (Calling c : {Calling::Fighter, Calling::Mage, Calling::Priest}) {
    CHECK(GroupFits(Group::Healing, c));
    CHECK(GroupFits(Group::Tricks, c) && GroupFits(Group::Candies, c));
    CHECK(GroupFits(Group::Dustmen, c) && GroupFits(Group::Githzerai, c));
  }
  CHECK(GroupFits(Group::MageArmor, Calling::Mage) && !GroupFits(Group::Protection, Calling::Mage) && !GroupFits(Group::Might, Calling::Mage));
  CHECK(!GroupFits(Group::MageArmor, Calling::Priest) && !GroupFits(Group::Protection, Calling::Priest) && !GroupFits(Group::Might, Calling::Priest));
  CHECK(!GroupFits(Group::MageArmor, Calling::Fighter) && GroupFits(Group::Protection, Calling::Fighter) && GroupFits(Group::Might, Calling::Fighter));
}

TEST_CASE("enemy items: the Dustmen and Githzerai rolls are only theirs") {
  Person dustman = Thug();
  dustman.faction = kFactionDustmen;
  CHECK(GroupAllows(Group::Dustmen, dustman));
  CHECK(!GroupAllows(Group::Githzerai, dustman));
  dustman.faction = 0;
  CHECK(!GroupAllows(Group::Dustmen, dustman));
  Person gith = Thug();
  gith.race = kRaceGithzerai;
  CHECK(GroupAllows(Group::Githzerai, gith));
  CHECK(!GroupAllows(Group::Dustmen, gith));
  gith.race = 1;
  CHECK(!GroupAllows(Group::Githzerai, gith));
  // The ordinary rolls still follow class.
  Person mage = Thug();
  mage.cls = 1;
  CHECK(GroupAllows(Group::MageArmor, mage) && !GroupAllows(Group::Protection, mage));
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
  n = Hurt(9, 20);          // a smaller item first: the bandages and the needle
  n.held[It("BANDAGE")] = n.held[It("NEEDLE")] = n.held[It("CLOTCHRM")] = 1;
  CHECK(PickUse(n) == It("CLOTCHRM"));
  n.held[It("CLOTCHRM")] = 0;  // 11 missing: 9 fits too, the needle is the biggest
  CHECK(PickUse(n) == It("NEEDLE"));
  n = Hurt(4, 9);  // 5 missing: the 9 would be mostly wasted, the needle fits
  n.held[It("CLOTCHRM")] = n.held[It("NEEDLE")] = 1;
  CHECK(PickUse(n) == It("NEEDLE"));
}

TEST_CASE("enemy items: a hurt ally gets the heal before a healthier user") {
  Need n = Hurt(60, 60);
  n.held[It("CLOTCHRM")] = n.held[It("HEARCHRM")] = 1;
  n.allies.push_back(T(0x1234, 10, 60, false, 20));
  Plan p = Select(n);
  CHECK(p.item == It("HEARCHRM") && p.target == 0x1234);  // 50 missing: the heart
  n = Hurt(30, 60);  // the user is hurt too, the ally worse
  n.held[It("CLOTCHRM")] = n.held[It("HEARCHRM")] = 1;
  n.allies.push_back(T(0x1234, 10, 60, false, 20));
  p = Select(n);
  CHECK(p.item == It("HEARCHRM") && p.target == 0x1234);
  n.hp = n.max_hp = 60;
  n.allies[0] = T(0x1234, 30, 60, false, 20);  // half is not below half
  CHECK(Select(n).item == -1);
  n.allies[0] = T(0x1234, 10, 60, false, 200);  // too far
  CHECK(Select(n).item == -1);
  n.allies[0] = T(0x1234, 10, 60, false, 20, false);  // not in sight
  CHECK(Select(n).item == -1);
  n.allies[0] = T(0x1234, 10, 60, true, 20);  // the undead can be healed too
  CHECK(Select(n).target == 0x1234);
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

TEST_CASE("enemy items: a Strength charm goes to a fighter ally when a caster carries it") {
  Need n = Hurt(60, 60);
  n.held[It("KNOTCHRM")] = 1;
  n.calling = Calling::Mage;
  n.allies.push_back(T(0x400, 60, 60, false, 10, true, Calling::Fighter));
  Plan p = Select(n);
  CHECK(p.item == It("KNOTCHRM") && p.target == 0x400);
  n.calling = Calling::Fighter;
  CHECK(Select(n).target == -1);  // a fighter keeps it
  n.calling = Calling::Mage;
  n.allies[0].calling = Calling::Mage;  // no fighter to give it to
  CHECK(Select(n).target == -1);
  n.held[It("KNOTCHRM")] = 0;
  n.held[It("C_2211")] = 1;  // the Quivering Candy names only the user
  CHECK(Select(n).target == -1);
  n = Hurt(60, 60);
  n.held[It("BONECHRM")] = 1;
  n.calling = Calling::Mage;
  n.allies.push_back(T(0x400, 60, 60, false, 10, true, Calling::Fighter));
  CHECK(Select(n).target == -1);  // Bone Charm is used on the user only
}

TEST_CASE("enemy items: nobody gets what already runs on them") {
  // By the spell's name, whichever item (or caster) it came from.
  CHECK(GiftsOf({"SPWI211"}) == ((1u << It("KNOTCHRM")) | (1u << It("C_2211"))));
  CHECK(GiftsOf({"C_2211"}) == GiftsOf({"SPWI211"}));
  CHECK(GiftsOf({"PFEJAR"}) == ((1u << It("EMBCHRM")) | (1u << It("PFEJAR"))));
  CHECK(GiftsOf({"BONECHRM"}) == 1u << It("BONECHRM"));
  CHECK(GiftsOf({"CLOTCHRM", "SPWI999"}) == 0 && GiftsOf({}) == 0);
  // Itself: Strength from a candy, a charm left.
  Need n = Hurt(60, 60);
  n.held[It("KNOTCHRM")] = 1;
  CHECK(Select(n).item == It("KNOTCHRM"));
  n.has = GiftsOf({"C_2211"});
  CHECK(Select(n).item == -1);
  // A fighter who has it hands the charm on, to the nearest one without.
  n.allies.push_back(T(0x400, 60, 60, false, 10));
  n.allies.push_back(T(0x401, 60, 60, false, 20));
  CHECK(Select(n).target == 0x400);
  n.allies[0].has = GiftsOf({"SPWI211"});
  CHECK(Select(n).item == It("KNOTCHRM") && Select(n).target == 0x401);
  n.allies[1].has = GiftsOf({"SPWI211"});
  CHECK(Select(n).item == -1);
  // With a candy for itself the charm goes to the other one at once; alone it takes one and keeps one.
  n.has = 0, n.allies[0].has = 0, n.held[It("C_2211")] = 1;
  CHECK(Select(n).item == It("KNOTCHRM") && Select(n).target == 0x400);
  n.allies.clear();
  CHECK(Select(n).item == It("KNOTCHRM") && Select(n).target == -1);
  // Another blessing on it, a second protection of the other sort.
  n = Hurt(60, 60);
  n.held[It("C_1101")] = 1;
  n.has = GiftsOf({"SPPR101"});
  CHECK(Select(n).item == -1);
  n = Hurt(60, 60);
  n.held[It("BONECHRM")] = 1;
  n.has = GiftsOf({"ROCHCHRM"});
  CHECK(Select(n).item == -1);
  // Embalmed already; the other one isn't.
  n = Hurt(60, 60);
  n.held[It("EMBCHRM")] = 1;
  n.foes.push_back(T(0x300, 60, 60));
  n.undead.push_back(T(0x200, 2, 20, true));
  n.undead[0].has = GiftsOf({"PFEJAR"});
  CHECK(Select(n).item == -1);
  n.undead.push_back(T(0x201, 20, 20, true));
  CHECK(Select(n).target == 0x201);
  // Blind already: the next one of the party.
  n = Hurt(60, 60);
  n.held[It("TBCHRM")] = 1;
  n.foes.push_back(T(0x300, 60, 60, false, 5));
  n.foes[0].has = GiftsOf({"SPWI115"});
  CHECK(Select(n).item == -1);
  n.foes.push_back(T(0x301, 60, 60, false, 25));
  CHECK(Select(n).target == 0x301);
}

TEST_CASE("enemy items: a Dustman embalms the undead of the area, not the living") {
  Need n = Hurt(60, 60);
  n.held[It("EMBCHRM")] = 1;
  n.foes.push_back(T(0x300, 60, 60, false, 10));
  CHECK(Select(n).item == -1);  // nobody to embalm
  n.undead.push_back(T(0x200, 8, 20, true, 10));
  Plan p = Select(n);
  CHECK(p.item == It("EMBCHRM") && p.target == 0x200);
  n.undead.push_back(T(0x201, 2, 20, true, 15));  // the worse hurt one
  CHECK(Select(n).target == 0x201);
  n.foes.clear();  // not in a fight
  CHECK(Select(n).item == -1);
  n.held[It("EMBCHRM")] = 0;
  n.held[It("PFEJAR")] = 1;
  n.foes.push_back(T(0x300, 60, 60, false, 10));
  p = Select(n);
  CHECK(p.item == It("PFEJAR") && p.target == 0x201);
  n.undead.clear();
  n.allies.push_back(T(0x400, 8, 20));  // the living are not embalmed
  CHECK(Select(n).item == -1);
}

TEST_CASE("enemy items: tricks are used on the party, and Murk only where no ally stands") {
  Need n = Hurt(60, 60);
  n.held[It("ADDRTEAR")] = 1;
  Target f = T(0x300, 80, 80, false, 10);
  f.x = 160, f.y = 0;
  n.foes.push_back(f);
  Plan p = Select(n);
  CHECK(p.item == It("ADDRTEAR") && p.target == 0x300);
  n.foes[0].seen = false;
  CHECK(Select(n).item == -1);
  n = Hurt(60, 60);
  n.held[It("TBCHRM")] = 1;
  n.foes.push_back(f);
  p = Select(n);
  CHECK(p.item == It("TBCHRM") && p.target == 0x300);
  n = Hurt(60, 60);
  n.held[It("MURK")] = 1;
  n.x = 0, n.y = 0;
  Target far = T(0x301, 80, 80, false, 30);
  far.x = 480, far.y = 0;
  n.foes.push_back(far);
  p = Select(n);
  CHECK(p.item == It("MURK") && p.target == 0x301);
  Target second = T(0x302, 80, 80, false, 37.5);
  second.x = 600, second.y = 0;  // 7.5 ft from the first: both fit in its 30 ft area
  n.foes.push_back(second);
  Target alone = T(0x303, 80, 80, false, 81.25);
  alone.x = 1300, alone.y = 0;  // would catch only itself
  n.foes.push_back(alone);
  p = Select(n);
  CHECK(p.item == It("MURK") && p.target == 0x301);  // two at once beats one, and is nearer than 0x302
}

TEST_CASE("enemy items: the candies make sense in a fight") {
  Need n = Hurt(60, 60);
  n.held[It("C_1101")] = 1;  // Blessed Candy: Blessing, from the user on its side
  Plan p = Select(n);
  CHECK(p.item == It("C_1101") && p.target == -1);
  n = Hurt(60, 60);
  n.held[It("C_1301")] = 1;  // Mechanus Candy: no good on oneself
  CHECK(Select(n).item == -1);
  n = Hurt(60, 60);
  n.held[It("C_2114")] = 1;  // Frosty Mint Candy: Friends, nothing in a fight
  CHECK(Select(n).item == -1);
  n = Hurt(60, 60);
  n.held[It("C_1106")] = 1;  // Holy Candy: Protection from Evil
  CHECK(Select(n).item == It("C_1106"));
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
  const TableRow bandage = TableRowAt(1, 100);
  CHECK(bandage.text == "Bandages (heals 3)" && bandage.cell[0] == "20%" && bandage.cell[1] == "10%" && bandage.cell[2] == "-");
  CHECK(TableRowAt(1, 200).cell[0] == "30%");
  const TableRow adders = TableRowAt(16, 100);
  CHECK(adders.text == "Adder's Tear (the spell Adder's Kiss)" && adders.cell[0] == "10%" && adders.cell[3] == "25%");
  CHECK(TableRowAt(kTableRows - 1, 100).text == "Whispering Flask (heals 8, the spell Aid)");
  CHECK(BandText(0) == "1-2" && BandText(1) == "3-5" && BandText(2) == "6-8" && BandText(3) == "9+");
}

TEST_CASE("enemy items: a card on the Gameplay page with the switch, both sliders and the table") {
  CHECK(pstf::FeaturesOf("foeitems").empty());  // the page of its own is gone
  const pstf::Feature* card = nullptr;
  for (const auto* f : pstf::FeaturesOf("gameplay"))
    if (std::string(f->id) == kKeyOn) card = f;
  CHECK(card != nullptr);
  if (!card) return;
  CHECK(HasTable(card->id));
  CHECK(pstf::AdvancedCategory(kKeyChance) == "gameplay" && pstf::AdvancedCategory(kKeyRecover) == "gameplay");
  std::set<std::string> keys;
  for (const auto& t : card->tune) keys.insert(t.id);
  CHECK(keys.count(kKeyChance) && keys.count(kKeyRecover));
  CHECK(pstf::OptionValueName(kKeyRecover, 0) == "Never" && pstf::OptionValueName(kKeyRecover, 25).empty());
}
