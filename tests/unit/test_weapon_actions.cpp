// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for [gameplay] weapon_actions (src/modules/tbc/weapon_actions.h): which weapon gives what, uses, damage, whom Cleave
// and Piercing Shot strike at, bleeding, the AI's choice, and the look of the hits (strike_fx.h).
#include <set>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}
#include "core/bleeding.h"
#include "core/foe_items.h"
#include "core/options_catalog.h"
#include "mini_test.h"
#include "modules/gore/gore_logic.h"
#include "modules/tbc/bar_uses.h"
#include "modules/tbc/hud.h"
#include "modules/tbc/strike_fx.h"
#include "modules/tbc/turn_sync.h"
#include "modules/tbc/weapon_actions.h"

using namespace pstf;
using namespace pstf::tbc;

namespace {
WeaponSeen Held(const char* res, int type, bool person = true) {
  WeaponSeen w;
  w.res = res, w.type = type, w.person = person;
  return w;
}
Economy Fresh() { return Economy(31.0, 51, true); }
}  // namespace

TEST_CASE("weapon actions: the table is in the enum's order, every action has its texts, icon and sounds") {
  CHECK(kActCount == 13);
  std::set<std::string> ids, icons;
  for (int i = 0; i < kActCount; ++i) {
    const ActRule& r = kActs[i];
    CHECK(static_cast<int>(r.act) == i + 1);
    CHECK(RuleOf(r.act) == &r && ActNamed(r.id) == r.act);
    CHECK(std::string(ActLabel(r.act)).size() > 3 && std::string(Tx(r.desc)).size() > 20);
    ids.insert(r.id), icons.insert(r.icon);
    CHECK(std::string(r.icon).size() <= 8);
    for (const char* s : {r.start, r.loose, r.land}) CHECK(!*s || NetSoundName(s));  // so the other PCs play it too
    CHECK(*r.start);
  }
  CHECK(static_cast<int>(ids.size()) == kActCount && static_cast<int>(icons.size()) == kActCount);
  CHECK(!RuleOf(WeaponAct::None) && ActNamed("trip") == WeaponAct::None && ActNamed("") == WeaponAct::None);
  CHECK(std::string(ActName(WeaponAct::None)) == "none");
}

TEST_CASE("weapon actions: the blow's sound ends the whoosh of the wind-up, nothing else does") {
  for (const char* s : {"PFSNDCLV", "PFSNDMAI", "PFSNDMTY", "PFSNDCNC", "PFSNDSUN", "PFSNDFBL"}) CHECK_MSG(EndsWindup(s), s);
  for (const char* s : {"PFSNDTRP", "PFSNDPUL", "PFSNDSHT", "PFSNDBLK", "PFSNDRUN", ""}) CHECK_MSG(!EndsWindup(s), s);
}
TEST_CASE("weapon actions: the weapon in hand decides") {
  CHECK(KindOf(Held("AXE", 0x19)) == WeaponKind::Axe);
  CHECK(KindOf(Held("HAMMER", 0x15)) == WeaponKind::Hammer);
  CHECK(KindOf(Held("CLUB", 0x11)) == WeaponKind::Mace);
  CHECK(KindOf(Held("KARACH", 0x13)) == WeaponKind::Blade);
  CHECK(KindOf(Held("GSKELSW", 0x39)) == WeaponKind::Blade);
  CHECK(KindOf(Held("DAGGER", 0x10)) == WeaponKind::Edged);
  for (const char* w : {"PUNCHDAG", "ANNAHDAG", "EPUNCH", "MOOPUNCH", "SMALLSWD", "UMEI"}) CHECK(KindOf(Held(w, 0x1C)) == WeaponKind::Edged);
  // the knuckles pierce and Grace's touch slashes in their files; they are fists all the same
  for (const char* w : {"FIST", "FISTIRON", "KNUCKLES", "IRON1", "SPKGAUNT", "RENDING", "GTOUCH", "GKISS"})
    CHECK(KindOf(Held(w, 0x1C)) == WeaponKind::Fist);
  CHECK(KindOf(Held("FIST", 0x1C, false)) == WeaponKind::None);  // a beast's paws
  CHECK(KindOf(Held("ZFIST", 0x1C)) == WeaponKind::None);        // a zombie's
  CHECK(KindOf(Held("", -1)) == WeaponKind::Fist);
  CHECK(KindOf(Held("", -1, false)) == WeaponKind::None);
  WeaponSeen thrown = Held("DAGGER", 0x10);
  thrown.ranged = true;
  CHECK(KindOf(thrown) == WeaponKind::None);
  WeaponSeen w = Held("MBITE", 0x29);
  w.specific = kSpecificMorte;
  CHECK(KindOf(w) == WeaponKind::Morte);
  w = Held("NORDXBOW", 0x1B), w.specific = kSpecificNordom, w.ranged = true;
  CHECK(KindOf(w) == WeaponKind::Nordom);
  w = Held("IGNUSFI", 0x1C), w.specific = kSpecificIgnus, w.ranged = true;
  CHECK(KindOf(w) == WeaponKind::Ignus);
}

