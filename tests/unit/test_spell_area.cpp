// SPDX-License-Identifier: GPL-2.0-or-later
// spellarea: every player spell has a known area or is known to take one target; the engine's range test, the facings, the cone,
// whom a spell takes. Numbers: the engine's own searches (docs/SPELL_AREAS.md).
#include <algorithm>
#include <set>
#include <string>

#include "mini_test.h"
#include "modules/spellarea/spell_area.h"
#include "spell_table.h"

using namespace pstf::spellarea;

TEST_CASE("spellarea: every player spell is in one of the two tables, none in both") {
  int areas = 0;
  for (const auto& s : pstf::spelltable::kSpells) {
    const AreaRow* r = FindAreaOfSpell(s.res);
    if (!r) r = FindArea(s.projectile);
    CHECK_MSG((r != nullptr) != (IsSingle(s.projectile) && !FindAreaOfSpell(s.res)), s.res);
    if (r) {
      ++areas;
      CHECK_MSG(std::string(r->spells).find(s.res) != std::string::npos, s.res);  // the row names it
    }
  }
  CHECK(areas == 39);
  std::set<int> seen;
  for (const AreaRow& r : kAreas) CHECK_MSG(seen.insert(r.projectile).second && !IsSingle(r.projectile), r.spells);
}

TEST_CASE("spellarea: one creature aimed at: which cursor and target types, and the ring's colour") {
  CHECK(AimsAtOne(1) && AimsAtOne(3) && !AimsAtOne(4) && !AimsAtOne(5) && !AimsAtOne(7) && !AimsAtOne(0));
  CHECK(!AimsASpell(12) && !AimsASpell(18) && !AimsASpell(24) && !AimsASpell(28) && AimsASpell(20));
  CHECK(SingleTone(false, true) == RingTone::Foe && SingleTone(false, false) == RingTone::Foe);
  CHECK(SingleTone(true, true) == RingTone::Friend && SingleTone(true, false) == RingTone::Helped);
}

TEST_CASE("spellarea: radius by caster level") {
  const AreaRow* swarm = FindArea(218);
  CHECK(RadiusAt(*swarm, 0) == 36 && RadiusAt(*swarm, 5) == 180 && RadiusAt(*swarm, 13) == 468 && RadiusAt(*swarm, 20) == 468);
  const AreaRow* sphere = FindArea(301);
  CHECK(RadiusAt(*sphere, 9) == 360 && RadiusAt(*sphere, 10) == 480);
  CHECK(RadiusAt(*FindArea(256), 1) == 600);
}

TEST_CASE("spellarea: the ground is 3/4 as high as wide") {
  const Circle c{{1000, 900}, 400};
  CHECK(InCircle(c, {1400, 900}) && !InCircle(c, {1401, 900}));
  CHECK(InCircle(c, {1000, 1200}) && !InCircle(c, {1000, 1201}));
  CHECK(InCircle(c, {1000, 600}) && !InCircle(c, {1000, 599}));
  CHECK(!InCircle(c, {1300, 1150}));
}

TEST_CASE("spellarea: facings as CGameSprite::GetDirection") {
  const Pos o{0, 0};
  CHECK(Facing(o, {0, 10}) == 0 && Facing(o, {-10, 0}) == 4 && Facing(o, {0, -10}) == 8 && Facing(o, {10, 0}) == 12);
  CHECK(Facing(o, {-10, 10}) == 2 && Facing(o, {-10, -10}) == 6 && Facing(o, {10, -10}) == 10 && Facing(o, {10, 10}) == 14);
  CHECK(Facing(o, {-4, 10}) == 1 && Facing(o, {4, 10}) == 15 && Facing(o, {-20, 10}) == 3 && Facing(o, {20, -10}) == 11);
  CHECK(Facing(o, o) == 0);
}


TEST_CASE("spellarea: Cone of Cold is the triangle the engine searched") {
  const auto c = ConeOf({1960, 1818}, {2070, 1819});  // measured: 2004,1819 2250,1930 2100,1558
  CHECK(c.size() == 3 && c[0].x == 2004 && c[0].y == 1819);
  CHECK(ConeOf({1960, 1818}, {1990, 1819}).empty());  // too close to aim
}

TEST_CASE("spellarea: Elysium's Fires is eight meteors") {
  const Area a = AreaOf(*FindArea(233), {0, 0}, {1000, 800}, 20);
  CHECK(a.circles.size() == 8 && a.circles[0].at.x == 1000 && a.circles[0].at.y == 620 && a.circles[2].at.x == 1240);
  CHECK(a.circles[4].at.y == 920);  // measured: 180 px up, 120 px down
  CHECK(Inside(a, {1480, 770}) && !Inside(a, {1481, 770}) && Inside(a, {1000, 800}));
}

