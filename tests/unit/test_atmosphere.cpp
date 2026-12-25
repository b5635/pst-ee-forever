// SPDX-License-Identifier: GPL-2.0-or-later
// The air and Sigil's rain (modules/atmosphere/atmosphere_logic.h).
#include "mini_test.h"

#include <cmath>
#include <fstream>
#include <iterator>

#include "modules/atmosphere/atmosphere_logic.h"

using namespace pstf::atmosphere;
namespace {
bool Near(double a, double b, double eps = 1e-4) { return std::fabs(a - b) < eps; }
pstf::lighting::SceneMap FlatMap(int w, int h) {
  pstf::lighting::SceneMap m;
  m.w = w, m.h = h, m.texel = 2, m.unit = 0.0625f;
  m.data.assign(size_t(w) * h * 2, 0);
  return m;
}
void Raise(pstf::lighting::SceneMap* m, int x, int y, int px) {  // area px
  const size_t i = (size_t(y / 2) * m->w + x / 2) * 2;
  m->data[i] = uint8_t(px * 16), m->data[i + 1] = uint8_t((px * 16) >> 8);
}
}  // namespace

TEST_CASE("atmosphere: fog.tsv rows, the first that fits, a room without a row has no fog") {
  const auto t = ParseAreaAir("# header\r\nAR0400 65 100 2 2 2\r\nar04?? 20 300 1 1 1 4\nTOOLONGNAME 1 1 1 1 1\nAR0500 10\nAR0600 5 5 0 0 0\n\n");
  CHECK(t.size() == 2);  // too long a name, too few numbers and black air are left out
  const AreaAir a = AirFor(t, "ar0400");
  CHECK(Near(a.fog, 0.65) && Near(a.haze, 1.0) && Near(a.hue.r, 1.0) && Near(a.hue.b, 1.0));  // the hue at luma 1
  const AreaAir b = AirFor(t, "AR0405");
  CHECK(Near(b.fog, 0.2) && Near(b.haze, 2.0));  // clamped to 200 %
  CHECK(a.wind == 0.0f && Near(b.wind, 4.0));    // the last column may be left out: no wind
  const AreaAir none = AirFor(t, "AR0502");
  CHECK(none.rain == 0.0f);
  CHECK(none.fog == 0.0f && Near(none.haze, 0.4) && !none.pattern[0]);
  CHECK(!AirFor(t, "AR04").pattern[0] && !AirFor(t, "AR0400X").pattern[0]);
}

TEST_CASE("atmosphere: fog lies on the floor, is thicker at night and stands still with the world") {
  CHECK(FogFall(0) == 1.0f && FogFall(-5) == 1.0f && FogFall(kFogTop) == 0.0f && FogFall(400) == 0.0f);
  CHECK(BodyFogFall(-3) == 1.0f && Near(BodyFogFall(18), 0.5) && BodyFogFall(36) == 0.0f && BodyFogFall(70) == 0.0f);
  CHECK(Near(FogFall(42), 0.36788 * 0.72, 1e-3));
  for (float h = 1; h < 150; h += 1) CHECK(FogFall(h) < FogFall(h - 1));
  CHECK(FogFall(20) > 0.5f && FogFall(90) < 0.06f);  // knees in it, heads out of it
  CHECK(Near(FogForHour(0, true), 0.65) && Near(FogForHour(1, true), 1.0) && Near(FogForHour(5, true), 1.0));
  CHECK(FogForHour(0, false) == 1.0f);  // no day underground, so none of the day's cut
  CHECK(AirClock(10, 16, true) == 10.016);
  CHECK(AirClock(10, 16, false) == 10.0);    // paused
  CHECK(AirClock(10, 60000, true) == 10.1);  // back from a loading screen: no jump
}

TEST_CASE("atmosphere: only Sigil's streets have rain in the shipped fog.tsv") {
  std::ifstream f(std::string(PSTF_SOURCE_DIR) + "/data/fog.tsv", std::ios::binary);
  const auto t = ParseAreaAir(std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()));
  std::string wet;
  for (const AreaAir& a : t)
    if (a.rain > 0) wet += std::string(a.pattern) + " ";
  // Rooms: the Mortuary and a burnt house have fog, the smoky bar only haze, a plain house nothing of its own.
  CHECK(Near(AirFor(t, "AR0202").fog, 0.5) && AirFor(t, "AR3012").fog > 0.0f);
  CHECK(AirFor(t, "AR0402").fog == 0.0f && Near(AirFor(t, "AR0402").haze, 1.2));
  CHECK(!AirFor(t, "AR0103").pattern[0]);
  CHECK(wet == "AR0100 AR0101 AR0200 AR0300 AR0301 AR0400 AR0401 AR0405 AR0500 AR0600 ");
}