TEST_CASE("weapon actions: creatures claw, bite or slam") {
  const auto beast = [](int anim, const char* res, int type, int damage, int general = 255, int race = 100) {
    WeaponSeen w = Held(res, type, false);
    w.anim = anim, w.damage = damage, w.general = general, w.race = race;
    return KindOf(w);
  };
  using K = WeaponKind;
  // the engine's bare fists crush: the body says how it really strikes
  CHECK(beast(0xF008, "FIST", 0x1C, 2) == K::Bite);    // cranium rat
  CHECK(beast(0xF043, "", -1, 0) == K::Claw);          // trelon
  CHECK(beast(0xF022, "FIST", 0x1C, 2) == K::Slam);    // gronk
  CHECK(beast(0xF046, "VARGBITE", 0x1C, 1) == K::Bite);
  // a creature weapon of its own decides where the body can do it
  CHECK(beast(0xF048, "RATCLAW", 0x1C, 1) == K::Bite);  // a wererat with teeth
  CHECK(beast(0xF048, "RATCLAW", 0x1C, 3) == K::Claw);
  CHECK(beast(0xF022, "ANY", 0x1C, 3) == K::Slam);      // a gronk has no claws
  CHECK(beast(0xF000, "INVSWD", 0x13, 3) == K::Claw);   // an abishai's hidden sword is its claws
  CHECK(beast(0xF01E, "", -1, 0, 1) == K::Claw);        // the files call the glabrezu a humanoid
  // no undead but ghouls, no humanoids, nobody shooting
  CHECK(beast(0xF01A, "FIST", 0x1C, 2, 4, 27) == K::Claw);
  CHECK(beast(0xF04B, "ZFIST", 0x1C, 2, 4, 56) == K::None);
  CHECK(beast(0xF03C, "FIST", 0x1C, 2, 4, 56) == K::None);
  CHECK(beast(0xF039, "SHADOW1", 0x1C, 3, 255) == K::None);
  CHECK(beast(0xF00C, "FIST", 0x1C, 2, 1) == K::None);  // dabus
  CHECK(beast(0xF03C, "AXE", 0x19, 3, 4, 56) == K::Axe);
  WeaponSeen shot = Held("MODBOLT", 0x1F, false);
  shot.anim = 0xF02D, shot.general = 255, shot.ranged = true;
  CHECK(KindOf(shot) == K::None);
  // a mod's creature: only its own creature weapon tells
  CHECK(beast(0xE500, "WOLFBITE", 0x1C, 1) == K::Bite);
  CHECK(beast(0xE500, "OGREFIST", 0x1C, 2) == K::Slam);
  CHECK(beast(0xE500, "FIST", 0x1C, 2) == K::None);
  CHECK(beast(0xE500, "", -1, 0) == K::None);
  CHECK(beast(0xE500, "SWORD", 0x13, 3) == K::Blade);
  // every row's usual attack is one its body can do, and no body stands twice
  std::set<int> seen;
  for (const BeastBody& b : kBeasts) {
    CHECK(seen.insert(b.section).second);
    CHECK((b.usual == K::Claw ? b.claws : b.usual == K::Bite ? b.bites : b.slams));
  }
}

TEST_CASE("weapon actions: a creature has one action, its uses go by its hit points") {
  using K = WeaponKind;
  CHECK((ActsOf(K::Claw) == std::array<WeaponAct, 2>{WeaponAct::Rend, WeaponAct::None}));
  CHECK((ActsOf(K::Bite) == std::array<WeaponAct, 2>{WeaponAct::Chomp, WeaponAct::None}));
  CHECK((ActsOf(K::Slam) == std::array<WeaponAct, 2>{WeaponAct::MightyStrike, WeaponAct::None}));
  // Brutal Slam is Mighty Strike under another name
  CHECK(std::string(ActLabel(WeaponAct::MightyStrike, K::Slam)) == "Brutal Slam" && std::string(ActLabel(WeaponAct::MightyStrike, K::Hammer)) == "Mighty Strike");
  CHECK(std::string(ActLabel(WeaponAct::Chomp, K::Slam)) == "Chomp");
  const std::vector<std::pair<int, int>> want = {{1, 0}, {14, 0}, {15, 1}, {34, 1}, {35, 2}, {59, 2}, {60, 3}, {400, 3}};
  for (K k : {K::Claw, K::Bite, K::Slam})
    for (const auto& [hp, uses] : want) CHECK(UsesFor(k, hp) == uses);
  CHECK(UsesFor(K::Axe, 5) == 2 && UsesFor(K::Fist, 200) == 2 && UsesFor(K::Morte, 200) == 2);
  ActUses u;
  u.max = UsesFor(K::Claw, 80);
  for (int left = 3; left > 0; --left) {
    CHECK(u.Left(WeaponAct::Rend) == left);
    u.Spend(WeaponAct::Rend);
  }
  CHECK(u.Left(WeaponAct::Rend) == 0);
  std::array<ActView, 2> v{};
  v[0].target_hp = 50, v[0].hit = 0.8;
  CHECK(ChooseAct(K::Claw, ActUses{}, v, 0) == WeaponAct::Rend);
  CHECK(ChooseAct(K::Claw, u, v, 0) == WeaponAct::None);
}

TEST_CASE("weapon actions: two for each kind, as asked for") {
  using A = WeaponAct;
  using K = WeaponKind;
  const std::vector<std::pair<K, std::array<A, 2>>> want = {
      {K::Axe, {A::Cleave, A::Lacerate}},          {K::Hammer, {A::MightyStrike, A::ConcussiveBlow}},
      {K::Mace, {A::SunderArmor, A::ConcussiveBlow}}, {K::Blade, {A::Cleave, A::MightyStrike}},
      {K::Edged, {A::PreciseStrike, A::Lacerate}}, {K::Fist, {A::Flurry, A::ConcussiveBlow}},
      {K::Ignus, {A::Flare, A::FireBlast}},        {K::Morte, {A::Chomp, A::Rend}},
      {K::Nordom, {A::SteadyShot, A::PiercingShot}}};
  for (const auto& [k, acts] : want) CHECK(ActsOf(k) == acts && HasAct(k, acts[0]) && HasAct(k, acts[1]));
  CHECK(Shoots(2) && Shoots(4) && !Shoots(1));  // Nordom holds a launcher, his bolts are the ranged item
  CHECK(!HasAct(K::Axe, A::MightyStrike) && !HasAct(K::None, A::None));
  // the numbers of the request
  CHECK(ActThac0(A::PreciseStrike) == -2 && ActThac0(A::SteadyShot) == -2 && ActThac0(A::Flurry) == kFlurryThac0 && kFlurryThac0 == 2);
  CHECK(RuleOf(A::Cleave)->others == 3 && RuleOf(A::PiercingShot)->others == 2);
  CHECK(RuleOf(A::Lacerate)->bleed == 2 && RuleOf(A::Lacerate)->rounds == 2 && RuleOf(A::Lacerate)->save == kSaveDeath);
  CHECK(RuleOf(A::Rend)->bleed == 1 && RuleOf(A::Rend)->rounds == 2 && RuleOf(A::Rend)->save == 0);
  CHECK(RuleOf(A::ConcussiveBlow)->param1 == -2 && RuleOf(A::ConcussiveBlow)->rounds == 2);
  CHECK(RuleOf(A::SunderArmor)->param1 == -1 && RuleOf(A::SunderArmor)->opcode == kOpAc && RuleOf(A::SunderArmor)->rounds == 2);
  CHECK(RuleOf(A::Flare)->param1 == -1 && RuleOf(A::Flare)->rounds == 3 && RuleOf(A::Flare)->save == kSaveSpell);
  CHECK(RuleOf(A::FireBlast)->save == kSaveSpell);
  // the sounds: Cleave's comes hit or miss, Piercing Shot's with every hit, Nordom draws and looses
  CHECK(std::string(RuleOf(A::Cleave)->loose) == kSoundCleave && !*RuleOf(A::Cleave)->land);
  CHECK(std::string(RuleOf(A::PiercingShot)->land) == kSoundCleave && std::string(RuleOf(A::PiercingShot)->start) != kSoundWindup);
  // Ignus: the fireball as he throws (the user's call), hit or miss, and nothing more when it lands
  for (A a : {A::Flare, A::FireBlast}) CHECK(std::string(RuleOf(a)->start) == kSoundWindup && std::string(RuleOf(a)->loose) == kSoundFire && !*RuleOf(a)->land);
  for (A a : {A::MightyStrike, A::Chomp, A::PreciseStrike, A::Flurry, A::SteadyShot}) CHECK(std::string(RuleOf(a)->land) == kSoundMighty);
}

