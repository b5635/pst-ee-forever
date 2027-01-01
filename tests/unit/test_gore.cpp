// SPDX-License-Identifier: GPL-2.0-or-later
// gore: materials (RESDATA armor + hitmat.2da) and the hit particles (GemRB ScenePolish port).
#include <cmath>
#include <fstream>
#include <iterator>
#include <string>

#include "mini_test.h"
#include "modules/chargen/chargen_body.h"
#include "modules/gore/gore_logic.h"
#include "modules/gore/gore_shader.h"
#include <vector>

using namespace pstf::gore;

namespace {
bool Near(double a, double b, double eps = 1e-4) { return std::fabs(a - b) <= eps; }
const char* kHitmat =
    "2DA V1.0\nFLESH\n        MATERIAL\nARMOR0  FLESH\nARMOR4  BONE\nARMOR10 FIRE\nANIM36  FLESH\nANIM58  ARMORED_BONE\n"
    "ANIM59  BONE\nANIM71  HOLLOW\nANIM98  HOLLOW\n";
const char* kArmor = "# c\n2\t0\t# Annah\n13\t1\n36\t10\n46\t4\n52\t7\n57\t9\n58\t2\n59\t0\n71\t2\n558\t2\n";
int Count(const Particles& ps, Kind k) {
  int n = 0;
  for (const Particle& q : ps.p) n += q.kind == k;
  return n;
}
}  // namespace

TEST_CASE("gore: materials from RESDATA armor and hitmat.2da rows") {
  MaterialTable t;
  CHECK(ParseHitmat(kHitmat, &t));
  ParseArmorList(kArmor, &t);
  CHECK(t.Of(2) == Material::Flesh);         // Annah bleeds
  CHECK(t.Of(13) == Material::Leather);      // Dak'kon
  CHECK(t.Of(36) == Material::Flesh);        // Ignus bleeds (ANIM36 over his armor 10 = fire)
  CHECK(t.Of(46) == Material::Bone);         // Morte: dust and chips
  CHECK(t.Of(52) == Material::Metal);        // Nordom: sparks
  CHECK(t.Of(57) == Material::Shadow);       // shadows smoke
  CHECK(t.Of(58) == Material::ArmoredBone);  // ANIM row beats the armor value (2 = armored)
  CHECK(t.Of(59) == Material::Bone);         // skeleton priest: armor 0 but bone
  CHECK(t.Of(71) == Material::Hollow);       // Vhailor only sparks
  CHECK(t.Of(558) == Material::Armored);     // EE id past 255: its own row, not Morte's (558 & 0xFF = 46)
  CHECK(t.Of(0xF02E) == Material::Bone);     // the game's ids are 0xF000 + n: 0x2E = 46
  CHECK(t.Of(0x7F2E) == Material::Flesh);    // nobody's, and not by its low byte
  CHECK(t.Of(999) == Material::Flesh);
  CHECK(!ParseHitmat("not a table", &t));
  Material m;
  CHECK(MaterialFromName("armored_bone", &m) && m == Material::ArmoredBone && !MaterialFromName("GLASS", &m));
  CHECK(Bleeds(Material::Armored) && Sparks(Material::Armored) && !Bleeds(Material::Hollow) && Sparks(Material::Hollow));
  CHECK(!Bleeds(Material::Bone) && !Sparks(Material::Bone));
}

