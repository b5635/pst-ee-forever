// SPDX-License-Identifier: GPL-2.0-or-later
#include <cmath>
#include <cstring>

#include "mini_test.h"
#include "modules/deaths/death_logic.h"

using namespace pstf::deaths;

TEST_CASE("deaths: pieces by BG2's rule, the elements by any killing blow") {
  const Options o;
  for (uint32_t bits : {0u, 0x10u, 0x100u}) {  // crushing, piercing, slashing
    CHECK(DeathOf(bits, -9, Body::Flesh, false, o) == Death::Gibs);
    CHECK(DeathOf(bits, -8, Body::Flesh, false, o) == Death::None);
    CHECK(DeathOf(bits, -9, Body::Hard, false, o) == Death::Break);
    CHECK(DeathOf(bits, -30, Body::Thin, false, o) == Death::None);
    CHECK(DeathOf(bits, -30, Body::Flesh, true, o) == Death::None);
  }
  for (uint32_t bits : {0x80u, 0x40u, 0x20u, 0x800u}) CHECK(DeathOf(bits, -30, Body::Flesh, false, o) == Death::None);  // missile, magic, poison, stunning
  for (int hp : {0, -40}) {
    CHECK(DeathOf(0x2, hp, Body::Flesh, false, o) == Death::Ice);
    CHECK(DeathOf(0x400, hp, Body::Hard, false, o) == Death::Ice);
    CHECK(DeathOf(0x8, hp, Body::Flesh, false, o) == Death::Burnt);
    CHECK(DeathOf(0x200, hp, Body::Flesh, false, o) == Death::Burnt);
    CHECK(DeathOf(0x4, hp, Body::Flesh, false, o) == Death::Shocked);
    CHECK(DeathOf(0x1, hp, Body::Flesh, false, o) == Death::Acid);
  }
}

TEST_CASE("deaths: a party member keeps the body; each switch only its own") {
  const Options o;
  CHECK(DeathOf(0x2, 0, Body::Flesh, true, o) == Death::None);
  CHECK(DeathOf(0x1, 0, Body::Flesh, true, o) == Death::None);
  CHECK(DeathOf(0x8, 0, Body::Flesh, true, o) == Death::Burnt);
  CHECK(DeathOf(0x4, 0, Body::Flesh, true, o) == Death::Shocked);
  for (int i = 0; i < static_cast<int>(Death::Count); ++i)
    for (float t = 0; t < 20; t += 0.1f)
      if (static_cast<Death>(i) != Death::Gibs && static_cast<Death>(i) != Death::Break && static_cast<Death>(i) != Death::Ice && static_cast<Death>(i) != Death::Acid)
        CHECK(!LookAt(static_cast<Death>(i), t, true).gone);
  Options n;
  n.elements = false;
  CHECK(DeathOf(0x2, -20, Body::Flesh, false, n) == Death::None && DeathOf(0, -20, Body::Flesh, false, n) == Death::Gibs);
  n = Options();
  n.gibs = false;
  CHECK(DeathOf(0, -20, Body::Flesh, false, n) == Death::None && DeathOf(0x2, -20, Body::Flesh, false, n) == Death::Ice && Allowed(Death::Stone, n));
}

TEST_CASE("deaths: stone and ice stand, crack and break; char stays; acid rots to nothing") {
  for (Death d : {Death::Stone, Death::Ice}) {
    const float end = BreakAt(d, false);
    CHECK(end > 1.5f && end < 6);
    const Look a = LookAt(d, end * 0.5f, false), b = LookAt(d, end - 0.01f, false), c = LookAt(d, end, false);
    CHECK(a.hold && a.shaded && a.crack == 0 && a.stone + a.ice > 0.99f);
    CHECK(b.crack > 0.9f && !b.gone && c.gone && !c.shaded);
  }
  CHECK(BreakAt(Death::Stone, true) < 0 && LookAt(Death::Stone, 100, true).stone == 1);
  const Look f = LookAt(Death::Burnt, 60, false), s = LookAt(Death::Shocked, 60, false);
  CHECK(f.burnt == 1 && f.ember == 0 && !f.hold && f.shaded && s.burnt > 0.8f && !s.gone);
  float last = -1;
  for (float t = 0; t < 8.0f; t += 0.05f) {
    const Look l = LookAt(Death::Acid, t, false);
    CHECK(l.rot >= last && !l.hold && !l.gone);
    last = l.rot;
  }
  CHECK(last > 0.9f && LookAt(Death::Acid, 8.01f, false).gone);
}

TEST_CASE("deaths: lightning twitches a little, less and less, then lies still") {
  int early = 0, late = 0, most = 0;
  for (uint32_t seed = 1; seed < 40; ++seed)
    for (float t = 0; t < 12; t += 1 / 30.0f) {
      const int k = Twitch(t, 14, seed);
      CHECK(k >= 0 && k <= 3);
      if (t < 1.3f || t >= 6) CHECK(k == 0);
      (t < 3.6f ? early : late) += k;
      if (k > most) most = k;
    }
  CHECK(most >= 2 && early > late * 2 && late > 0);
  CHECK(Twitch(2, 3, 1) == 0);  // a body with next to no fall
}