TEST_CASE("weapon actions: each has its own two uses, and the savegame's number gives them back") {
  ActUses u;
  CHECK(u.Left(WeaponAct::Cleave) == 2 && u.Pack() == 0 && u.Left(WeaponAct::None) == 0);
  u.Spend(WeaponAct::Cleave);
  CHECK(u.Left(WeaponAct::Cleave) == 1 && u.Left(WeaponAct::Lacerate) == 2);  // per action, not together
  u.Spend(WeaponAct::Cleave), u.Spend(WeaponAct::Cleave);
  CHECK(u.Left(WeaponAct::Cleave) == 0);
  u.Spend(WeaponAct::PiercingShot);
  const ActUses back = ActUses::Unpack(u.Pack());
  CHECK(back.used == u.used && u.Pack() > 0);
  CHECK(ActUses::Unpack(-1).Left(WeaponAct::Rend) == 0);  // a broken number: spent, never more than two
  CHECK(UsesVariable("Dakkon") == "PFWA_DAKKON" && UsesVariable("Fall-from-Grace") == "PFWA_FALLFROMGRACE");
  CHECK(UsesVariable("None").empty() && UsesVariable("").empty() && UsesVariable("'").empty());
  CHECK(UsesVariable(std::string(60, 'x')).size() <= 32);
}

TEST_CASE("weapon actions: a rest is eight hours at once in the same place, waiting is not") {
  CHECK(RestedBetween(1000, 1000 + 8 * kHourTicks, true));
  CHECK(!RestedBetween(1000, 1000 + 4 * kHourTicks, true));   // [menu] wait_instead at most
  CHECK(!RestedBetween(1000, 1000 + 8 * kHourTicks, false));  // a journey
  CHECK(!RestedBetween(50000, 1000, true));                   // an older savegame
}

TEST_CASE("weapon actions: armed before the attack, given up by a second click, never together with Trip") {
  Economy e = Fresh();
  Stance s;
  CHECK(!ToggleAct(e, &s, WeaponAct::Cleave, false, 2) && !ToggleAct(e, &s, WeaponAct::Cleave, true, 0));
  CHECK(ToggleAct(e, &s, WeaponAct::Cleave, true, 2) && s.act == WeaponAct::Cleave && s.Armed());
  CHECK(ToggleAct(e, &s, WeaponAct::Lacerate, true, 2) && s.act == WeaponAct::Lacerate);  // the last one counts
  CHECK(ToggleAct(e, &s, WeaponAct::Lacerate, true, 2) && !s.Armed());
  CHECK(ToggleAct(e, &s, WeaponAct::Cleave, true, 1) && ToggleTrip(e, &s, true));
  CHECK(s.takedown == Takedown::Trip && s.act == WeaponAct::None);
  CHECK(ToggleAct(e, &s, WeaponAct::Cleave, true, 1) && s.takedown == Takedown::None);
  CHECK(!ArmKnockdown(e, &s, true));
  Stance b = s;
  Economy eb = e;
  CHECK(ApplyBlock(&eb, &b, true, 2) && !b.Armed());
  NewTurn(&s);
  CHECK(!s.Armed());  // an armed action does not wait for the next turn
  e.action_used = true;
  CHECK(!ToggleAct(e, &s, WeaponAct::Cleave, true, 2));
  Stance prone;
  prone.prone = true;
  CHECK(!ToggleAct(Fresh(), &prone, WeaponAct::Cleave, true, 2));
}

TEST_CASE("weapon actions: damage halves, takes the better roll or grows") {
  CHECK(Halved(9) == 4 && Halved(1) == 1 && Halved(0) == 0);
  CHECK(ActDamage(WeaponAct::Cleave, 9, 0, 0) == 4 && ActDamage(WeaponAct::PiercingShot, 1, 0, 0) == 1);
  CHECK(ActDamage(WeaponAct::MightyStrike, 5, 8, 8) == 8 && ActDamage(WeaponAct::MightyStrike, 8, 5, 5) == 8);
  CHECK(ActDamage(WeaponAct::Chomp, 5, 3, 3) == 8);
  CHECK(ActDamage(WeaponAct::Lacerate, 5, 9, 9) == 5 && ActDamage(WeaponAct::None, 5, 9, 9) == 5);
  Blow b;
  b.dice = 2, b.sides = 6, b.bonus = 3;
  CHECK(RollBlow(b, false, [](int n) { return n; }) == 15 && RollBlow(b, true, [](int) { return 1; }) == 10);
  CHECK(b.Average() == 10.0);
  b.dice = 1, b.sides = 2, b.bonus = -4;
  CHECK(RollBlow(b, false, [](int) { return 1; }) == 1);
  CHECK(StrengthDamage(9, 0) == 0 && StrengthDamage(16, 0) == 1 && StrengthDamage(18, 0) == 2 && StrengthDamage(18, 50) == 3 &&
        StrengthDamage(18, 100) == 6 && StrengthDamage(19, 0) == 7 && StrengthDamage(25, 0) == 14 && StrengthDamage(3, 0) == -1);
}