TEST_CASE("gore: the shipped hitmat.2da knows the BG2 / IWD bodies of Planescape Torment: Encounters") {
  const std::string root = PSTF_SOURCE_DIR;
  const auto read = [&](const char* name) {
    std::ifstream f(root + "/data/" + name);
    return std::string(std::istreambuf_iterator<char>(f), {});
  };
  MaterialTable t;
  CHECK(ParseHitmat(read("hitmat.2da"), &t));
  ParseArmorList(read("hitarmor.tsv"), &t);
  CHECK(t.Of(0x7300) == Material::Stone);
  CHECK(t.Of(0x7301) == Material::Stone);
  CHECK(t.Of(0x7320) == Material::Spirit);
  CHECK(t.Of(0x7321) == Material::Spirit);
  CHECK(t.Of(0xE240) == Material::Hollow);
  CHECK(t.Of(0xE241) == Material::Hollow);
  CHECK(t.Of(0xE242) == Material::Hollow);
  CHECK(t.Of(0xE700) == Material::Leather);
  CHECK(t.Of(0xE710) == Material::Armored);
  CHECK(t.Of(0xE720) == Material::Armored);
  CHECK(t.Of(0xEB00) == Material::Bone);
  CHECK(t.Of(0xEB10) == Material::ArmoredBone);
  CHECK(t.Of(0xEB20) == Material::Bone);
  CHECK(t.Of(0xED00) == Material::Flesh);
  CHECK(t.Of(0xED10) == Material::Flesh);
  CHECK(t.Of(0x7302) == Material::Stone);   // shambling mound: a plant, and there is no plant material
  CHECK(t.Of(0x7310) == Material::Fire);    // fire elemental
  CHECK(t.Of(0xE24B) == Material::Stone);   // IWD earth elemental
  CHECK(t.Of(0xE24C) == Material::Fire);    // magma elemental
  CHECK(t.Of(0xE24D) == Material::Spirit);  // water elemental
  CHECK(t.Of(0xEA20) == Material::Shadow);  // large shadow
  // PST's own bodies that share a low byte with them keep their material (the game's ids are 0xF000 + n)
  CHECK(t.Of(0xF040) == Material::Flesh);    // townie, 0xE240
  CHECK(t.Of(0xF041) == Material::Spirit);   // the Transcendent One, 0xE241
  CHECK(t.Of(0xF020) == Material::Armored);  // Godsman guard, 0xEB20
  CHECK(t.Of(0xF047) == Material::Hollow);   // Vhailor
}

TEST_CASE("gore: the shipped tables: what is not alive does not bleed") {
  const std::string root = PSTF_SOURCE_DIR;
  const auto read = [&](const char* name) {
    std::ifstream f(root + "/data/" + name);
    return std::string(std::istreambuf_iterator<char>(f), {});
  };
  MaterialTable t;
  CHECK(ParseHitmat(read("hitmat.2da"), &t));
  ParseArmorList(read("hitarmor.tsv"), &t);
  // the Modron Maze's constructs (RESDATA armor 2 and 0, as a guard and a townie): medium/high, low, the wizard
  for (int id : {0xF010, 0xF011, 0xF012}) CHECK(t.Of(id) == Material::Metal && !Bleeds(t.Of(id)));
  CHECK(t.Of(0xF101) == Material::Metal);  // Coaxmetal, the iron golem; its low byte is the Advocate's
  CHECK(t.Of(0xF001) == Material::Flesh);  // the Advocate himself
  CHECK(t.Of(0xF100) == Material::Bone);   // the Pillar of Skulls; its low byte is the abishai's
  CHECK(t.Of(0xF000) == Material::Flesh);
  CHECK(t.Of(558) == Material::ArmoredBone && t.Of(0xF22E) == Material::ArmoredBone);  // the large armored skeleton, as 58
  // Blizzard in Baator's bodies share low bytes with drones, Deionarra and a stone ghoul; its two modrons are metal
  for (int id : {0xF110, 0xF111, 0xF112, 0xF11B, 0xF10E, 0xF124}) CHECK(t.Of(id) == Material::Flesh);
  for (int id : {0xF118, 0xF127}) CHECK(t.Of(id) == Material::Metal);
  CHECK(t.Of(0xF01B) == Material::Stone && t.Of(0xF05F) == Material::Stone);
  CHECK(t.Of(0xF02D) == Material::Metal && t.Of(0xF034) == Material::Metal);
  CHECK(t.Of(0xF009) == Material::Armored && t.Of(0xF057) == Material::Armored);  // people in armor still bleed
}

