// SPDX-License-Identifier: GPL-2.0-or-later
// What floats in the air (modules/atmosphere/particles_logic.h).
#include "mini_test.h"

#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

#include "modules/atmosphere/particles_logic.h"

using namespace pstf::atmosphere;
namespace {
float Of(const AreaMotes& a, Mote k) { return a.amount[int(k)]; }
bool Near(double a, double b, double eps = 1e-4) { return std::fabs(a - b) < eps; }
ParticleTable Shipped() {
  std::ifstream f(std::string(PSTF_SOURCE_DIR) + "/data/particles.tsv", std::ios::binary);
  return ParseParticles(std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()));
}
}  // namespace

TEST_CASE("particles: rows, painted fires, the first that fits, broken lines are left out") {
  const ParticleTable t = ParseParticles("# x\r\nAR0400 ash 30 dust 300 # soot\r\nar04?? dust 10\nAR0500 none\nAR0600 glitter 5\nAR0700 dust\nAR0800\n"
                                         "TOOLONGNAME dust 1\nfire ar0402 10 20 30 50\nfire AR0402 10 20\nfire AR0402 1 1 0 50\n");
  CHECK(t.areas.size() == 3 && t.fires.size() == 1);
  bool own = false;
  CHECK(Near(Of(MotesFor(t, "ar0400", 0, &own), Mote::Ash), 0.3) && own && Near(Of(MotesFor(t, "AR0400", 0), Mote::Dust), 2.0));  // at most 200 %
  CHECK(Near(Of(MotesFor(t, "AR0499", 0), Mote::Dust), 0.1) && Of(MotesFor(t, "AR0500", 0, &own), Mote::Dust) == 0 && own);
  CHECK(!std::strcmp(t.fires[0].wed, "AR0402") && t.fires[0].x == 10 && t.fires[0].y == 20 && t.fires[0].width == 30 && Near(t.fires[0].power, 0.5));
}

TEST_CASE("particles: an area nobody listed goes by its type") {
  bool own = true;
  const float room = Of(MotesFor({}, "XX0001", 0, &own), Mote::Dust), out = Of(MotesFor({}, "XX0001", 0x401), Mote::Dust), deep = Of(MotesFor({}, "XX0001", 0x20), Mote::Dust);
  CHECK(!own && out > 0 && out < room && room < deep);
  CHECK(Of(MotesFor({}, "XX0001", 0x11), Mote::Spores) > 0 && Of(MotesFor({}, "XX0001", 0x401), Mote::Spores) == 0);
}

TEST_CASE("particles: the shipped table") {
  const ParticleTable t = Shipped();
  CHECK(t.areas.size() >= 118 && t.fires.size() >= 19);
  auto of = [&](const char* wed, Mote k) { return Of(MotesFor(t, wed, 0), k); };
  CHECK(of("AR0202", Mote::Dust) >= 0.9f && of("AR0202", Mote::Sparks) == 0);                           // the Mortuary
  CHECK(of("AR1000", Mote::Ash) >= 1 && of("AR1000", Mote::Sparks) > 0 && of("AR0501", Mote::Sparks) > 0);  // Baator, the Foundry
  CHECK(of("AR0610", Mote::Spores) >= 1 && of("AR0700", Mote::Sand) > 0 && of("AR0400", Mote::Sand) == 0);
  for (const PaintedFire& f : t.fires) {
    bool own = false;
    MotesFor(t, f.wed, 0, &own);
    CHECK_MSG(own, f.wed);
  }
}

TEST_CASE("particles: they stay near their cell, fade in and out, and there are as many as asked for") {
  for (int k = 0; k < kMotes; ++k) {
    const Mote kind = Mote(k);
    const float cell = MoteCell(kind), reach = MoteReach(kind);
    int full = 0, third = 0;
    for (int c = 0; c < 3000; ++c) {
      const int cx = c % 60 - 30, cy = c / 60 - 25;
      CHECK(!SpeckAt(kind, cx, cy, 0, 33.3, 0).on);
      third += SpeckAt(kind, cx, cy, 0, 33.3, 0.33f).on;
      const Speck s = SpeckAt(kind, cx, cy, 0, 33.3, 1);
      if (!s.on) continue;
      ++full;
      CHECK(s.x >= cx * cell - reach && s.x <= (cx + 1) * cell + reach && s.y >= cy * cell - reach && s.y <= (cy + 1) * cell + reach);
      CHECK(s.y <= s.foot && s.alpha > 0 && s.alpha <= 1 && s.size < 2.5f);
      // no jumps: a hundredth of a second later it is a pixel or two further, or has just come or gone while faint
      const Speck n = SpeckAt(kind, cx, cy, 0, 33.31, 1);
      if (n.on && s.alpha > 0.05f) CHECK(std::fabs(n.x - s.x) < 2 && std::fabs(n.y - s.y) < 2);
      if (!n.on) CHECK(s.alpha < 0.05f);
    }
    CHECK_MSG(full > 1900 && third > full * 0.25 && third < full * 0.42, MoteName(kind));
  }
  const Speck a = SpeckAt(Mote::Dust, 3, 4, 0, 50, 1), b = SpeckAt(Mote::Dust, 3, 4, 1, 50, 1);
  CHECK(a.x != b.x);  // over 100 % = another set, not the same twice
}

TEST_CASE("particles: ash and sand are darker than what they fly over, never white specks") {
  int seen = 0;
  for (const Mote k : {Mote::Ash, Mote::Sand})
    for (int c = 0; c < 200; ++c) {
      const Speck s = SpeckAt(k, c, 3, 0, 20, 1);
      if (!s.on) continue;
      ++seen;
      CHECK(s.glow == 0 && pstf::lighting::Luma(s.color) < 0.3f);
    }
  CHECK(seen > 200);
}

TEST_CASE("particles: embers rise from their fire, redden and die within four seconds") {
  const Fire torch{500, 300, 340, 10, 1}, pit{500, 300, 340, 100, 1.4f};
  CHECK(EmberCount(torch, 1) >= 3 && EmberCount(torch, 1) <= 9 && EmberCount(pit, 1) > EmberCount(torch, 1) * 3 && EmberCount(pit, 2) <= 40);
  CHECK(EmberCount(torch, 0) == 0 && EmberCount({0, 0, 0, 10, 0}, 1) == 0);
  int on = 0;
  for (int k = 0; k < 5; ++k)
    for (int i = 0; i < 2000; ++i) {
      const Speck s = EmberAt(torch, k, i * 0.02);
      if (!s.on) continue;
      ++on;
      CHECK(s.glow == 1 && s.foot == 340 && s.x > 430 && s.x < 570 && s.y < 304 && s.y > 110);
      CHECK(s.color.r > s.color.g && s.color.g > s.color.b);
      const Speck n = EmberAt(torch, k, i * 0.02 + 0.01);
      if (n.on && s.alpha > 0.1f && n.alpha > 0.1f) CHECK(n.y < s.y);  // up, never down
    }
  CHECK(on > 5000);
}

TEST_CASE("particles: nothing on the map screen, never thinner than a pixel") {
  CHECK(FarFade(0.5f) == 1 && FarFade(2.0f) == 1 && FarFade(3.5f) == 0 && FarFade(2.6f) > 0 && FarFade(2.6f) < 1);
  float size = 0.5f, alpha = 0.8f;
  AtLeastAPixel(2, &size, &alpha);
  CHECK(Near(size, 1.24) && alpha < 0.8f && alpha > 0.2f);
  AtLeastAPixel(0.5f, &size, &alpha);
  CHECK(Near(size, 1.24));
}
