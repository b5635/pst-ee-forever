// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/atmosphere/atmosphere_logic.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <sstream>

namespace pstf::atmosphere {
namespace {

float Clamp01(float v) { return std::max(0.0f, std::min(1.0f, v)); }
float Smooth(float t) {
  t = Clamp01(t);
  return t * t * (3.0f - 2.0f * t);
}
uint32_t Mix(uint32_t n) {
  n = (n ^ (n >> 15)) * 2246822519u;
  n = (n ^ (n >> 13)) * 3266489917u;
  return n ^ (n >> 16);
}
float Roll(uint32_t a, uint32_t b) { return float(Mix(Mix(a * 2654435761u + 77u) ^ (b * 1597334677u + 13u)) & 0xFFFFFF) / 16777216.0f; }

}  // namespace

std::vector<AreaAir> ParseAreaAir(const std::string& text) {
  std::vector<AreaAir> out;
  std::istringstream stream(text);
  std::string line;
  while (std::getline(stream, line)) {
    const size_t start = line.find_first_not_of(" \t\r");
    if (start == std::string::npos || line[start] == '#') continue;
    std::istringstream in(line.substr(start));
    std::string wed;
    AreaAir a;
    float fog = 0, haze = 0;
    if (!(in >> wed >> fog >> haze >> a.hue.r >> a.hue.g >> a.hue.b) || wed.size() > 8) continue;
    for (size_t i = 0; i < wed.size(); ++i) a.pattern[i] = char(std::toupper(static_cast<unsigned char>(wed[i])));
    if (float wind = 0; in >> wind) a.wind = std::max(0.0f, std::min(30.0f, wind));
    if (float rain = 0; in >> rain) a.rain = Clamp01(rain / 100.0f);
    a.fog = std::max(0.0f, std::min(2.0f, fog / 100.0f));
    a.haze = std::max(0.0f, std::min(2.0f, haze / 100.0f));
    const float l = lighting::Luma(a.hue);
    if (l <= 0.01f) continue;
    a.hue = {a.hue.r / l, a.hue.g / l, a.hue.b / l};
    out.push_back(a);
  }
  return out;
}

AreaAir AirFor(const std::vector<AreaAir>& table, const std::string& wed) {
  for (const AreaAir& a : table) {
    const size_t n = std::strlen(a.pattern);
    if (n != wed.size()) continue;
    size_t i = 0;
    while (i < n && (a.pattern[i] == '?' || a.pattern[i] == std::toupper(static_cast<unsigned char>(wed[i])))) ++i;
    if (i == n) return a;
  }
  return {};
}

float BodyFogFall(float h) { return 1.0f - Smooth(h / kBodyFogTop); }

float FogFall(float h) {
  if (h <= 0) return 1.0f;
  if (h >= kFogTop) return 0.0f;
  return std::exp(-h / kFogScale) * (1.0f - h / kFogTop);
}

float FogForHour(float n, bool has_day) { return has_day ? 0.65f + 0.35f * Clamp01(n) : 1.0f; }

double AirClock(double seconds, double elapsed_ms, bool running) {
  if (!running || elapsed_ms <= 0) return seconds;
  return seconds + std::min(elapsed_ms, 100.0) / 1000.0;
}

Shower ShowerOf(uint32_t slot, int chance) {
  Shower s;
  s.falls = Roll(slot, 1) * 100.0f < float(chance);
  s.length = 300.0f + 300.0f * Roll(slot, 2);
  s.start = (900.0f - s.length) * Roll(slot, 3);
  s.strength = 0.55f + 0.45f * Roll(slot, 4);
  return s;
}

Weather WeatherAt(uint32_t ticks, int chance) {
  Weather w;
  const uint32_t slot = ticks / kSlotTicks;
  const float now = float(ticks % kSlotTicks) / float(kTicksPerSecond);
  for (int back = 0; back < 2; ++back) {  // the last slot's shower may still be on the ground
    if (uint32_t(back) > slot) break;
    const Shower s = ShowerOf(slot - back, chance);
    if (!s.falls) continue;
    const float t = now + 900.0f * back - s.start, left = s.length - t;
    if (t <= 0) continue;
    if (left > 0) {
      w.rain = std::max(w.rain, s.strength * std::min(Smooth(t / kFadeIn), Smooth(left / kFadeOut)));
      w.wet = std::max(w.wet, Smooth(t / kSoak));
    } else {
      w.wet = std::max(w.wet, 1.0f - Smooth(-left / kDry));
    }
  }
  return w;
}

float Toward(float shown, float target, double seconds) {
  const float step = float(std::max(0.0, std::min(seconds, 1.0))) * 0.15f;
  return target > shown ? std::min(target, shown + step) : std::max(target, shown - step);
}

std::string WeatherMsg::Pack() const {
  net::NetWriter w(net::NetMsg::Weather);
  w.U8(rain), w.U8(wet);
  return w.Bytes();
}
bool WeatherMsg::Read(net::NetReader& r) {
  rain = r.U8(), wet = r.U8();
  return r.Done();
}
WeatherMsg PackWeather(const Weather& w) {
  WeatherMsg m;
  m.rain = uint8_t(Clamp01(w.rain) * 255.0f + 0.5f);
  m.wet = uint8_t(Clamp01(w.wet) * 255.0f + 0.5f);
  return m;
}
Weather Unpack(const WeatherMsg& m) { return {m.rain / 255.0f, m.wet / 255.0f}; }

Weather WeatherFor(net::NetRole role, const Weather& own, const Weather& heard, bool heard_lately) {
  if (role != net::NetRole::Guest) return own;
  return heard_lately ? heard : Weather{};
}

float Surface::Open(float x, float y) const {
  const int cx = int(std::floor(x / kCell)), cy = int(std::floor(y / kCell));
  if (cx < 0 || cy < 0 || cx >= w || cy >= h) return 0;
  return open[size_t(cy) * w + cx] / 255.0f;
}
float Surface::Height(float x, float y) const {
  const int cx = int(std::floor(x / kCell)), cy = int(std::floor(y / kCell));
  if (cx < 0 || cy < 0 || cx >= w || cy >= h) return 0;
  return height[size_t(cy) * w + cx];
}
double Surface::OpenShare() const {
  double n = 0;
  for (uint8_t o : open) n += o / 255.0;
  return open.empty() ? 0 : n / double(open.size());
}

float WalkMap::At(float x, float y) const {
  if (w <= 0 || h <= 0 || ok.size() < size_t(w) * h) return 0;
  const float fx = x / kWalkW - 0.5f, fy = y / kWalkH - 0.5f;
  const int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
  auto cell = [&](int cx, int cy) { return cx >= 0 && cy >= 0 && cx < w && cy < h && ok[size_t(cy) * w + cx] ? 1.0f : 0.0f; };
  const float u = fx - x0, v = fy - y0;
  return (cell(x0, y0) * (1 - u) + cell(x0 + 1, y0) * u) * (1 - v) + (cell(x0, y0 + 1) * (1 - u) + cell(x0 + 1, y0 + 1) * u) * v;
}
bool Surface::Sheltered(float x, float y) const {
  const int cx = int(std::floor(x / kCell)), cy = int(std::floor(y / kCell));
  return cx >= 0 && cy >= 0 && cx < w && cy < h && sheltered[size_t(cy) * w + cx];
}
Surface BuildSurface(const lighting::SceneMap& m, const std::vector<Outline>& outlines, const WalkMap& walk) {
  Surface s;
  if (m.empty() || m.texel <= 0 || m.w <= 0 || m.h <= 0 || m.data.size() < size_t(m.w) * m.h * 2) return s;
  s.w = (m.w * m.texel + kCell - 1) / kCell;
  s.h = (m.h * m.texel + kCell - 1) / kCell;
  const size_t n = size_t(s.w) * s.h;
  s.height.resize(n);
  for (int y = 0; y < s.h; ++y)
    for (int x = 0; x < s.w; ++x) {
      const int tx = std::min(m.w - 1, (x * kCell + kCell / 2) / m.texel), ty = std::min(m.h - 1, (y * kCell + kCell / 2) / m.texel);
      const uint8_t* p = &m.data[(size_t(ty) * m.w + tx) * 2];
      s.height[size_t(y) * s.w + x] = uint16_t(std::min(65535.0f, float(p[0] | (p[1] << 8)) * m.unit));
    }
  std::vector<uint8_t> covered(n), roof(n);
  for (const Outline& o : outlines)
    for (const engine::WallStrip& t : engine::WallStrips(o.pts.data(), int(o.pts.size())))
      for (int y = std::max(0, int(std::ceil(t.y0 / kCell - 0.5f))); y < s.h && (y + 0.5f) * kCell < t.y1; ++y) {
        const float f = ((y + 0.5f) * kCell - t.y0) / (t.y1 - t.y0);
        const float l = t.l0 + (t.l1 - t.l0) * f, r = t.r0 + (t.r1 - t.r0) * f;
        for (int x = std::max(0, int(std::ceil(l / kCell - 0.5f))); x < s.w && (x + 0.5f) * kCell < r; ++x) {
          covered[size_t(y) * s.w + x] = 1;
          if (o.overhead) roof[size_t(y) * s.w + x] = 1;
        }
      }
  for (int y = 0; y < s.h; ++y)  // spikes and chains keep nothing dry
    for (int x = 0; x < s.w;) {
      int e = x;
      while (e < s.w && roof[size_t(y) * s.w + e]) ++e;
      if (e > x && (e - x) * kCell < kRoofWidth) std::fill(roof.begin() + size_t(y) * s.w + x, roof.begin() + size_t(y) * s.w + e, uint8_t(0));
      x = e > x ? e : x + 1;
    }
  std::vector<uint8_t> hard(n);
  std::vector<float> on(n);  // how far inside the walkable floor: a blocked cell never reaches more than 0.75, at its corners
  for (int y = 0; y < s.h; ++y)
    for (int x = 0; x < s.w; ++x)
      on[size_t(y) * s.w + x] = std::max(0.0f, std::min(1.0f, (walk.At((x + 0.5f) * kCell, (y + 0.5f) * kCell) - 0.75f) / 0.25f));
  s.sheltered.resize(n);
  for (int x = 0; x < s.w; ++x) {
    int dry = 0;  // px of shelter left under the last roof cell; a wall in between ends it
    for (int y = 0; y < s.h; ++y) {
      const size_t i = size_t(y) * s.w + x;
      const bool floor = s.height[i] < kFloorTop && !covered[i];
      if (roof[i]) dry = kShelter;
      else if (!floor) dry = 0;
      else if (dry > 0) dry -= kCell, s.sheltered[i] = 1;
      else if (on[i] > 0) hard[i] = 255;
    }
  }
  // Soft edges: the mean over 5 cells each way, but a wall stays 0 (the wet would creep up it).
  std::vector<uint8_t> tmp(n);
  s.open.resize(n);
  for (int y = 0; y < s.h; ++y)
    for (int x = 0; x < s.w; ++x) {
      int sum = 0;
      for (int k = -2; k <= 2; ++k) sum += hard[size_t(y) * s.w + std::max(0, std::min(s.w - 1, x + k))];
      tmp[size_t(y) * s.w + x] = uint8_t(sum / 5);
    }
  for (int y = 0; y < s.h; ++y)
    for (int x = 0; x < s.w; ++x) {
      const size_t i = size_t(y) * s.w + x;
      int sum = 0;
      for (int k = -2; k <= 2; ++k) sum += tmp[size_t(std::max(0, std::min(s.h - 1, y + k))) * s.w + x];
      s.open[i] = s.height[i] < kFloorTop && !covered[i] ? uint8_t(sum / 5 * on[i]) : uint8_t(0);
    }
  return s;
}

Drop DropAt(int cx, int cy, float cell, double time, float rain) {
  Drop d;
  if (rain <= 0) return d;
  const uint32_t id = uint32_t(cx) * 73856093u ^ uint32_t(cy) * 19349663u;
  const double fall = kFallPx / kFallSpeed, period = fall + kSplash + 0.25 + 0.5 * Roll(id, 1);
  const double at = time / period + Roll(id, 2);
  const uint32_t gen = uint32_t(int64_t(std::floor(at)));
  if (Roll(id, gen * 4u + 3u) >= rain) return d;
  const double t = (at - std::floor(at)) * period;
  d.x = (float(cx) + Roll(id, gen * 4u + 4u)) * cell;
  d.y = (float(cy) + Roll(id, gen * 4u + 5u)) * cell;
  d.size = 0.7f + 0.6f * Roll(id, gen * 4u + 6u);
  if (t < fall) {
    d.above = float((fall - t) * kFallSpeed);
  } else if (t < fall + kSplash) {
    d.splash = float((t - fall) / kSplash);
  } else {
    return d;
  }
  d.on = true;
  return d;
}

float DropCell(float view_w, float view_h, int most) {
  return std::max(34.0f, std::sqrt(std::max(1.0f, view_w * (view_h + kFallPx)) / float(std::max(1, most))));
}

}  // namespace pstf::atmosphere
