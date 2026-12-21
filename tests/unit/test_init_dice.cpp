// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for the initiative dice: the d10 (src/modules/rolls/d10.h) and the throw (src/modules/tbc/init_dice.h).
#include <cmath>
#include <string>
#include <vector>

#include "mini_test.h"
#include "modules/rolls/d10.h"
#include "modules/tbc/init_dice.h"

using namespace pstf;
using namespace pstf::tbc;
namespace r10 = pstf::rolls::d10;
namespace r3 = pstf::rolls::die3d;

TEST_CASE("d10 mesh: ten flat kites wound outward, every number once, opposite faces sum to 11") {
  const r10::Mesh& m = r10::D10();
  int seen[11] = {};
  for (int f = 0; f < r10::kFaces; ++f) {
    ++seen[m.num[f]];
    const r3::V3 n = r10::FaceNormal(f), c = r10::FaceCentre(f);
    CHECK(r3::Dot(n, c) > 0);
    for (int k = 0; k < 4; ++k) CHECK(std::fabs(r3::Dot(m.v[m.f[f][k]] - c, n)) < 1e-9);  // flat
    for (int j = 0; j < r10::kFaces; ++j)
      if (r3::Len(r10::FaceCentre(j) + c) < 1e-9) CHECK(m.num[f] + m.num[j] == 11);
  }
  for (int n = 1; n <= 10; ++n) CHECK(seen[n] == 1);
  double rmax = 0;
  for (const auto& v : m.v) rmax = std::fmax(rmax, r3::Len(v));
  CHECK(std::fabs(rmax - 1) < 1e-12);
}

TEST_CASE("d10 rest pose: each number lies on top, its pole up the screen") {
  for (int n = 1; n <= 10; ++n) {
    const r3::M3 p = r10::RestPose(n);
    const int f = r10::FrontFace(p);
    CHECK(r10::D10().num[f] == n);
    const r3::V3 up = r3::Mul(p, r10::D10().v[r10::D10().f[f][0]] - r10::NumberCentre(f));
    CHECK(up.y > 0.3 && std::fabs(up.x) < 0.2 * up.y);
  }
}

namespace {
InitThrow Throw8(uint32_t seed, std::vector<InitDieSpec>* specs) {
  // eight dice scattered over a 1920 x 1080 UI, clear of a banner and the bottom bar (as in game)
  const double r = InitDieRadius(1080);
  const std::vector<InitRect> avoid = {{710, 220, 1210, 300}, {0, 930, 1920, 1080}};
  const auto spots = InitScatterSpots(8, 1920, 1080, r, seed, avoid);
  for (int i = 0; i < 8; ++i) specs->push_back({100 + i, 1 + (i * 3) % 10, spots[i].x, spots[i].y, seed + i});
  InitThrow t;
  t.Simulate(*specs, 1920, 1080, r, seed);
  return t;
}
}  // namespace

TEST_CASE("init dice scatter: spots spread over the screen, apart, clear of the banner and the bar") {
  const double r = InitDieRadius(1080);
  CHECK(r > 60 && r < 72);  // ~13 % of the screen's height across, as the clip's dice
  const std::vector<InitRect> avoid = {{710, 220, 1210, 300}, {0, 930, 1920, 1080}};
  const auto s = InitScatterSpots(12, 1920, 1080, r, 5, avoid);
  CHECK(s.size() == 12);
  double minx = 1e9, maxx = 0;
  for (size_t i = 0; i < s.size(); ++i) {
    minx = std::fmin(minx, s[i].x), maxx = std::fmax(maxx, s[i].x);
    CHECK(!(s[i].x > 710 && s[i].x < 1210 && s[i].y > 220 && s[i].y < 300));
    CHECK(s[i].y < 930);
    for (size_t j = i + 1; j < s.size(); ++j) CHECK(std::hypot(s[i].x - s[j].x, s[i].y - s[j].y) > 2 * r);
  }
  CHECK(maxx - minx > 1000);  // over the whole width, not in one clump
}