TEST_CASE("weapon actions: Cleave takes the three closest to the target the weapon reaches") {
  // cells of 16 x 12 px; two people reach each other from 3 cells (personal space 3)
  const int reach = ReachCells(kMeleeRangeField, 3, 3);
  CHECK(reach == 3);
  const auto at = [&](int32_t id, int cx, int cy) { return ActFoe{id, 1600 + 16 * cx, 1200 + 12 * cy, reach}; };
  const ActFoe target = at(1, 2, 0);  // the attacker stands at 1600,1200
  CHECK(CleaveOthers(1600, 1200, target, {at(2, 0, 3), at(3, 3, 1), at(4, 2, -2), at(5, -3, 0), target}, 3) == (std::vector<int32_t>{3, 4, 2}));
  // right behind or beside the target, but farther than the weapon reaches
  CHECK(CleaveOthers(1600, 1200, target, {at(6, 4, 0), at(7, 5, 1), at(8, 2, 4)}, 3).empty());
  // aimed from afar: from where it will stand, 3 cells from the target on this side
  CHECK(SwingSpot(1600, 1200, target) == (std::pair<int, int>{1600, 1200}));
  const ActFoe far_one = at(1, 20, 0);
  const auto spot = SwingSpot(1600, 1200, far_one);
  CHECK(InReach(spot.first, spot.second, far_one.x, far_one.y, reach) && !InReach(spot.first - 17, spot.second, far_one.x, far_one.y, reach));
  CHECK(CleaveOthers(1600, 1200, far_one, {at(2, 18, 2), at(3, 22, 0)}, 3) == (std::vector<int32_t>{2}));
}

TEST_CASE("weapon actions: Piercing Shot takes whoever stands in the line, the first it meets first") {
  const ActFoe target{9, 1000 + 16 * 20, 1000};
  const std::vector<ActFoe> foes = {{3, 1000 + 16 * 12, 1000 + 12}, {2, 1000 + 16 * 5, 1000 - 6}, {4, 1000 + 16 * 10, 1000 + 12 * 4},
                                    {5, 1000 - 16 * 4, 1000}, {6, 1000 + 16 * 25, 1000}, {7, 1000 + 16 * 15, 1000}, target};
  // 4 stands beside the line, 5 behind Nordom, 6 behind the target
  CHECK(PierceOthers(1000, 1000, target, foes, 2) == (std::vector<int32_t>{2, 3}));
  CHECK(PierceOthers(1000, 1000, target, foes, 9) == (std::vector<int32_t>{2, 3, 7}));
  CHECK(PierceOthers(target.x, target.y, target, foes, 2).empty());
}

TEST_CASE("weapon actions: a wound bleeds at the start of the next two rounds, a second one does not add up") {
  Bleeding b;
  CHECK(b.TurnStart() == 0);
  b.Wound(2, 2, 7);
  CHECK(b.TurnStart() == 2 && b.TurnStart() == 2 && b.TurnStart() == 0);
  b.Wound(2, 2, 7);
  b.Wound(1, 2, 8);  // Rend on a Lacerate
  CHECK(b.damage == 2 && b.source == 7);
  CHECK(b.TurnStart() == 2);
  b.Wound(2, 2, 9);
  CHECK(b.rounds == 2);
  // the drips: at full health too, and always more than without the wound
  CHECK(gore::WoundDripRate(100, 100, false) == 0.0f && gore::WoundDripRate(100, 100, true) >= 3.0f);
  CHECK(gore::WoundDripRate(5, 100, true) > gore::DripRate(5, 100) && gore::WoundDripRate(0, 100, true) == 0.0f);
}

TEST_CASE("weapon actions: the AI spends a use where it is worth something") {
  ActUses fresh;
  ActView v;
  v.hit = 0.6, v.blow = 6, v.target_hp = 30;
  std::array<ActView, 2> two{v, v};
  // Axe: a crowd asks for Cleave, a lone foe for Lacerate, unless it bleeds already
  two[0].others = 3;
  CHECK(ChooseAct(WeaponKind::Axe, fresh, two, 0) == WeaponAct::Cleave);
  two[0].others = 0;
  CHECK(ChooseAct(WeaponKind::Axe, fresh, two, 0) == WeaponAct::Lacerate);
  two[1].bleeds = true;
  CHECK(ChooseAct(WeaponKind::Axe, fresh, two, 0) == WeaponAct::None);
  two[1].bleeds = false;
  CHECK(ChooseAct(WeaponKind::Axe, fresh, two, 90) == WeaponAct::None);  // now and then it just hits
  ActUses spent;
  spent.Spend(WeaponAct::Lacerate), spent.Spend(WeaponAct::Lacerate);
  CHECK(ChooseAct(WeaponKind::Axe, spent, two, 0) == WeaponAct::None);
  // nothing lasting on somebody the blow kills anyway
  ActView weak = v;
  weak.target_hp = 3;
  for (WeaponAct a : {WeaponAct::Lacerate, WeaponAct::Rend, WeaponAct::ConcussiveBlow, WeaponAct::SunderArmor, WeaponAct::Flare,
                      WeaponAct::MightyStrike, WeaponAct::Chomp})
    CHECK(ActWorth(a, weak) <= 0.0);
  // debuffs are not stacked, Sunder Armor pays with friends around
  ActView w = v;
  w.weakened = w.sundered = true;
  CHECK(ActWorth(WeaponAct::ConcussiveBlow, w) == 0.0 && ActWorth(WeaponAct::SunderArmor, w) == 0.0);
  w = v, w.allies_on_it = 4;
  CHECK(ActWorth(WeaponAct::SunderArmor, w) > ActWorth(WeaponAct::SunderArmor, v));
  // a flurry with one attack is nearly two; with a poor chance to hit the penalty costs more
  CHECK(ActWorth(WeaponAct::Flurry, v) > 1.0);
  ActView poor = v;
  poor.hit = 0.15, poor.swings = 4;
  CHECK(ActWorth(WeaponAct::Flurry, poor) < 0.0);
  CHECK(ChooseAct(WeaponKind::None, fresh, two, 0) == WeaponAct::None);
  CHECK(SaveFails(1) == 0.05 && SaveFails(11) == 0.5 && SaveFails(30) == 0.95);
}