TEST_CASE("deaths: a body keeps its depth while it stands, falls or flies apart, a lying one does not") {
  CHECK(Upright(Death::Stone, 1.0f, false));
  CHECK(Upright(Death::Ice, BreakAt(Death::Ice, false) + 0.5f, false));
  CHECK(!Upright(Death::Ice, BreakAt(Death::Ice, false) + 3.0f, false));
  CHECK(Upright(Death::Stone, 100.0f, true));  // a companion stands as stone until raised
  CHECK(Upright(Death::Gibs, 0.5f, false));
  CHECK(Upright(Death::Burnt, 0.5f, false));
  CHECK(!Upright(Death::Burnt, 2.0f, false));
  CHECK(!Upright(Death::None, 0.0f, false));
}

TEST_CASE("deaths: gibs fly, drip, come to rest and stay until the corpse goes") {
  Pieces ps;
  ps.Gibs(7, 100, 200, 70);
  CHECK(ps.p.size() == 10);
  std::vector<Splash> blood;
  for (int i = 0; i < 90; ++i) ps.Step(1 / 30.0f, &blood);
  int landed = 0, drops = 0;
  for (const Splash& s : blood) (s.landed ? landed : drops)++;
  CHECK(landed >= 10 && drops > 20);
  for (const Piece& q : ps.p) {
    CHECK(q.landed && q.z == 0 && q.frame >= q.first && q.frame < q.first + kGibTurn && q.frame < kGibFrames);
    CHECK(std::fabs(q.x - 100) < 160 && std::fabs(q.y - 200) < 130 && q.Alpha() == 1);
  }
  for (int i = 0; i < 3600; ++i) ps.Step(0.1f, &blood);  // six minutes
  CHECK(ps.p.size() == 10 && ps.p[0].Alpha() == 1);
  ps.Release(8);
  ps.Step(0.1f, &blood);
  CHECK(ps.p.size() == 10 && ps.p[0].Alpha() == 1);
  ps.Release(7);
  for (int i = 0; i < 10; ++i) ps.Step(0.1f, &blood);
  CHECK(ps.p.size() == 10 && ps.p[0].Alpha() < 0.6f);
  for (int i = 0; i < 12; ++i) ps.Step(0.1f, &blood);
  CHECK(ps.p.empty());
}

TEST_CASE("deaths: ice, stone and hard bodies fall to BG2's lumps; settled ones lie at once, the same as they fell") {
  for (Death d : {Death::Stone, Death::Ice, Death::Break}) {
    Pieces a, b;
    a.rng.s = b.rng.s = 99;
    a.Shatter(3, 80, 185, 70, d, 1);
    b.Shatter(3, 80, 185, 70, d, 1);
    CHECK(a.p.size() >= 26 && a.p.size() <= 36);
    for (const Piece& q : a.p) CHECK(!q.gib && q.frame >= kChunkFirst && q.frame < kChunkFirst + kChunks && q.z > 0 && q.z < 70);
    for (int i = 0; i < 150; ++i) a.Step(1 / 30.0f, nullptr);
    b.Settle(3);
    CHECK(a.p.size() == b.p.size());
    for (size_t i = 0; i < a.p.size(); ++i) CHECK(b.p[i].landed && b.p[i].x == a.p[i].x && b.p[i].y == a.p[i].y);
  }
}

TEST_CASE("deaths: the chips of a cold hit are gone within two seconds, more for a bigger hit, and leave the dead's pieces alone") {
  Pieces ps;
  ps.Shatter(3, 0, 0, 70, Death::Ice, 1);
  const size_t body = ps.p.size();
  ps.Chips(3, 0, 0, 70, 0.4f);
  const size_t few = ps.p.size() - body;
  ps.Chips(3, 0, 0, 70, 1.6f);
  CHECK(few >= 8 && ps.p.size() - body - few > few);
  for (int i = 0; i < 54; ++i) ps.Step(1 / 30.0f, nullptr);
  ps.Step(1 / 30.0f, nullptr);
  CHECK(ps.p.size() == body);
}

TEST_CASE("deaths: BC3 blocks") {
  // alpha 255 / 0 by index, colour red / blue: the first texel of each kind
  uint8_t b[16] = {255, 0, 0x08, 0, 0, 0, 0, 0, 0x00, 0xF8, 0x1F, 0x00, 0x04, 0, 0, 0};
  uint8_t out[4 * 4 * 4];
  DecodeBc3(b, 4, 4, out, 16);
  CHECK(out[0] == 255 && out[2] == 0 && out[3] == 255);   // red, opaque
  CHECK(out[4] == 0 && out[6] == 255 && out[7] == 0);      // blue, clear
  Atlas a;
  CHECK(!ParseGibs({'P', 'F', 'G', '2', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, &a));
}