TEST_CASE("atmosphere: showers last 5 to 10 minutes and as many slots have one as `chance` says") {
  int n = 0;
  for (uint32_t i = 0; i < 4000; ++i) {
    const Shower s = ShowerOf(i, 35);
    n += s.falls;
    CHECK(s.length >= 300 && s.length <= 600 && s.start >= 0 && s.start + s.length <= 900.01f);
    CHECK(s.strength >= 0.55f && s.strength <= 1.0f);
    CHECK(!ShowerOf(i, 0).falls && ShowerOf(i, 100).falls);
  }
  CHECK(n > 4000 * 0.32 && n < 4000 * 0.38);
  double rain = 0;
  for (uint32_t t = 0; t < kSlotTicks * 400; t += 150) rain += WeatherAt(t, 35).rain > 0.01f;
  rain /= kSlotTicks * 400 / 150;
  CHECK(rain > 0.13 && rain < 0.22);  // about a sixth of the time
}

TEST_CASE("atmosphere: rain fades in and out, the ground dries after it, the same clock gives the same weather") {
  uint32_t slot = 5;
  while (!ShowerOf(slot, 35).falls || ShowerOf(slot - 1, 35).falls || ShowerOf(slot + 1, 35).falls) ++slot;
  const Shower s = ShowerOf(slot, 35);
  auto at = [&](float sec) { return WeatherAt(slot * kSlotTicks + uint32_t((s.start + sec) * kTicksPerSecond), 35); };
  if (s.start > 1) CHECK(at(-1).rain == 0 && at(-1).wet == 0);
  CHECK(at(12).rain > 0 && at(12).rain < s.strength && at(12).wet < 1);
  CHECK(Near(at(100).rain, s.strength) && Near(at(100).wet, 1.0));
  CHECK(at(s.length - 10).rain < s.strength * 0.5f);
  CHECK(at(s.length + 5).rain == 0 && at(s.length + 5).wet > 0.95f);        // also when that is in the next slot
  CHECK(at(s.length + 75).wet > 0.3f && at(s.length + 75).wet < 0.7f);
  CHECK(at(s.length + kDry + 1).wet == 0);
  float last = at(0).rain;
  for (float t = 0; t < s.length + 200; t += 0.5f) {
    const float r = at(t).rain;
    CHECK(std::fabs(r - last) < 0.06f);  // never a jump
    last = r;
  }
  CHECK(at(50).rain == at(50).rain);
}

TEST_CASE("atmosphere: a guest shows the host's weather and never its own") {
  using pstf::net::NetRole;
  const Weather own{1, 1}, heard{0.4f, 0.6f};
  CHECK(WeatherFor(NetRole::Alone, own, heard, true).rain == 1.0f);
  CHECK(WeatherFor(NetRole::Host, own, heard, true).rain == 1.0f);
  CHECK(WeatherFor(NetRole::Guest, own, heard, true).rain == 0.4f && WeatherFor(NetRole::Guest, own, heard, true).wet == 0.6f);
  CHECK(WeatherFor(NetRole::Guest, own, heard, false).rain == 0.0f);  // nothing heard: dry, not its own rain
  const std::string b = PackWeather(heard).Pack();
  pstf::net::NetReader r(b);
  WeatherMsg m;
  CHECK(r.Ok() && r.type == pstf::net::NetMsg::Weather && m.Read(r));
  CHECK(Near(Unpack(m).rain, 0.4, 0.003) && Near(Unpack(m).wet, 0.6, 0.003));
  pstf::net::NetReader cut(b.substr(0, b.size() - 1));
  CHECK(!m.Read(cut));
  CHECK(Near(Toward(0, 1, 0.1), 0.015) && Toward(0.99f, 1, 1) == 1.0f && Toward(0.01f, 0, 1) == 0.0f && Near(Toward(0, 1, 50), 0.15));
}