TEST_CASE("weapon actions: over the network and on the hotbar") {
  const NetAct m{{1, 2}, {3, 4}, 5, 1, -7, 0x1000000 | 4};
  const std::string p = m.Pack();
  NetReader r(p);
  NetAct o;
  CHECK(r.type == NetMsg::WeaponAct && o.Read(r) && o.target == m.target && o.attacker == m.attacker && o.act == 5 && o.what == 1 &&
        o.value == -7 && o.type == m.type);
  NetRoll roll;
  roll.actor = {0, 1}, roll.target = {0, 2}, roll.extra = true;
  const std::string q = roll.Pack();
  NetReader rr(q);
  NetRoll back;
  CHECK(back.Read(rr) && back.extra && !back.quiet);

  const std::string menu = BuildHudMenu(true);
  for (const ActRule& a : kActs)
    CHECK(menu.find(std::string(a.id) + "=pstfAct('" + a.id + "','" + a.icon + "',pstfTx('move." + a.id + "'),pstfTx('move." + a.id + "_desc'))") !=
          std::string::npos);
  CHECK(menu.find("name \"pstfBarUse1\"") != std::string::npos);
  // after the maneuvers, before the engine's own rows; so also with [tbc] bar_moves_only
  const size_t moves = menu.find("for _, m in ipairs(pstfMoves) do"), acts = menu.find("pstfMv.acts or {}"), rows = menu.find("ipairs(engineBar) do table.insert(bar, e)");
  CHECK(moves < acts && acts < rows && rows != std::string::npos);
}