TEST_CASE("gore: blood types and directions") {
  CHECK(GushSeverity(3) == 1 && GushSeverity(4) == 2 && GushSeverity(5) == 3 && GushSeverity(6) == 3);
  CHECK(GushSeverity(7) == 0 && GushSeverity(9) == -1 && GushSeverity(10) == -1);
  CHECK(IsCriticalAnim(10) && IsCriticalAnim(17) && !IsCriticalAnim(9) && !IsCriticalAnim(18));
  CHECK(Near(std::sin(DirectionAngle(0)), 1.0) && Near(std::cos(DirectionAngle(4)), -1.0));  // south, west
  CHECK(Near(std::sin(DirectionAngle(8)), -1.0) && Near(std::cos(DirectionAngle(12)), 1.0));  // north, east
}

TEST_CASE("gore: a spell's critical animation bleeds by its damage, a weapon's critical stays one") {
  CHECK(BloodTypeFor(12, true, 9) == 4 && BloodTypeFor(12, true, 6) == 4);  // Spiritual Hammer
  CHECK(BloodTypeFor(12, true, 5) == 3 && BloodTypeFor(12, true, 1) == 3);
  CHECK(GushSeverity(BloodTypeFor(12, true, 0)) == -1);  // no damage: no blood
  for (int t = 10; t <= 17; ++t) CHECK(BloodTypeFor(t, false, 9) == t);
  CHECK(BloodTypeFor(5, true, 2) == 5 && BloodTypeFor(7, true, 90) == 7);  // a gory death stays
}

TEST_CASE("gore: hits by material, landing as stains, crits exaggerated") {
  HitEvent e;
  e.x = 100;
  e.y = 200;
  e.mat = Material::Flesh;
  e.severity = 2;
  Particles flesh;
  flesh.Hit(e);
  const int blood = Count(flesh, Kind::Blood);
  CHECK(blood == BloodDrops(2, false));  // the splash, the jets and the fine specks
  CHECK(Count(flesh, Kind::Spark) == 0 && Count(flesh, Kind::Dust) == 3);
  for (int i = 0; i < 300; ++i) flesh.Simulate(1.0f / 60.0f);  // 5 s: every drop landed
  CHECK(Count(flesh, Kind::Blood) == 0 && Count(flesh, Kind::Stain) == blood);
  for (const Particle& q : flesh.p) CHECK(q.z == 0.0f && q.y > 50 && q.y < 350);  // stains on the floor around the feet (specks fly far)

  Particles crit;
  e.crit = true;
  crit.Hit(e);
  CHECK(Count(crit, Kind::Blood) == BloodDrops(2, true));

  Particles bone, hollow, armored, fire;
  e.crit = false;
  e.mat = Material::Bone;
  bone.Hit(e);
  CHECK(Count(bone, Kind::Blood) == 0 && Count(bone, Kind::Chip) == 8 && Count(bone, Kind::Dust) == 4);
  e.mat = Material::Hollow;
  hollow.Hit(e);
  CHECK(Count(hollow, Kind::Blood) == 0 && Count(hollow, Kind::Spark) == 11 && hollow.flashes.size() == 1);
  e.mat = Material::Armored;
  armored.Hit(e);
  CHECK(Count(armored, Kind::Blood) > 0 && Count(armored, Kind::Spark) == 11);
  e.mat = Material::Fire;
  fire.Hit(e);
  CHECK(Count(fire, Kind::Ember) == 16 && Count(fire, Kind::Blood) == 0);
  for (int i = 0; i < 40; ++i) bone.Simulate(1.0f / 20.0f);
  CHECK(Count(bone, Kind::Debris) > 0);  // chips bounce once, then lie on the floor

  Particles cap;  // decals are capped, oldest first
  cap.max_decals = 10;
  e.mat = Material::Flesh;
  for (int i = 0; i < 4; ++i) cap.Hit(e);
  for (int i = 0; i < 300; ++i) cap.Simulate(1.0f / 60.0f);
  CHECK(Count(cap, Kind::Stain) == 10);
}

