// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/deaths/death_logic.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/unpack.h"

namespace pstf::deaths {
namespace {

constexpr float kPi = 3.14159265f;
float Clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
float Rise(float t, float from, float to) {  // smooth 0..1
  const float v = Clamp01((t - from) / (to - from));
  return v * v * (3 - 2 * v);
}

// s: stone creeps over it, stands, cracks, breaks; ice the same but quicker.
constexpr float kStoneOver = 0.7f, kStoneCrack = 3.2f, kStoneBreak = 4.0f;
constexpr float kIceOver = 0.25f, kIceCrack = 1.7f, kIceBreak = 2.2f;
constexpr float kAcidGreen = 1.3f, kRotFrom = 1.4f, kRotTo = 8.0f;
constexpr float kGravity = 520;  // px/s2: a gib is over in about a second, as BG2's

int U16(const uint8_t* p) { return p[0] | p[1] << 8; }
int I16(const uint8_t* p) { return static_cast<int16_t>(U16(p)); }

}  // namespace

const char* DeathName(Death d) {
  static const char* const names[] = {"none", "gibs", "break", "stone", "ice", "burnt", "shocked", "acid"};
  return d < Death::Count ? names[static_cast<int>(d)] : "?";
}

bool Allowed(Death d, const Options& o) {
  switch (d) {
    case Death::Gibs:
    case Death::Break: return o.gibs;
    case Death::Stone: return o.stone;
    case Death::Ice:
    case Death::Burnt:
    case Death::Shocked:
    case Death::Acid: return o.elements;
    default: return false;
  }
}

Death DeathOf(uint32_t bits, int hp_left, Body body, bool party, const Options& o) {
  Death d = Death::None;
  if (bits & (0x2u | 0x400u)) d = Death::Ice;
  else if (bits & (0x8u | 0x200u)) d = Death::Burnt;
  else if (bits & 0x4u) d = Death::Shocked;
  else if (bits & 0x1u) d = Death::Acid;
  else if ((bits == 0 || (bits & (0x10u | 0x100u))) && !(bits & ~(0x10u | 0x100u)) && hp_left < kGibsBelow)
    d = body == Body::Flesh ? Death::Gibs : body == Body::Hard ? Death::Break : Death::None;
  if (party && d != Death::Burnt && d != Death::Shocked) return Death::None;
  // Nothing to char or freeze on a spirit or a flame.
  if (body == Body::Thin) return Death::None;
  return Allowed(d, o) ? d : Death::None;
}

float BreakAt(Death d, bool party) {
  if (d == Death::Gibs || d == Death::Break) return 0;
  if (party) return -1;
  return d == Death::Stone ? kStoneBreak : d == Death::Ice ? kIceBreak : -1;
}

Look LookAt(Death d, float t, bool party) {
  Look l;
  const float end = BreakAt(d, party);
  l.gone = end >= 0 && t >= end;
  switch (d) {
    case Death::Stone:
      l.stone = Rise(t, 0, kStoneOver);
      l.crack = party ? 0 : Rise(t, kStoneCrack, kStoneBreak);
      l.hold = true;
      break;
    case Death::Ice:
      l.ice = Rise(t, 0, kIceOver);
      l.crack = Rise(t, kIceCrack, kIceBreak);
      l.hold = true;
      break;
    case Death::Burnt:
      l.burnt = Rise(t, 0, 1.1f);
      l.ember = Rise(t, 0.1f, 0.8f) * (1 - Rise(t, 1.5f, 5.5f));
      break;
    case Death::Shocked:
      l.burnt = 0.9f * Rise(t, 0, 0.3f);
      break;
    case Death::Acid:
      l.acid = Rise(t, 0, kAcidGreen);
      l.rot = Clamp01((t - kRotFrom) / (kRotTo - kRotFrom));
      l.gone = t >= kRotTo;
      break;
    default: break;
  }
  l.shaded = !l.gone && d != Death::None && d != Death::Gibs && d != Death::Break;
  return l;
}

bool Upright(Death d, float t, bool party) {
  if (d == Death::None) return false;
  const float end = BreakAt(d, party);
  if (end >= 0) return t < end + 2.0f;
  return LookAt(d, t, party).hold || t < 1.2f;
}

int Twitch(float t, int length, uint32_t seed) {
  constexpr float kFrom = 1.3f, kTo = 6.0f;  // the fall is over by then
  if (length < 4 || t < kFrom || t >= kTo) return 0;
  // Jerks of about a third of a second, further apart as they die down.
  const float left = 1 - (t - kFrom) / (kTo - kFrom);
  const float slot = 0.34f;
  const int k = static_cast<int>((t - kFrom) / slot);
  uint32_t h = (seed ^ static_cast<uint32_t>(k) * 2654435761u);
  h ^= h >> 15, h *= 2246822519u, h ^= h >> 13;
  if (static_cast<float>(h & 0xFF) / 255.0f > 0.25f + 0.6f * left) return 0;
  const float in = ((t - kFrom) - static_cast<float>(k) * slot) / slot;
  const float up = std::sin(kPi * in);
  const int most = std::min(3, length / 4);
  return static_cast<int>(up * (0.4f + 0.6f * left) * static_cast<float>(most) + 0.5f);
}

float Rng::Next() {
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return static_cast<float>(s >> 8) / 16777216.0f;
}

float Piece::Alpha() const { return Clamp01((life - age) / fade); }

Piece& Pieces::Add() {
  if (p.size() >= most) p.erase(p.begin());  // the oldest
  p.emplace_back();
  return p.back();
}

void Pieces::Gibs(int32_t owner, float x, float y, float height) {
  // Shatter's list: two arms or legs of each kind, the head, three lumps; which cycle of SPBLOOD each is.
  static const int kinds[] = {1, 0, 0, 2, 2, 4, 4, 4, 3, 3};
  for (int k : kinds) {
    Piece& q = Add();
    q.gib = true;
    q.owner = owner;
    q.first = q.frame = k * kGibTurn;
    q.x = x, q.y = y;
    q.z = height * rng.Range(0.3f, 0.75f);
    const float th = rng.Range(0, 2 * kPi), v = rng.Range(35, 130);
    q.vx = std::cos(th) * v, q.vy = std::sin(th) * v * 0.75f;
    q.vz = rng.Range(60, 210);
    q.turn = rng.Range(-0.5f, 0.5f);
    q.spin = rng.Range(-4, 4);
    q.life = kStays;
    q.drip = rng.Range(0.02f, 0.08f);
  }
  p.back().first = p.back().frame = 4 * kGibTurn;
}

void Pieces::Shatter(int32_t owner, float x, float y, float height, Death d, float burst) {
  const int lumps = 26 + static_cast<int>(rng.Range(0, 10));  // BG2 throws 10 to 19; it leaves nothing else of the body either
  for (int i = 0; i < lumps; ++i) {
    Piece& q = Add();
    q.owner = owner;
    q.frame = q.first = kChunkFirst + std::min(kChunks - 1, static_cast<int>(rng.Next() * kChunks));
    const float high = rng.Next(), wide = 0.24f - 0.1f * std::fabs(high - 0.6f);  // from all over it: narrower at head and feet
    q.x = x + rng.Range(-wide, wide) * height, q.y = y + rng.Range(-4, 4);
    q.z = height * (0.05f + 0.9f * high);
    const float th = rng.Range(0, 2 * kPi), v = rng.Range(12, 80) * burst;
    q.vx = std::cos(th) * v, q.vy = std::sin(th) * v * 0.75f, q.vz = rng.Range(-10, 90) * burst;
    q.turn = rng.Range(0, 2 * kPi);
    q.spin = rng.Range(-7, 7);
    q.life = kStays;
    q.scale = rng.Range(0.8f, 1.5f);
    if (d == Death::Break) q.r = 0.86f, q.g = 0.80f, q.b = 0.62f;       // the art is ice; bone ..
    else if (d == Death::Stone) q.r = 0.66f, q.g = 0.63f, q.b = 0.53f;  // .. and gray stone
    else q.r = 0.80f, q.g = 0.93f;
  }
}

void Pieces::Chips(int32_t owner, float x, float y, float height, float power) {
  const int n = static_cast<int>(5 + 8 * std::min(1.6f, power) + rng.Range(0, 3));
  for (int i = 0; i < n; ++i) {
    Piece& q = Add();
    q.owner = owner;
    q.frame = q.first = kChunkFirst + std::min(kChunks - 1, static_cast<int>(rng.Next() * kChunks));
    q.x = x + rng.Range(-0.12f, 0.12f) * height, q.y = y + rng.Range(1, 6);
    q.z = height * rng.Range(0.4f, 0.8f);
    const float th = rng.Range(0, 2 * kPi), v = rng.Range(25, 85);
    q.vx = std::cos(th) * v, q.vy = std::sin(th) * v * 0.75f, q.vz = rng.Range(20, 120);
    q.turn = rng.Range(0, 2 * kPi);
    q.spin = rng.Range(-9, 9);
    q.life = kChipLife * rng.Range(0.75f, 1.0f);
    q.fade = 0.5f;
    q.scale = rng.Range(0.6f, 1.15f);
    q.r = 0.80f, q.g = 0.93f;
  }
}

void Pieces::Step(float dt, std::vector<Splash>* blood) {
  for (Piece& q : p) {
    q.age += dt;
    if (q.landed) continue;
    q.vz -= kGravity * dt;
    q.x += q.vx * dt, q.y += q.vy * dt, q.z += q.vz * dt;
    q.turn += q.spin * dt;
    if (q.gib) q.frame = q.first + static_cast<int>(q.age * 13) % kGibTurn;
    if (q.gib && blood && (q.drip -= dt) <= 0 && q.z > 0) {
      blood->push_back({q.x, q.y, q.z, false, q.owner});
      q.drip = rng.Range(0.05f, 0.12f);
    }
    if (q.z > 0) continue;
    q.z = 0;
    if (q.gib && blood) blood->push_back({q.x, q.y, 0, true, q.owner});
    if (q.bounces < 2 && q.vz < -90) {
      ++q.bounces;
      q.vz *= -0.32f, q.vx *= 0.5f, q.vy *= 0.5f, q.spin *= 0.5f;
    } else {
      q.landed = true;
      q.vx = q.vy = q.vz = q.spin = 0;
    }
  }
  p.erase(std::remove_if(p.begin(), p.end(), [](const Piece& q) { return q.age >= q.life; }), p.end());
}

void Pieces::Release(int32_t owner) {
  for (Piece& q : p)
    if (q.owner == owner && q.life >= kStays) q.life = q.age + q.fade;
}

void Pieces::Settle(int32_t owner) {
  std::vector<Piece> rest;
  std::vector<Piece> mine;
  for (const Piece& q : p) (q.owner == owner ? mine : rest).push_back(q);
  p.swap(mine);
  for (int i = 0; i < 150; ++i) Step(1 / 30.0f, nullptr);
  rest.insert(rest.end(), p.begin(), p.end());
  p.swap(rest);
}

bool ParseGibs(const std::vector<uint8_t>& f, Atlas* out) {
  if (f.size() < 14 || std::memcmp(f.data(), "PFG1", 4) != 0) return false;
  const int w = U16(&f[4]), h = U16(&f[6]), cell = U16(&f[8]), cols = U16(&f[10]), n = U16(&f[12]);
  const size_t at = 14 + size_t(n) * 8;
  if (n != kGibFrames + kChunks || !cell || !cols || cols * cell > w || (n + cols - 1) / cols * cell > h || f.size() <= at) return false;
  Atlas a;
  a.w = w, a.h = h;
  for (int i = 0; i < n; ++i) {
    const uint8_t* p = &f[14 + size_t(i) * 8];
    Atlas::Frame r;
    r.x = i % cols * cell + 1, r.y = i / cols * cell + 1;
    r.w = I16(p), r.h = I16(p + 2);
    r.cx = 0.5f * float(r.w), r.cy = 0.5f * float(r.h);
    if (r.w <= 0 || r.h <= 0 || r.w > cell - 2 || r.h > cell - 2) return false;
    a.frames.push_back(r);
  }
  if (!Unpack(&f[at], f.size() - at, &a.rgba, size_t(w) * size_t(h) * 4)) return false;
  *out = std::move(a);
  return true;
}

void DecodeBc3(const uint8_t* in, int w, int h, uint8_t* out, int stride) {
  for (int by = 0; by < h; by += 4)
    for (int bx = 0; bx < w; bx += 4, in += 16) {
      int al[8] = {in[0], in[1]};
      for (int i = 1; i < 7; ++i)
        al[i + 1] = in[0] > in[1] ? ((7 - i) * in[0] + i * in[1]) / 7 : i < 5 ? ((5 - i) * in[0] + i * in[1]) / 5 : i == 5 ? 0 : 255;
      uint64_t ab = 0;
      for (int i = 0; i < 6; ++i) ab |= uint64_t(in[2 + i]) << (8 * i);
      int col[4][3];
      for (int k = 0; k < 2; ++k) {
        const int c = U16(in + 8 + 2 * k);
        col[k][0] = (c >> 11) * 255 / 31, col[k][1] = (c >> 5 & 63) * 255 / 63, col[k][2] = (c & 31) * 255 / 31;
      }
      for (int j = 0; j < 3; ++j) col[2][j] = (2 * col[0][j] + col[1][j]) / 3, col[3][j] = (col[0][j] + 2 * col[1][j]) / 3;
      const uint32_t cb = uint32_t(U16(in + 12)) | uint32_t(U16(in + 14)) << 16;
      for (int i = 0; i < 16; ++i) {
        const int x = bx + i % 4, y = by + i / 4;
        if (x >= w || y >= h) continue;
        uint8_t* o = out + size_t(y) * size_t(stride) + size_t(x) * 4;
        for (int j = 0; j < 3; ++j) o[j] = uint8_t(col[cb >> (2 * i) & 3][j]);
        o[3] = uint8_t(al[ab >> (3 * i) & 7]);
      }
    }
}

}  // namespace pstf::deaths