TEST_CASE("weapon actions: the hotbar's own Lua shows, describes and clicks them") {
  const std::string menu = BuildHudMenu(false);
  std::string code;
  for (size_t a = menu.find('`'); a != std::string::npos;) {
    const size_t b = menu.find('`', a + 1);
    if (b == std::string::npos) break;
    code += menu.substr(a + 1, b - a - 1) + "\n";
    a = menu.find('`', b + 1);
  }
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  const auto run = [&](const std::string& s) {
    if (luaL_dostring(L, s.c_str()) == 0) return true;
    printf("    lua: %s\n", lua_tostring(L, -1));
    return false;
  };
  const auto is = [&](const std::string& expr, const std::string& want) {
    if (!run("RESULT = tostring(" + expr + ")")) return false;
    lua_getglobal(L, "RESULT");
    const std::string got = lua_tostring(L, -1);
    lua_pop(L, 1);
    if (got != want) printf("    %s is %s, not %s\n", expr.c_str(), got.c_str(), want.c_str());
    return got == want;
  };
  CHECK(run("CLICKED = '' GUARD = 'tbc.guard_match' "
            "function Infinity_GetINIValue(a, b, d) return d end function Infinity_GetClockTicks() return 0 end "
            "function Infinity_GetScreenSize() return 1920, 1080 end function Infinity_SetArea() end "
            "function pstfTx(k, ...) return table.concat({k, ...}, ' ') end "
            "function PSTF_Maneuver(n) CLICKED = CLICKED .. n .. ' ' end PSTF_MenuDepth = function() return 0 end "
            "game = {GetButtonArray = function() return {SetState = function() end} end}"));
  CHECK(run(code));
  CHECK(run("function pstfBarPopup() end function pstfBarKeyTip(k, t) return t end "
            "pstfTbc = {on = true, party = true, movesOnly = true, slot = 0, cards = {}} "
            "pstfMv = {on = true, run = true, mayTrip = false, mayBlock = false, acts = {'cleave', 'lacerate'}, left = {cleave = 2, lacerate = 0}, "
            "cleave = true, lacerate = false, act = 'none'} pstfBarCollect()"));
  // Run, Withdraw, then the axe's two; neither Trip nor Block for somebody who is no fighter
  CHECK(is("#pstfBar", "4") && is("pstfBarIcon(3)", "PFWCLEAV") && is("pstfBarIcon(4)", "PFWLACER"));
  CHECK(is("pstfBarUse(3) .. pstfBarUse(4) .. pstfBarUse(1)", "20") && is("pstfBarUseOn(3)", "true") && is("pstfBarUseOn(1)", "false") &&
        is("pstfBarUseOn(9)", "false"));
  CHECK(is("pstfBarUsable(3)", "true") && is("pstfBarUsable(4)", "false"));
  CHECK(is("pstfBarTip(3)", "move.act_left move.cleave 2") && is("pstfBarTip(4)", "move.act_left move.lacerate 0"));
  // [tbc] bar_uses off: the count is in the tooltip no more either
  CHECK(run("pstfBarUses = false") && is("pstfBarTip(3)", "move.cleave") && is("pstfBarUse(3)", "") && run("pstfBarUses = true"));
  CHECK(run("pstfBarClick(4) pstfBarClick(3)") && is("CLICKED", "cleave "));
  CHECK(run("pstfMv.act = 'cleave'") && is("pstfBarTip(3)", "move.act_armed move.cleave") && is("pstfBarUseColor(3) ~= pstfBarUseColor(4)", "true"));
  CHECK(run("function Infinity_PushMenu(n) PUSHED = n end pstfBarRClick(3)") && is("PUSHED", "PSTF_DESC") && is("pstfDesc.name", "move.cleave") &&
        is("pstfDesc.text", "move.act_head\n\nmove.cleave_desc"));
  // out of a fight: asked for as the bar is collected, shown but greyed out, a click does nothing
  CHECK(run("CLICKED = '' pstfBg3 = true pstfTbc.on = false pstfMv = {} function PSTF_BarSlots() return '' end "
            "function PSTF_MovesNow() pstfMv = {on = true, acts = {'cleave', 'lacerate'}, left = {cleave = 1, lacerate = 2}} end pstfBarCollect()"));
  CHECK(is("#pstfBar", "6") && is("pstfBarIcon(5)", "PFWCLEAV") && is("pstfBarUse(5) .. pstfBarUse(6)", "12") && is("pstfBarUsable(5)", "false"));
  CHECK(run("pstfBarClick(5)") && is("CLICKED", ""));
  CHECK(run("function PSTF_MovesNow() pstfMv = {on = false} end pstfBarCollect()") && is("#pstfBar", "0"));  // real time mode
  CHECK(run("PSTF_MovesNow = nil pstfBg3 = false pstfTbc.on = true pstfMv = {on = true, mayTrip = false, mayBlock = false}"));
  // [tbc] bar_uses: spells, items and abilities have their number too, one switch for all of them
  CHECK(run("pstfBg3 = true pstfTbc.on = false pstfBarPage = 1 pstfBarUses = true pstfMv = {act = 'cleave'} pstfBar = {"
            "{row = 0, move = true, id = 'cleave', m = {act = true}}, {row = 2, on = true, uses = 3}, {row = 2, on = false, uses = 0}, "
            "{row = 3, on = true, uses = 12}, {row = 1, on = true, uses = -1}, {row = 4, on = true}} pstfMv.left = {cleave = 2}"));
  CHECK(is("pstfBarUse(1) .. ',' .. pstfBarUse(2) .. ',' .. pstfBarUse(3) .. ',' .. pstfBarUse(4) .. ',' .. pstfBarUse(5) .. ',' .. pstfBarUse(6)", "2,3,0,12,,"));
  CHECK(is("pstfBarUseColor(2) ~= pstfBarUseColor(1)", "true"));
  CHECK(run("pstfBarUses = false") && is("pstfBarUse(1) .. pstfBarUse(2) .. pstfBarUse(4)", "") && is("pstfBarUseOn(1)", "false"));
  // somebody else selected: the bar is read at once, not after the second is over
  CHECK(run("pstfBarUses = true WHO = '1,' READ = 0 function PSTF_BarWho() return WHO end game.GetState = function() return 0 end "
            "e = {GetActiveEngine = function() return 1 end, GetEngineWorld = function() return 1 end} "
            "local c = pstfBarCollect function pstfBarCollect() READ = READ + 1 c() end pstfBarCollect() pstfBarTick() pstfBarTick()"));
  CHECK(is("READ", "1") && run("WHO = '2,' pstfBarTick() pstfBarTick()") && is("READ", "2"));
  CHECK(run("game.GetState = function() return 1 end WHO = '1,' pstfBarTick()") && is("READ", "2"));  // aiming: it waits
  // the engine's Guard button is never on it, in a fight or not; a spell with the word in its name is
  CHECK(run("const = {ACTIONBAR_STATE_WEAPONS = 1, ACTIONBAR_STATE_SPELLS = 2} actionBarTooltip = {[0] = 'F1 : ' .. GUARD, [1] = 'F2 : Axe'} "
            "function PSTF_BarSlots() return 'A:1;B:1;' end pstfMv = {} pstfBarCollect()"));
  CHECK(is("#pstfBar", "3") && is("pstfBar[1].tip", "F2 : Axe") && is("pstfBar[2].row", "2"));
  CHECK(run("const = nil pstfBg3 = false pstfTbc.on = true pstfMv = {on = true, mayTrip = false, mayBlock = false}"));
  // the option off, or an unknown name: nothing more than the maneuvers
  CHECK(run("pstfMv.acts = nil pstfBarCollect()") && is("#pstfBar", "2"));
  CHECK(run("pstfMv.acts = {'xyz'} pstfBarCollect()") && is("#pstfBar", "2"));
  lua_close(L);
}

TEST_CASE("hotbar: the number on a button") {
  CHECK(ButtonUses(kRowSpells, 3, 0, false) == 3);     // memorised three times
  CHECK(ButtonUses(kRowSpells, 0, 0, true) == 0);      // all cast
  CHECK(ButtonUses(kRowAbilities, 0, 0, false) == -1);  // no limit
  CHECK(ButtonUses(kRowItems, 20, 1, false) == 20);    // a stack, its one charge each says nothing
  CHECK(ButtonUses(kRowItems, 0, 5, false) == 5 && ButtonUses(kRowItems, 0, 0, false) == -1);
  CHECK(ButtonUses(kRowWeapons, 0, 0, false) == -1 && ButtonUses(kRowWeapons, 0, 0, true) == -1);
  CHECK(BuildHudMenu(true, 6, "Home", true, false).find("pstfBarUses = false") != std::string::npos);
  CHECK(BuildHudMenu(true).find("pstfBarUses = true") != std::string::npos);
}

TEST_CASE("weapon actions: one switch on the Gameplay page that needs the maneuvers") {
  const Feature* card = nullptr;
  for (const auto* f : FeaturesOf("gameplay"))
    if (std::string(f->id) == kKeyWeaponActions) card = f;
  CHECK(card != nullptr);
}