TEST_CASE("gore: little blood for an ordinary hit, a lot for heavy damage") {
  CHECK(BloodDrops(1, false) < BloodDrops(2, false) && BloodDrops(2, false) * 2 < BloodDrops(3, false));
  CHECK(BloodDrops(3, false) < BloodDrops(1, true) && BloodDrops(1, true) < BloodDrops(0, false));  // a critical, a death
  CHECK(BloodDrops(2, true) == 100);  // a third less than it was (150)
  CHECK(BloodDrops(2, false) <= 68 / 2);  // half of what it was (68)
}

TEST_CASE("gore: the blood of a hit is one splash that thins out, not a field of like streaks") {
  // Many hits, all struck to the right: most stains lie near the feet, few far out, and the far ones are smaller.
  HitEvent e;
  e.x = e.y = 0;
  e.severity = 2;
  e.dir = 0;
  int all = 0, near_feet = 0, far_out = 0, runs = 0;
  double near_size = 0, far_size = 0;
  for (int hit = 0; hit < 60; ++hit) {
    Particles ps;
    ps.rng.s = 0x1234567u + 7919u * uint32_t(hit);
    ps.Hit(e);
    for (int i = 0; i < 200; ++i) ps.Simulate(1.0f / 60.0f);
    for (const Particle& q : ps.p) {
      if (q.kind != Kind::Stain) continue;
      const float far = std::hypot(q.x, q.y / 0.6f);
      ++all;
      runs += q.stretch > 1.3f;
      CHECK(far < 150.0f);  // it was up to 192, half of it past 87: a field of marks away from the fight, over walls too
      if (far < 50.0f) ++near_feet, near_size += q.size;
      if (far > 100.0f) ++far_out, far_size += q.size;
    }
  }
  CHECK(all == 60 * BloodDrops(2, false) && far_out > 0);
  CHECK(near_feet > all / 2 && far_out < all / 8);
  CHECK(far_size / far_out < 0.75 * near_size / near_feet);
  CHECK(runs > all / 4 && runs < all * 3 / 4);  // strokes and round drops both
}

TEST_CASE("gore: shapes (stains flat and drying, airborne drops lifted)") {
  Particle q;
  q.kind = Kind::Stain;
  q.x = 10;
  q.y = 20;
  q.size = 2;
  q.r = 0.5f;
  q.a = 0.8f;
  q.life = 30;
  q.age = 0;
  Shape s = ShapeOf(q);  // a round splat: the body 3 px across, its quad 1.8 times that for spikes and satellites
  CHECK(s.form == Form::Splat && Near(s.rx, 3.0 * 1.8) && Near(s.ry, 2.7) && Near(s.a, 0.8) && Near(s.r, 0.5));
  q.age = 6;  // spread 1.25, dried 35 %
  s = ShapeOf(q);
  CHECK(Near(s.rx, 3.75 * 1.8) && Near(s.r, 0.325));
  q.age = 29.25f;  // last quarter: fading
  CHECK(Near(ShapeOf(q).a, 0.8 * (1 - 0.975) / 0.25, 1e-3));  // 0.08
  q.stretch = 2.5f;  // a streak: the quad grows with it
  q.age = 0;
  CHECK(Near(ShapeOf(q).rx, 3.0 * 3.3) && Near(ShapeOf(q).stretch, 2.5));
  q.kind = Kind::Blood;
  q.stretch = 1;
  q.z = 30;
  q.age = 0;
  q.life = 4;
  s = ShapeOf(q);  // a drop at rest: round, its old size
  CHECK(Near(s.y, -10.0) && s.form == Form::Drop && !s.additive && Near(s.rx, 2.0) && Near(s.stretch, 1.0));
  q.vx = 50;  // flying right and falling (screen vy = vy - vz = 50): drawn out along that
  q.vz = -50;
  s = ShapeOf(q);  // a big drop (size 2) barely streaks: 0.4 / 2 of the full stretch
  CHECK(Near(s.stretch, 1.0 + std::hypot(50.0, 50.0) / 40.0 * 0.2) && Near(s.angle, 3.14159265 / 4, 1e-4));
  CHECK(Near(s.rx, 2.0 * s.stretch) && Near(s.rx, s.ry));
  q.size = 0.4f;  // a fine speck: the full streak
  CHECK(Near(ShapeOf(q).stretch, 1.0 + std::hypot(50.0, 50.0) / 40.0));
  q.size = 2;
  q.kind = Kind::Spark;
  CHECK(ShapeOf(q).additive && ShapeOf(q).form == Form::Blob);
  q.kind = Kind::Chip;  // a flake (1.3 times its size), a splinter longer still
  q.angle = 0.7f;
  q.stretch = 1;
  CHECK(ShapeOf(q).form == Form::Shard && Near(ShapeOf(q).rx, 2.6) && Near(ShapeOf(q).angle, 0.7));
  q.stretch = 4;
  CHECK(Near(ShapeOf(q).rx, 2.6 * 2.0) && Near(ShapeOf(q).stretch, 4.0));
  q.kind = Kind::Debris;  // lying flat
  CHECK(ShapeOf(q).form == Form::Shard && Near(ShapeOf(q).ry, ShapeOf(q).rx * 0.6));
  CHECK(HardEdge(Form::Shard) && !HardEdge(Form::Blob));
  // the shader's packed (z, w): stretch in sixteenths, the seed in the fraction
  CHECK(Near(ShapeParam(2.5f, 0.25f), 40.25) && Near(ShapeParam(1.0f, 1.0f), 16.999, 1e-4));
}