TEST_CASE("atmosphere: floor under an arch is dry, open floor is not, walls never hold water") {
  auto m = FlatMap(200, 200);  // 400x400 px of floor
  for (int y = 0; y < 60; y += 2)
    for (int x = 0; x < 400; x += 2) Raise(&m, x, y, 120);  // a wall along the top
  Outline arch, spike, barrel;
  arch.overhead = spike.overhead = true;
  arch.pts = {{100, 100}, {200, 100}, {200, 140}, {100, 140}};
  spike.pts = {{300, 100}, {308, 100}, {308, 140}, {300, 140}};
  barrel.pts = {{300, 300}, {340, 300}, {340, 340}, {300, 340}};
  WalkMap walk;
  walk.w = 25, walk.h = 34;
  walk.ok.assign(25 * 34, 1);
  const Surface s = BuildSurface(m, {arch, spike, barrel}, walk);
  // Floor nobody can walk on stays dry, up to the edge, but rain still falls on it.
  for (int y = 0; y < 34; ++y)
    for (int x = 0; x < 5; ++x) walk.ok[y * 25 + x] = 0;  // x < 80
  const Surface t = BuildSurface(m, {arch, spike, barrel}, walk);
  for (int x = 0; x < 80; x += 4) CHECK(t.Open(float(x), 300) == 0.0f);
  CHECK(t.Open(150, 300) == 1.0f && !t.Sheltered(50, 300) && t.Sheltered(150, 170) && !t.Sheltered(150, 230));
  CHECK(BuildSurface(m, {}, {}).OpenShare() == 0.0);
  walk.ok.assign(25 * 34, 1);
  walk.ok[25 * 25 + 12] = 0;  // one blocked cell, x 192..208, y 300..312: dry into its corners
  const Surface u = BuildSurface(m, {}, walk);
  for (int y = 300; y < 312; ++y)
    for (int x = 192; x < 208; ++x) CHECK(u.Open(float(x), float(y)) == 0.0f);
  CHECK(u.Open(240, 306) == 1.0f);
  CHECK(s.w == 100 && s.h == 100);
  CHECK(s.Open(150, 300) == 1.0f && s.Open(50, 120) == 1.0f);
  CHECK(s.Open(150, 30) == 0.0f && s.Height(150, 30) == 120.0f);
  CHECK(s.Open(150, 120) == 0.0f);                              // the arch itself
  CHECK(s.Open(150, 170) == 0.0f);                              // right below it
  CHECK(s.Open(150, 230) == 1.0f);                              // out in the open again
  CHECK(s.Open(304, 170) == 1.0f);                              // a spike keeps nothing dry
  CHECK(s.Open(320, 320) == 0.0f && s.Open(320, 360) == 1.0f);  // a barrel: not wet itself, no shelter in front of it
  CHECK(s.Open(-5, 10) == 0.0f && s.Open(150, 4000) == 0.0f);
  CHECK(BuildSurface({}, {}, {}).empty());
}

TEST_CASE("atmosphere: drops stay in their cell, fall, splash, and there are more in heavy rain") {
  int on = 0, half = 0, splash = 0;
  for (int c = 0; c < 4000; ++c) {
    const Drop d = DropAt(c % 63 - 20, c / 63 - 20, 40, 12.34, 1.0f);
    CHECK(!DropAt(c, 7, 40, 12.34, 0).on);
    half += DropAt(c % 63 - 20, c / 63 - 20, 40, 12.34, 0.5f).on;
    if (!d.on) continue;
    ++on;
    splash += d.splash >= 0;
    CHECK(d.x >= (c % 63 - 20) * 40.0f && d.x <= (c % 63 - 19) * 40.0f);
    CHECK(d.above >= 0 && d.above <= kFallPx && (d.splash < 0 || d.above == 0));
  }
  CHECK(on > 1800 && splash > 600 && half > on * 0.4 && half < on * 0.6);
  // the same drop a moment later is further down, at the same spot
  for (int c = 0; c < 50; ++c) {
    const Drop a = DropAt(c, 3, 40, 5.0, 1), b = DropAt(c, 3, 40, 5.01, 1);
    if (!a.on || !b.on || a.above < 20) continue;
    CHECK(a.x == b.x && a.y == b.y && Near(a.above - b.above, 9.8, 0.1));
  }
  CHECK(DropCell(1000, 540, 10) == std::sqrt(1000.0f * 1000.0f / 10) && DropCell(400, 300, 5000) == 34.0f);
}