// --- the look of a hit (strike_fx.h) ---
TEST_CASE("strike fx: every action has its own look, coloured by what it does") {
  std::set<std::string> shapes;
  for (const ActRule& r : kActs) {
    const StrikeLook* l = StrikeLookOf(r.act);
    CHECK(l != nullptr);
    if (!l) continue;
    CHECK(l->sparks > 0);
    CHECK((l->flash + l->rays + l->ring + l->star + l->slash + l->lance + l->cracks) > 0.5f);
    // the bleeds are the gore module's blood, Ignus' two the statusfx module's fire, the rest our bursts
    CHECK(l->by == (r.bleed > 0 ? StrikeBy::Blood : r.act == WeaponAct::Flare || r.act == WeaponAct::FireBlast ? StrikeBy::Fire : StrikeBy::Burst));
    CHECK((l->tone->glow[2] > l->tone->glow[0]) == (r.param1 != 0));  // blue: a THAC0 or armour penalty
    CHECK(StrikeMs(*l) <= 1000.0);                              // short: the fight goes on
    char b[160];
    std::snprintf(b, sizeof b, "%.2f %.2f %.2f %.2f %.2f %.2f %.0f %.0f %.0f", l->rays, l->ring, l->star, l->slash * l->slash_form, l->lance, l->cracks,
                  l->ray_count, l->star_points, l->radius);
    CHECK(shapes.insert(b).second);
  }
  CHECK(std::size(kStrikeLooks) == static_cast<size_t>(kActCount));
  CHECK(StrikeLookOf(WeaponAct::None) == nullptr);
}
TEST_CASE("strike fx: sparks fly the blow's way, fall, and are gone in time") {
  const StrikeLook& l = *StrikeLookOf(WeaponAct::PiercingShot);
  std::vector<Glow> g;
  StrikeSparks(l, *l.tone, 5, 0, 0, 0, 0, 1, &g);
  CHECK(g.empty());
  for (float angle : {0.0f, 3.1415927f}) {  // from the left, from the right
    g.clear();
    StrikeSparks(l, *l.tone, 5, 120, 100, 100, angle, 1, &g);
    CHECK(g.size() >= 40u);
    for (const Glow& s : g) CHECK((angle == 0 ? s.x2 > 100 : s.x2 < 100));
  }
  for (const StrikeLook& any : kStrikeLooks) {
    g.clear();
    StrikeSparks(any, *any.tone, 9, StrikeMs(any), 0, 0, 0, 1, &g);
    CHECK(g.empty());
  }
  // Chomp: two rows close on the middle, and only then the burst and the sparks that fly off
  const StrikeLook& chomp = *StrikeLookOf(WeaponAct::Chomp);
  double gap = 1000;
  for (double ms : {10.0, 90.0, 125.0}) {
    g.clear();
    StrikeSparks(chomp, *chomp.tone, 9, ms, 0, 0, 0, 1, &g);
    double up = -1000, down = 1000;
    for (const Glow& s : g) (s.y2 < 0 ? up = std::max<double>(up, s.y2) : down = std::min<double>(down, s.y2));
    CHECK(up < 0 && down > 0 && down - up < gap);
    gap = down - up;
    CHECK(BurstMs(chomp, ms) < 0);
  }
  CHECK(gap < 8 && BurstMs(chomp, chomp.bite) == 0 && BurstMs(*StrikeLookOf(WeaponAct::Cleave), 0) == 0);
  // Flare's and Fire Blast's embers rise, all others fall
  for (const StrikeLook& any : kStrikeLooks) CHECK((any.fall < 0) == (any.act == WeaponAct::Flare || any.act == WeaponAct::FireBlast));
}
TEST_CASE("strike fx: Nordom's bolts fly to the target, Piercing Shot on past it") {
  const BoltLook &steady = *BoltLookOf(WeaponAct::SteadyShot), &pierce = *BoltLookOf(WeaponAct::PiercingShot);
  for (WeaponAct a : {WeaponAct::Cleave, WeaponAct::Flare}) CHECK(BoltLookOf(a) == nullptr);
  const auto reach = [](const BoltLook& l, double ms) {
    std::vector<Glow> g;
    BoltFlight(l, ms, 100, 50, 300, 50, &g);
    float x = 0;
    for (const Glow& s : g) x = std::max(x, s.x2);
    return x;
  };
  const double there = BoltFlightMs(200);
  for (const BoltLook* l : {&steady, &pierce}) {
    CHECK(reach(*l, 0) == 0);
    CHECK(std::fabs(reach(*l, there / 2) - 200) < 1);
    CHECK(std::fabs(reach(*l, there) - 300) < 1);
    CHECK(reach(*l, 1000) == 0);  // gone
  }
  CHECK(std::fabs(reach(steady, there * 1.2) - 300) < 1);
  CHECK(reach(pierce, there * 1.4) > 370);
  std::vector<Glow> g;
  BoltFlight(steady, 100, 50, 50, 50, 50, &g);  // no way to go
  CHECK(g.empty());
}
TEST_CASE("strike fx: the way of the blow, the creature's size, a flurry's spots") {
  CHECK(StrikeAngle(100, 100, 50, 100) == 0);                // struck from the left: to the right
  CHECK(std::fabs(StrikeAngle(100, 100, 100, 50) - 1.5708f) < 0.001f);      // from above: down the screen
  CHECK(StrikeAngle(100, 100, 0, 0) == 0);                                    // nobody known
  const StrikeLook& cleave = *StrikeLookOf(WeaponAct::Cleave);
  CHECK(BurstOf(cleave, 0, 1, 0).c[2] == 1);
  CHECK(BurstOf(cleave, 0, 1, 3.0f).c[2] == -1);                              // from the right: mirrored
  CHECK(std::fabs(BurstOf(cleave, 0, 1, 1.5f).t[3]) < 0.8f);                  // from above: a slash still goes across
  CHECK(StrikeCuts(*StrikeLookOf(WeaponAct::Lacerate)) == 1 && StrikeCuts(*StrikeLookOf(WeaponAct::Rend)) == 3);
  CHECK(StrikeScale(70) == 1);
  CHECK(StrikeScale(10) < StrikeScale(70));
  CHECK(StrikeScale(400) <= 1.7f);
  float x, y, x2, y2;
  StrikeOffset(WeaponAct::Flurry, 1, 1, &x, &y), StrikeOffset(WeaponAct::Flurry, 2, 1, &x2, &y2);
  CHECK((x != x2 || y != y2));
  StrikeOffset(WeaponAct::MightyStrike, 1, 1, &x, &y);
  CHECK((x == 0 && y == 0));
}
TEST_CASE("strike fx: a torn wound sprays the blow's way, one jet after another, and lands") {
  for (int cuts : {1, 3}) {
    gore::Particles ps;
    gore::HitEvent e;
    e.x = 100, e.y = 100, e.dir = 0.01f, e.mat = gore::Material::Bone;
    ps.Tear(e, cuts);
    CHECK(ps.p.empty());  // a skeleton has no blood
    e.mat = gore::Material::Flesh;
    ps.Tear(e, cuts);
    const size_t drops = ps.p.size();
    CHECK(drops > static_cast<size_t>(gore::BloodDrops(3, false)));  // more than a heavy blow
    size_t waiting = 0, ahead = 0;
    for (const gore::Particle& q : ps.p) waiting += q.wait > 0.02f;
    CHECK(waiting > drops / 3);
    for (const gore::Particle& q : ps.p)
      if (q.wait > 0) CHECK(gore::ShapeOf(q).a == 0);
    for (int i = 0; i < 180; ++i) ps.Simulate(1.0f / 60.0f);  // 3 s
    for (const gore::Particle& q : ps.p) {
      CHECK(gore::IsDecal(q.kind));
      ahead += q.x > 110;
    }
    CHECK(ahead > ps.p.size() / 2);
  }
}