TEST_CASE("gore: stains run the way the drop flew, chips tumble and come in shapes") {
  CHECK(Near(SplatStretch(0), 1.0) && Near(SplatStretch(30), 1.0) && Near(SplatStretch(70), 2.0));
  CHECK(Near(SplatStretch(1000), 6.0));
  CHECK(Near(DropStretch(0), 1.0) && Near(DropStretch(1000), 8.0));
  // a fast drop flying right lands as a streak pointing right; a drip falling straight lands round
  Particles ps;
  Particle q;
  q.kind = Kind::Blood;
  q.z = 1;
  q.vx = 120;
  q.vz = -100;
  q.life = 4;
  q.size = 1;
  ps.p.push_back(q);
  q.vx = 0;
  q.vy = 0;
  ps.p.push_back(q);
  ps.Simulate(0.05f);
  CHECK(ps.p.size() == 2);
  if (ps.p.size() == 2) {
    CHECK(ps.p[0].kind == Kind::Stain && ps.p[1].kind == Kind::Stain);
    CHECK(ps.p[0].stretch > 2.0f && std::fabs(ps.p[0].angle) < 1e-3f);
    CHECK(Near(ps.p[1].stretch, 1.0));
  }
  // bone chips: every one turns while it flies, a third or so are splinters, the rest flakes
  HitEvent e;
  e.mat = Material::Bone;
  e.severity = 3;
  Particles bone;
  int splinters = 0, chips = 0;
  for (int i = 0; i < 20; ++i) bone.Hit(e);
  std::vector<float> before;
  for (const Particle& c : bone.p)
    if (c.kind == Kind::Chip) {
      ++chips;
      splinters += c.stretch > 1.5f;
      CHECK(c.spin != 0.0f && c.seed >= 0.0f && c.seed < 1.0f);
      before.push_back(c.angle);
    }
  CHECK(chips == 20 * 11 && splinters > chips / 5 && splinters < chips / 2);
  bone.Simulate(0.01f);
  size_t k = 0, turned = 0;
  for (const Particle& c : bone.p)
    if (c.kind == Kind::Chip) turned += std::fabs(c.angle - before[k++]) > 1e-5f;
  CHECK(turned == k);
}