TEST_CASE("spellarea: centre on the aim or on the caster") {
  CHECK(AreaOf(*FindArea(256), {10, 20}, {500, 600}, 1).circles[0].at.x == 500);
  CHECK(AreaOf(*FindArea(239), {10, 20}, {500, 600}, 1).circles[0].at.y == 570);  // Elysium's Tears, measured
  CHECK(AreaOf(*FindArea(222), {10, 20}, {500, 600}, 1).circles[0].at.y == 20);  // Pacify, facing south
  CHECK(AreaOf(*FindArea(300), {1960, 1818}, {0, 0}, 1).circles[0].at.y == 1840);  // Rune of Torment, measured
  const Area g = AreaOf(*FindArea(266), {1960, 1818}, {0, 0}, 1, 12);  // the Globe, facing east: measured
  CHECK(g.circles[0].at.x == 1994 && g.circles[0].at.y == 1819);
  const Area p = AreaOf(*FindArea(222), {1960, 1818}, {0, 0}, 1, 6);  // Pacify, facing north-west: measured
  CHECK(p.circles[0].at.x == 1940 && p.circles[0].at.y == 1798);
}

TEST_CASE("spellarea: whom it takes") {
  constexpr uint8_t kParty = 2, kAlly = 4, kNeutral = 128, kEnemy = 255;
  const auto takes = [](Who w, uint8_t caster, uint8_t ea, uint8_t only = 0, uint8_t general = 1, bool self = false) {
    return Takes(w, only, caster, Creature{ea, general, self});
  };
  CHECK(takes(Who::Foes, kParty, kEnemy) && !takes(Who::Foes, kParty, kNeutral) && !takes(Who::Foes, kParty, kAlly));
  CHECK(takes(Who::NotFriends, kParty, kNeutral) && takes(Who::NotFriends, kParty, kEnemy) && !takes(Who::NotFriends, kParty, kParty));
  CHECK(takes(Who::Friends, kParty, kAlly) && !takes(Who::Friends, kParty, kNeutral));
  CHECK(takes(Who::Everyone, kParty, kParty) && !takes(Who::Nobody, kParty, kEnemy));
  CHECK(takes(Who::Foes, kEnemy, kParty) && !takes(Who::Foes, kEnemy, kEnemy));
  CHECK(!takes(Who::Foes, kParty, kEnemy, kLivingOnly, 4) && takes(Who::Foes, kParty, kEnemy, kUndeadOnly, 4));
  CHECK(!takes(Who::Everyone, kParty, kParty, kNotSelf, 1, true));
  CHECK(Takes(Who::NotFriends, kMenWithWits, kParty, Creature{kEnemy, 1, false, 1, 5}));  // Tasha's laughter
  CHECK(!Takes(Who::NotFriends, kMenWithWits, kParty, Creature{kEnemy, 1, false, 2, 12}));
  CHECK(!Takes(Who::NotFriends, kMenWithWits, kParty, Creature{kEnemy, 1, false, 1, 4}));
}

TEST_CASE("spellarea: other projectiles from their .PRO file") {
  CHECK(ProjectileName("IDS V1.0\n189 NTOKEN // HOLD\r\n0x64 HEXY\n", 190) == "NTOKEN");
  CHECK(ProjectileName("189 NTOKEN\n0x64 HEXY\n", 101) == "HEXY" && ProjectileName("189 NTOKEN", 189).empty());
  std::vector<uint8_t> d(0x300);
  d[0] = 'P', d[1] = 'R', d[2] = 'O', d[8] = 3, d[0x200] = 0x40, d[0x206] = 240;
  AreaRow r{};
  CHECK(AreaFromPro(d, &r) && r.radius == 240 && r.who == Who::Foes);
  d[0x200] = 0;
  CHECK(AreaFromPro(d, &r) && r.who == Who::Everyone);
  d[8] = 2;
  CHECK(!AreaFromPro(d, &r));
}

// A target 10 px or less to the side leaves the cone's start where it is (measured: caster 2064,1656, target 2094,1759).
TEST_CASE("spell area: Cone of Cold almost straight down") {
  const std::vector<Pos> p = ConeOf({2064, 1656}, {2094, 1759});
  CHECK(p.size() == 3u);
  CHECK(p[0].x == 2084 && p[0].y == 1686);
  CHECK(p[1].x == 2010 && p[1].y == 1850);
  CHECK(p[2].x == 2258 && p[2].y == 1750);
}