TEST_CASE("strike fx: a save that holds halves the burst, its sparks and the blood") {
  for (const StrikeLook& l : kStrikeLooks) {
    const StrikeLook s = SavedStrikeLook(l);
    CHECK(s.radius == l.radius * kStrikeSavedScale);
    CHECK(s.sparks == std::max(1, (l.sparks + 1) / 2) && s.sparks < l.sparks);
    CHECK(s.sparks > 0 && s.tone == l.tone && s.act == l.act && s.ms == l.ms);
    CHECK(s.bite == l.bite && s.speed == l.speed && s.spread == l.spread && s.fall == l.fall);
    std::vector<Glow> full, weak;
    StrikeSparks(l, *l.tone, 9, 100, 0, 0, 0, 1, &full);
    StrikeSparks(s, *s.tone, 9, 100, 0, 0, 0, kStrikeSavedScale, &weak);
    CHECK(!full.empty() && !weak.empty() && weak.size() < full.size());
  }
  for (int cuts : {1, 3}) {
    gore::Particles full, weak;
    gore::HitEvent e;
    e.x = 100, e.y = 100, e.dir = 0.01f, e.mat = gore::Material::Flesh;
    full.Tear(e, cuts, 1.0f);
    weak.Tear(e, cuts, 0.5f);
    CHECK(!full.p.empty() && weak.p.size() < full.p.size());
    if (cuts == 1) CHECK(weak.p.size() * 2 == full.p.size());  // half as many drops
    else CHECK(weak.p.size() * 2 <= full.p.size() + 6);         // about half (one mist per cut stays)
    float full_sum = 0, weak_sum = 0;
    for (const gore::Particle& q : full.p) full_sum += q.size;
    for (const gore::Particle& q : weak.p) weak_sum += q.size;
    const float ratio = (weak_sum / float(weak.p.size())) / (full_sum / float(full.p.size()));
    CHECK(ratio > 0.4f && ratio < 0.6f);  // the drops are about half as big
  }
}

TEST_CASE("strike fx: one PC shows a hit with a save, the one that runs the target") {
  CHECK(StrikeShowsNow(true, true, false));    // the engine refused the effect: no throw to wait for
  CHECK(!StrikeShowsNow(true, true, true));    // the check shows it, full or half size
  CHECK(!StrikeShowsNow(true, false, false));  // another PC's target: no check here, and that PC shows it
  CHECK(!StrikeShowsNow(false, true, false));  // no save: shown as the blow landed
}

TEST_CASE("weapon actions: what the text over the target says as the blow is rolled") {
  using A = WeaponAct;
  TakedownResult t;
  CHECK(ActResultNow(*RuleOf(A::Cleave), true, false, &t) && t == TakedownResult::Success);
  CHECK(ActResultNow(*RuleOf(A::Cleave), true, true, &t) && t == TakedownResult::Failed);
  CHECK(ActResultNow(*RuleOf(A::Lacerate), false, false, &t) && t == TakedownResult::Missed);
  CHECK(ActResultNow(*RuleOf(A::Rend), true, false, &t) && t == TakedownResult::Success);
  for (A a : {A::Lacerate, A::ConcussiveBlow, A::SunderArmor, A::Flare, A::FireBlast}) CHECK(!ActResultNow(*RuleOf(a), true, false, &t));
  CHECK(!ActResultNow(*RuleOf(A::Flurry), true, false, &t) && !ActResultNow(*RuleOf(A::Flurry), false, false, &t));  // only its name, over its user
  CHECK(OnlyNamed(A::Flurry) && OnlyNamed(A::PiercingShot) && !OnlyNamed(A::Cleave) && !OnlyNamed(A::SteadyShot));
}

TEST_CASE("weapon actions: debuff icons count down, and a new wound takes the old one's place") {
  using A = WeaponAct;
  ActMarks m;
  CHECK(m.Set(7, A::ConcussiveBlow, 2) && !m.Set(7, A::ConcussiveBlow, 2) && m.Set(7, A::ConcussiveBlow, 1));
  CHECK(m.Set(7, A::Rend, 2) && m.Set(7, A::Lacerate, 2));
  CHECK(m.on[7].size() == 2 && m.on[7].count(A::Lacerate) == 1 && m.on[7].count(A::Rend) == 0);
  CHECK(m.Set(7, A::Lacerate, 0) && !m.Set(7, A::Lacerate, 0) && m.Set(7, A::ConcussiveBlow, 0) && m.on.empty());
  CHECK(!m.Set(7, A::Cleave, 2) && m.on.empty());  // leaves nothing behind
}
