// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for the party that plays itself (src/modules/tbc/party_ai.h): what it picks in fights a player knows.
#include <set>

#include "mini_test.h"
#include "modules/tbc/party_ai.h"

using namespace pstf::tbc::ai;

namespace {
Unit Ally(int id, int hp, int max_hp, int x) {
  Unit u;
  u.id = id, u.ally = true, u.hp = hp, u.max_hp = max_hp, u.x = x, u.ac = 6, u.thac0 = 17, u.dmg = 6;
  return u;
}
Unit Foe(int id, int hp, int x) {
  Unit u;
  u.id = id, u.hp = u.max_hp = hp, u.x = x, u.ac = 7, u.thac0 = 17, u.dmg = 5;
  return u;
}
Known Has(const char* res, int level, int slot = -1) { return {Find(res), res, level, slot, 1}; }
View Fight(std::vector<Unit> units, std::vector<Known> known = {}) {
  View v;
  for (Unit& u : units) {
    const double dx = u.x - units[0].x;
    u.gap_ft = std::abs(dx) / 16.0;
  }
  v.units = std::move(units), v.known = std::move(known);
  return v;
}
Option Best(const View& v) {
  const auto p = Plan(v);
  return p.empty() ? Option{} : p[0];
}
std::string Uses(const View& v, const Option& o) { return o.known < 0 ? "" : v.known[static_cast<size_t>(o.known)].res; }
}  // namespace

TEST_CASE("party ai: every entry of the catalogue is there once and makes sense") {
  std::set<std::string> seen;
  for (const Ability& a : Catalogue()) {
    CHECK(seen.insert(a.res).second);
    CHECK(std::strlen(a.res) <= 8);
    const bool area = a.who == Who::Foes || a.who == Who::Everyone || a.who == Who::Allies;
    CHECK(area == (a.radius > 0));
    if (a.role == Role::Damage || a.role == Role::Heal) CHECK(Amount(a, 5) > 0);
    if (a.role == Role::Disable || a.role == Role::Hinder || a.role == Role::ArmorTo || a.role == Role::Attack) CHECK(Rounds(a, 5) >= 1);
  }
  CHECK(Find("SPWI105") == nullptr);  // Identify is no way to spend a turn
  CHECK(Amount(*Find("SPWI107"), 3) == 7.0);   // two missiles of 1d4+1
  CHECK(Amount(*Find("SPWI107"), 20) == Amount(*Find("SPWI107"), 9));
}

TEST_CASE("party ai: finishes the wounded foe, not the fresh one") {
  const View v = Fight({Ally(1, 30, 30, 0), Foe(10, 30, 32), Foe(11, 5, -32)});
  const Option o = Best(v);
  CHECK(o.kind == Kind::Attack);
  CHECK(o.target == 2);
}

TEST_CASE("party ai: a caster is worth more than a thug") {
  Unit mage = Foe(11, 20, -32);
  mage.spell_dmg = 12;
  const Option o = Best(Fight({Ally(1, 30, 30, 0), Foe(10, 20, 32), mage}));
  CHECK(o.target == 2);
}

TEST_CASE("party ai: heals who is about to fall, not a scratch") {
  std::vector<Unit> u{Ally(1, 30, 30, 0), Ally(2, 5, 30, 20), Foe(10, 40, 40), Foe(11, 40, 44), Foe(12, 40, 48)};
  View v = Fight(u, {Has("CLOTCHRM", 4, 15)});
  Option o = Best(v);
  CHECK(Uses(v, o) == "CLOTCHRM");
  CHECK(o.target == 1);
  u[1].hp = 28;
  v = Fight(u, {Has("CLOTCHRM", 4, 15)});
  CHECK(Uses(v, Best(v)).empty());
}

TEST_CASE("party ai: armour early in a long fight, not twice and not for the last foe") {
  std::vector<Unit> u{Ally(1, 30, 30, 0), Foe(10, 40, 40), Foe(11, 40, 44), Foe(12, 40, 48)};
  u[0].ac = 10;
  View v = Fight(u, {Has("SPWI119", 3)});
  CHECK(Uses(v, Best(v)) == "SPWI119");
  u[0].active = {"SPWI119"};
  v = Fight(u, {Has("SPWI119", 3)});
  CHECK(Uses(v, Best(v)).empty());
  std::vector<Unit> last{Ally(1, 30, 30, 0), Foe(10, 4, 40)};
  v = Fight(last, {Has("SPWI119", 3)});
  CHECK(Best(v).kind == Kind::Attack);
}