TEST_CASE("init dice throw: thrown in from off screen, all from one side; each comes to rest on its roll near its spot") {
  for (uint32_t seed : {1u, 77u, 12345u, 0xBEEFu}) {
    std::vector<InitDieSpec> specs;
    const InitThrow t = Throw8(seed, &specs);
    const double r = t.Radius();
    CHECK(t.Dice().size() == 8);
    for (size_t i = 0; i < t.Dice().size(); ++i) {
      const InitSimDie& d = t.Dice()[i];
      CHECK(!t.Started(i, d.start_ms - 1) && t.Started(i, d.start_ms));
      const InitDieAt a0 = t.At(i, d.start_ms);
      const bool off = a0.x < -r || a0.x > 1920 + r || a0.y < -r || a0.y > 1080 + r;
      CHECK_MSG(off, ("die " + std::to_string(i) + " starts on screen").c_str());
      if (t.Side() == 0) CHECK(a0.x < 0);  // the throw's side
      if (t.Side() == 1) CHECK(a0.x > 1920);
      if (t.Side() == 2) CHECK(a0.y > 1080);
      if (t.Side() == 3) CHECK(a0.y < 0);
      const InitDieAt e = t.At(i, 1e9);
      CHECK(e.stopped && e.z == 0);
      CHECK(r10::D10().num[r10::FrontFace(e.pose)] == specs[i].roll);
      CHECK(r3::PoseDistance(e.pose, d.rest) < 1e-6);  // flat on its face, no snap needed
      CHECK(r3::Mul(e.pose, r10::FaceNormal(r10::FaceOf(specs[i].roll))).z > 0.98);
      CHECK(e.x >= 0 && e.x <= 1920 && e.y >= 0 && e.y <= 1080);
      // flies, bounces, rolls: still about half a second after the throw (the clip), knocks add a little
      CHECK(d.stop_ms - d.start_ms > 250 && d.stop_ms - d.start_ms < 1300);
    }
    CHECK(t.SettleMs() < kEnterMs + kStaggerMs + 1300);
    CHECK(t.EndMs() == t.SettleMs() + kHoldMs + kFadeMs);
  }
}

TEST_CASE("init dice: the turn between samples is continuous (no jump from frame to frame)") {
  std::vector<InitDieSpec> specs;
  const InitThrow t = Throw8(31337, &specs);
  for (size_t i = 0; i < t.Dice().size(); ++i) {
    r3::M3 prev = t.At(i, 0).pose;
    for (double ms = 4; ms < t.SettleMs() + 50; ms += 4) {
      const r3::M3 p = t.At(i, ms).pose;
      CHECK(r3::PoseDistance(prev, p) < 0.45);  // < 26 degrees in 4 ms
      prev = p;
    }
  }
}

TEST_CASE("init dice: dice at rest are turned their own ways, not all alike") {
  std::vector<InitDieSpec> specs;
  const InitThrow t = Throw8(99, &specs);
  int differ = 0;
  for (size_t i = 0; i < 8; ++i) {
    const r3::M3 a = t.Dice()[i].rest, b = r10::RestPose(specs[i].roll);
    const r3::V3 pole = r10::D10().v[r10::D10().f[r10::FaceOf(specs[i].roll)][0]];
    const r3::V3 pa = r3::Mul(a, pole), pb = r3::Mul(b, pole);
    if (std::fabs(std::atan2(pa.y, pa.x) - std::atan2(pb.y, pb.x)) > 0.3) ++differ;
  }
  CHECK(differ >= 4);
}

TEST_CASE("init dice throw: thrown from one side, a few dice usually knock into each other") {
  int knocks = 0;
  for (uint32_t seed = 1; seed <= 20; ++seed) {
    std::vector<InitDieSpec> specs;
    knocks += Throw8(seed * 7919u, &specs).Knocks();
  }
  CHECK(knocks >= 5);  // over 20 throws of 8: dice meet now and then, by chance, not every time
}