TEST_CASE("gore: drips start at 75 % HP and quicken toward death") {
  CHECK(Near(DripRate(100, 100), 0.0));
  CHECK(Near(DripRate(75, 100), 0.0));     // scratched: no drops
  CHECK(Near(DripRate(74, 100), 0.5 + 4.5 * 0.01 / 0.75, 1e-3));
  CHECK(Near(DripRate(50, 100), 2.0));
  CHECK(Near(DripRate(30, 100), 3.2));
  CHECK(Near(DripRate(1, 100), 0.5 + 4.5 * 0.74 / 0.75, 1e-3));
  CHECK(Near(DripRate(0, 100), 0.0));      // dead: no more bleeding
  CHECK(Near(DripRate(5, 0), 0.0));        // max unknown: nothing
  CHECK(DripRate(40, 100) > DripRate(60, 100));
  DripClock c;
  CHECK(c.Step(7, 1.65f, 0.5f) == 0);      // 0.825
  CHECK(c.Step(7, 1.65f, 0.5f) == 1);      // 1.65 -> one drop, 0.65 carries
  CHECK(c.Step(7, 1.65f, 0.0f) == 0 && c.acc.count(7) == 1);  // a frame without clock time keeps the carry
  CHECK(c.Step(7, 1.65f, 0.5f) == 1);      // 1.475
  CHECK(c.Step(7, 0.0f, 0.5f) == 0 && c.acc.count(7) == 0);  // healed: the clock is dropped
  Particles ps;
  ps.Drip(100, 200, 30);
  CHECK(Count(ps, Kind::Blood) == 1 && Near(ps.p[0].z, 30.0));
  // it leaves the body already falling and thin: a streak, not a ball
  CHECK(ps.p[0].vz <= -40.0f && ps.p[0].size <= 0.65f && ShapeOf(ps.p[0]).stretch > 1.5f);
  for (int i = 0; i < 60; ++i) ps.Simulate(1.0f / 30.0f);
  CHECK(Count(ps, Kind::Blood) == 0 && Count(ps, Kind::Stain) == 1);  // it fell and stained the floor
  CHECK(Near(ps.p[0].stretch, 1.0) && ps.p[0].size >= 0.35f * 1.3f * 1.5f);  // straight down: a round splash, crowned
  CHECK(std::fabs(ps.p[0].x - 100) < 10 && std::fabs(ps.p[0].y - 200) < 5);  // under the creature
}

TEST_CASE("gore: particles and flashes carry their owner (the occlusion anchor, issue #2)") {
  HitEvent e;
  e.x = 100;
  e.y = 200;
  e.mat = Material::Hollow;  // sparks: particles and the impact flash
  e.severity = 2;
  e.owner = 0x870087;
  Particles ps;
  ps.Hit(e);
  CHECK(!ps.p.empty() && ps.flashes.size() == 1);
  for (const Particle& q : ps.p) CHECK(q.owner == 0x870087);
  CHECK(ps.flashes[0].owner == 0x870087);
  e.owner = -1;  // no owner: drawn ungated, as before the occlusion map
  Particles none;
  none.Hit(e);
  for (const Particle& q : none.p) CHECK(q.owner == -1);
  Particles drip;
  drip.Drip(10, 20, 40, 0x1234);
  drip.Drip(10, 20, 40);
  CHECK(drip.p.size() == 2 && drip.p[0].owner == 0x1234 && drip.p[1].owner == -1);
}

TEST_CASE("gore: the heroes a player makes bleed with every weapon") {
  const std::string root = PSTF_SOURCE_DIR;
  const auto read = [&](const char* name) {
    std::ifstream f(root + "/data/" + name);
    return std::string(std::istreambuf_iterator<char>(f), {});
  };
  MaterialTable t;
  CHECK(ParseHitmat(read("hitmat.2da"), &t));
  ParseArmorList(read("hitarmor.tsv"), &t);
  for (const auto& h : pstf::chargen::kHeroes)
    for (int i = 0; i < pstf::chargen::kBodies; ++i) CHECK_MSG(t.Of(0xF000 + h.first + i) == Material::Flesh, h.id);
  CHECK(t.Of(0xF010) == Material::Metal);  // the drone and Nordom keep their sparks
  CHECK(t.Of(0xF034) == Material::Metal);
}