TEST_CASE("party ai: Horror for a crowd of the living, nothing of the kind for skeletons") {
  std::vector<Unit> u{Ally(1, 30, 30, 0), Foe(10, 40, 100), Foe(11, 40, 110), Foe(12, 40, 120), Foe(13, 40, 130)};
  View v = Fight(u, {Has("SPWI213", 5)});
  CHECK(Uses(v, Best(v)) == "SPWI213");
  for (Unit& x : u) x.undead = !x.ally;
  v = Fight(u, {Has("SPWI213", 5)});
  for (const Option& o : Plan(v)) CHECK(o.known < 0);
}

TEST_CASE("party ai: a blast is not thrown where it takes a friend along") {
  std::vector<Unit> u{Ally(1, 30, 30, 0), Ally(2, 20, 30, 200), Foe(10, 30, 210), Foe(11, 30, 220)};
  View v = Fight(u, {Has("SPPR301", 5)});
  for (const Option& o : Plan(v)) CHECK(o.known < 0);
  u[1].x = 0;
  v = Fight(u, {Has("SPPR301", 5)});
  CHECK(Uses(v, Best(v)) == "SPPR301");
}

TEST_CASE("party ai: raises the fallen") {
  std::vector<Unit> u{Ally(1, 30, 30, 0), Ally(2, 0, 36, 20), Foe(10, 40, 40), Foe(11, 40, 44)};
  u[1].alive = false;
  const View v = Fight(u, {Has("SPIN108", 4)});
  const Option o = Best(v);
  CHECK(Uses(v, o) == "SPIN108");
  CHECK(o.target == 1);
}

TEST_CASE("party ai: trips the dangerous one when friends are there to use it") {
  Unit brute = Foe(10, 60, 32);
  brute.apr = 3, brute.dmg = 10, brute.save_death = 18;
  View v = Fight({Ally(1, 30, 30, 0), Ally(2, 30, 30, 10), Ally(3, 30, 30, 20), brute});
  v.may_trip = true;
  CHECK(Best(v).kind == Kind::Trip);
  v.units[3].helpless = true;
  CHECK(Best(v).kind == Kind::Attack);
}

TEST_CASE("party ai: a foe out of reach is let come, an archer or a standoff is not") {
  View v = Fight({Ally(1, 30, 30, 0), Foe(10, 20, 800)});
  const auto p = Plan(v);
  Way far;
  far.reached = true;
  double attack = 0, hold = 0;
  for (const Option& o : p) (o.kind == Kind::Attack ? attack : hold) = WithWay(v, o, far);
  CHECK(hold > attack);
  v.idle_rounds = 1;
  for (const Option& o : Plan(v)) (o.kind == Kind::Attack ? attack : hold) = WithWay(v, o, far);
  CHECK(attack > hold);
  v.idle_rounds = 0, v.units[1].ranged = true;
  for (const Option& o : Plan(v)) (o.kind == Kind::Attack ? attack : hold) = WithWay(v, o, far);
  CHECK(attack > hold);
}

TEST_CASE("party ai: goes for the one the others fall with") {
  std::vector<Unit> u{Ally(1, 30, 30, 0), Foe(10, 45, 20), Foe(11, 45, 40), Foe(12, 25, 60)};
  u[3].master = true;
  const Option o = Best(Fight(u));
  CHECK(o.kind == Kind::Attack);
  CHECK(o.target == 3);
}

TEST_CASE("party ai: heals the Nameless One before a friend in the same state") {
  std::vector<Unit> u{Ally(1, 30, 30, 0), Ally(2, 8, 30, 20), Ally(3, 8, 30, 20), Foe(10, 45, 40)};
  u[2].vital = true;
  const View v = Fight(u, {Has("CLOTCHRM", 1)});
  const Option o = Best(v);
  CHECK(Uses(v, o) == "CLOTCHRM");
  CHECK(o.target == 2);
}