TEST_CASE("init dice sounds: one landing per die; a handful together plays the handful recording") {
  std::vector<InitDieSpec> specs;
  const InitThrow t = Throw8(2024, &specs);
  int landings = 0;
  for (const auto& s : t.Sounds()) landings += s.die >= 0;
  CHECK(landings >= 8 && landings <= 8 + 2 * t.Knocks());  // one landing each (the recordings carry the bounces), + hard knocks
  for (const auto& s : t.Sounds()) CHECK(s.kind == InitSoundKind::Landing && s.strength > 1);
  // three together -> one handful + the two loudest singles; two apart -> each its own
  std::vector<InitSound> all = {{100, InitSoundKind::Landing, 2, 0}, {130, InitSoundKind::Landing, 5, 1},
                                {160, InitSoundKind::Landing, 3, 2}, {400, InitSoundKind::Landing, 2, 3},
                                {600, InitSoundKind::Landing, 2, 4}};
  const auto pick = PickSounds(all);
  CHECK(pick.size() == 5);
  CHECK(pick[0].i == 0 && pick[0].kind == InitSoundKind::Many);
  CHECK(pick[1].i == 1 && pick[1].kind == InitSoundKind::Landing);  // the two loudest of the three, over the handful
  CHECK(pick[2].i == 2 && pick[2].kind == InitSoundKind::Landing);
  CHECK(pick[3].i == 3 && pick[4].i == 4);
  // never more than kSoundBurst at once
  std::vector<InitSound> many;
  for (int k = 0; k < 12; ++k) many.push_back({k * 40.0, InitSoundKind::Landing, 2, k});
  const auto p2 = PickSounds(many);
  for (size_t k = 0; k < p2.size(); ++k) {
    int in_window = 0;
    for (size_t j = 0; j <= k; ++j) in_window += many[p2[k].i].ms - many[p2[j].i].ms < kSoundWindowMs;
    CHECK(in_window <= kSoundBurst);
  }
  CHECK(InitSoundRes(InitSoundKind::Landing, 5) == "PFDTHR2");
  CHECK(InitSoundRes(InitSoundKind::Many, 4) == "PFDMNY2");
}

TEST_CASE("init dice looks: red for foes, one per companion, bone for anyone else") {
  CHECK(InitStyleFor("Morte", false, true).c.base[0] > 100);  // red
  CHECK(InitStyleFor("", true, false).mat == DieMat::Ink);    // the Nameless One by party slot
  CHECK(InitStyleFor("Morte", false, false).c.base[1] > InitStyleFor("Morte", false, false).c.base[0]);  // green
  CHECK(InitStyleFor("Dak'kon", false, false).mat == DieMat::Gem);
  CHECK(InitStyleFor("DAKKON", false, false).mat == DieMat::Gem);
  CHECK(InitStyleFor("Annah", false, false).mat == DieMat::Smoke);
  CHECK(InitStyleFor("Annah", false, false).c.base[0] < 80);  // never mistaken for a foe's red die
  CHECK(InitStyleFor("Grace", false, false).mat == DieMat::Gem);
  CHECK(InitStyleFor("Nordom", false, false).mat == DieMat::Metal);
  CHECK(InitStyleFor("Ignus", false, false).mat == DieMat::Fire);
  CHECK(InitStyleFor("Vhailor", false, false).mat == DieMat::Metal);
  CHECK(std::string(InitStyleFor("Thug", false, false).name) == "bone");
}

TEST_CASE("init dice timeline: banner pops then holds, everything fades after the hold") {
  CHECK(BannerScale(0) > 1.14 && BannerScale(kBannerPopMs) == 1);
  CHECK(BannerAlpha(-1, 2000) == 0 && BannerAlpha(500, 2000) == 1);
  CHECK(BannerAlpha(2000 + kFadeMs, 2000) == 0);
  const InitLift lo = LiftAt(0, 50), hi = LiftAt(100, 50);
  CHECK(lo.scale == 1 && hi.scale > lo.scale && hi.shadow_dy > lo.shadow_dy && hi.shadow_alpha < lo.shadow_alpha &&
        hi.shadow_size > lo.shadow_size);
}

#include "modules/tbc/hud.h"

TEST_CASE("init dice menu: one menu, the mouse goes through every item, portraits wait for the dice") {
  const std::string m = BuildInitDiceMenu();
  CHECK(m.find("name 'PSTF_INIT'") != std::string::npos);
  CHECK(m.find("enabled \"not pstfThru and (pstfIni.on)\"") != std::string::npos);
  CHECK(m.find("pstfIniL16") != std::string::npos && m.find("pstfIniL17") == std::string::npos);
  CHECK(m.find("pstfIniText = pstfTx('tbc.roll_initiative')") != std::string::npos);  // "ROLL FOR INITIATIVE!" (text_en.inc)
  const std::string hud = BuildHudMenu(false);
  CHECK(hud.find("pstfTbc.on and not pstfTbc.ini and pstfTbc.cards[i]") != std::string::npos);
  CHECK(hud.find("pstfIniGuard(world)") != std::string::npos);
  HudView v;
  v.on = true;
  v.init_roll = true;
  CHECK(BuildHudLua(v).find(",ini=true") != std::string::npos);
}
