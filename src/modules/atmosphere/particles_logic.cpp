// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/atmosphere/particles_logic.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <sstream>

namespace pstf::atmosphere {
namespace {

using lighting::Rgb;

float Clamp01(float v) { return std::max(0.0f, std::min(1.0f, v)); }
uint32_t Mix(uint32_t n) {
  n = (n ^ (n >> 15)) * 2246822519u;
  n = (n ^ (n >> 13)) * 3266489917u;
  return n ^ (n >> 16);
}
float Roll(uint32_t a, uint32_t b) { return float(Mix(Mix(a * 2654435761u + 77u) ^ (b * 1597334677u + 13u)) & 0xFFFFFF) / 16777216.0f; }
float Between(float lo, float hi, float t) { return lo + (hi - lo) * t; }

struct Look {
  const char* name;
  float cell;             // px: one per cell at 100 %
  float life0, life1;     // seconds
  float high0, high1;     // px over the floor where it starts
  float vx0, vx1;         // px a second across
  float rise0, rise1;     // px a second up (negative = it falls)
  float sway, sway_hz;    // px, how often a second
  float size0, size1;     // half width, px
  float alpha;
  Rgb color;
  float glow;
  float streak;           // half length = speed x this
};
// Seen from above at a slant, so everything moves slowly and stays small.
const Look kLooks[kMotes] = {
    //          cell life      high       across      up         sway       size         alpha  colour               glow   streak
    {"dust",    84,  8, 15,   6, 130,    -5, 5,      -3, 4,     7, 0.09f,  0.70f, 1.40f, 0.50f, {1.00f, 0.95f, 0.86f}, 0,     0},
    {"ash",     84,  7, 11,   70, 190,   -9, 3,      -17, -11,  9, 0.17f,  0.90f, 1.90f, 0.75f, {0.13f, 0.12f, 0.115f}, 0,    0},      // burnt: darker than the floor
    {"sparks",  130, 2.6f, 5, 4, 90,     -10, 14,    12, 30,    8, 0.35f,  0.75f, 1.25f, 0.80f, {1.00f, 0.50f, 0.13f}, 1,     0.018f},
    {"sand",    72,  2.2f, 4, 2, 46,     55, 105,    -3, 4,     3, 0.40f,  0.65f, 1.15f, 0.60f, {0.30f, 0.23f, 0.16f}, 0,     0.045f},  // dull brown grit
    {"spores",  112, 9, 16,   8, 95,     -5, 5,      -3, 5,     15, 0.07f, 0.85f, 1.60f, 0.60f, {0.70f, 0.95f, 0.38f}, 0.75f, 0},
    {"wisps",   120, 6, 11,   4, 80,     -4, 4,      6, 13,     10, 0.10f, 0.80f, 1.50f, 0.60f, {0.66f, 0.74f, 1.00f}, 0.85f, 0},
};

bool Fits(const char* pattern, const std::string& wed) {
  if (std::strlen(pattern) != wed.size()) return false;
  for (size_t i = 0; i < wed.size(); ++i)
    if (pattern[i] != '?' && pattern[i] != std::toupper(static_cast<unsigned char>(wed[i]))) return false;
  return true;
}
bool Name(const std::string& from, char to[9]) {
  if (from.empty() || from.size() > 8) return false;
  for (size_t i = 0; i < from.size(); ++i) to[i] = char(std::toupper(static_cast<unsigned char>(from[i])));
  return true;
}

}  // namespace

const char* MoteName(Mote kind) { return kLooks[int(kind)].name; }
float MoteCell(Mote kind) { return kLooks[int(kind)].cell; }
float MoteReach(Mote kind) {
  const Look& k = kLooks[int(kind)];
  const float across = std::max(std::fabs(k.vx0), std::fabs(k.vx1)) * k.life1, up = std::max(std::fabs(k.rise0), std::fabs(k.rise1)) * k.life1;
  return std::max(across, up + k.high1) + k.sway + 8.0f;
}

ParticleTable ParseParticles(const std::string& text) {
  ParticleTable out;
  std::istringstream stream(text);
  std::string line;
  while (std::getline(stream, line)) {
    std::istringstream in(line.substr(0, line.find('#')));
    std::string first;
    if (!(in >> first)) continue;
    if (first == "fire") {
      PaintedFire f;
      std::string wed;
      float percent = 0;
      if (!(in >> wed >> f.x >> f.y >> f.width >> percent) || !Name(wed, f.wed) || f.width <= 0) continue;
      f.power = std::max(0.0f, std::min(2.0f, percent / 100.0f));
      out.fires.push_back(f);
      continue;
    }
    AreaMotes a;
    if (!Name(first, a.pattern)) continue;
    std::string kind;
    bool good = false, bad = false;
    while (in >> kind) {
      if (kind == "none") {
        good = true;
        continue;
      }
      float percent = 0;
      int k = 0;
      while (k < kMotes && kind != kLooks[k].name) ++k;
      if (k == kMotes || !(in >> percent)) {
        bad = true;
        break;
      }
      a.amount[k] = std::max(0.0f, std::min(2.0f, percent / 100.0f));
      good = true;
    }
    if (good && !bad) out.areas.push_back(a);
  }
  return out;
}

AreaMotes MotesFor(const ParticleTable& table, const std::string& wed, uint16_t type, bool* own) {
  if (own) *own = true;
  for (const AreaMotes& a : table.areas)
    if (Fits(a.pattern, wed)) return a;
  if (own) *own = false;
  AreaMotes a;
  if (type & 0x10) a.amount[int(Mote::Spores)] = 0.5f;
  a.amount[int(Mote::Dust)] = type & 0x20 ? 0.9f : type & 0x401 ? 0.25f : 0.5f;  // 0x20 dungeon, 0x01 outdoors, 0x400 day and night
  return a;
}

Speck SpeckAt(Mote kind, int cx, int cy, int layer, double time, float amount) {
  const Look& k = kLooks[int(kind)];
  Speck s;
  if (amount <= 0) return s;
  const uint32_t id = uint32_t(cx) * 73856093u ^ uint32_t(cy) * 19349663u ^ (uint32_t(kind) * 8u + uint32_t(layer) + 1u) * 83492791u;
  const float life = Between(k.life0, k.life1, Roll(id, 1));
  const double at = time / life + Roll(id, 2);
  const uint32_t gen = uint32_t(int64_t(std::floor(at))) * 16u;
  if (Roll(id, gen + 3) >= amount) return s;
  const float part = float(at - std::floor(at)), t = part * life;
  const float vx = Between(k.vx0, k.vx1, Roll(id, gen + 4)), rise = Between(k.rise0, k.rise1, Roll(id, gen + 5));
  const float phase = Roll(id, gen + 6) * 6.2832f, hz = k.sway_hz * Between(0.7f, 1.4f, Roll(id, gen + 7)) * 6.2832f;
  float high = Between(k.high0, k.high1, Roll(id, gen + 8)) + rise * t + 0.35f * k.sway * std::sin(hz * 1.3f * t + phase * 2.0f);
  if (high <= 0) {
    if (rise < 0 && kind == Mote::Ash) return s;  // it has landed
    high = 0;
  }
  s.x = (float(cx) + Roll(id, gen + 9)) * k.cell + vx * t + k.sway * std::sin(hz * t + phase);
  s.foot = (float(cy) + Roll(id, gen + 10)) * k.cell + k.high1 * 0.5f;  // so that the drawn ones are spread round the cell
  s.y = s.foot - high;
  s.size = Between(k.size0, k.size1, Roll(id, gen + 11));
  s.color = k.color;
  s.glow = k.glow;
  const float in = Clamp01(part / 0.22f), out = Clamp01((1.0f - part) / 0.28f);
  s.alpha = k.alpha * in * in * (3 - 2 * in) * out * out * (3 - 2 * out) * Between(0.45f, 1.0f, Roll(id, gen + 12));
  if (kind == Mote::Ash) s.alpha *= Clamp01(high / 10.0f);
  // It turns over in the light, a spark flickers, a spore breathes.
  const float turn = 0.5f + 0.5f * std::sin(t * Between(0.8f, 2.2f, Roll(id, gen + 13)) * (kind == Mote::Sparks ? 5.0f : 1.0f) + phase);
  s.alpha *= kind == Mote::Sand ? 1.0f : Between(kind == Mote::Spores ? 0.15f : 0.4f, 1.0f, turn);
  if (k.streak > 0) s.dx = vx * k.streak, s.dy = -rise * k.streak;
  s.on = s.alpha > 0.004f;
  return s;
}

int EmberCount(const Fire& f, float strength) {
  if (f.power <= 0 || strength <= 0) return 0;
  return std::max(1, std::min(40, int(std::lround((3.0f + f.width * 0.15f) * f.power * strength))));
}

Speck EmberAt(const Fire& f, int k, double time) {
  Speck s;
  const uint32_t id = uint32_t(int(f.x)) * 73856093u ^ uint32_t(int(f.y)) * 19349663u ^ uint32_t(k + 1) * 83492791u;
  const float life = Between(1.5f, 3.4f, Roll(id, 1)), period = life + Between(0.2f, 1.8f, Roll(id, 2));
  const double at = time / period + Roll(id, 3);
  const uint32_t gen = uint32_t(int64_t(std::floor(at))) * 16u;
  const float t = float(at - std::floor(at)) * period;
  if (t >= life) return s;
  const float part = t / life, side = Roll(id, gen + 4) + Roll(id, gen + 5) - 1.0f;  // more from the middle
  const float speed = Between(34.0f, 74.0f, Roll(id, gen + 6)) * (1.0f + std::min(0.6f, f.width / 200.0f)), drift = Between(-9.0f, 11.0f, Roll(id, gen + 7));
  const float phase = Roll(id, gen + 8) * 6.2832f, wave = Between(1.6f, 3.4f, Roll(id, gen + 9));
  const float up = speed * (t - 0.12f * t * t);  // the hot air carries it, less and less
  const float swing = 6.5f * part;
  s.x = f.x + side * f.width + drift * t * part + swing * std::sin(wave * t + phase);
  s.y = f.y + (Roll(id, gen + 10) - 0.5f) * f.width * 0.45f - up;
  s.foot = f.foot;
  const float vx = drift * 2.0f * part + swing * wave * std::cos(wave * t + phase), vy = -speed * (1.0f - 0.24f * t);
  s.dx = vx * 0.020f, s.dy = vy * 0.020f;
  s.size = Between(0.85f, 1.60f, Roll(id, gen + 11)) * (1.0f - 0.35f * part);
  // yellow, then orange, then a dull red
  s.color = part < 0.35f ? Rgb{1.0f, Between(0.88f, 0.55f, part / 0.35f), Between(0.56f, 0.18f, part / 0.35f)}
                         : Rgb{Between(1.0f, 0.80f, (part - 0.35f) / 0.65f), Between(0.55f, 0.18f, (part - 0.35f) / 0.65f), Between(0.18f, 0.04f, (part - 0.35f) / 0.65f)};
  s.alpha = 0.85f * Clamp01(part / 0.08f) * Clamp01((1.0f - part) / 0.45f) * (0.72f + 0.28f * std::sin(t * 17.0f + phase));
  s.glow = 1;
  s.on = s.alpha > 0.004f;
  return s;
}

float FarFade(float px) { return Clamp01((3.2f - px) / 1.2f); }

void AtLeastAPixel(float px, float* size, float* alpha) {
  const float least = 0.62f * px;
  if (*size >= least) return;
  *alpha *= std::max(0.35f, *size / least);
  *size = least;
}

}  // namespace pstf::atmosphere
