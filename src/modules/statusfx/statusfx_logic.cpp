// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/statusfx/statusfx_logic.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <sstream>

namespace pstf::statusfx {
namespace {

constexpr float kPi = 3.14159265f;

const char* const kNames[] = {"fear",     "stun",  "stunloop", "blind", "acid",    "sonic", "mantle", "confuse", "fearold",
                              "burn",     "spectral", "frost", "rime",  "shock", "corrode", "toxin", "daze",
                              "blast",    "flare"};
static_assert(sizeof(kNames) / sizeof(kNames[0]) == static_cast<size_t>(Fx::Count), "a name per effect");

float Lerp(float a, float b, float t) { return a + (b - a) * t; }
float Clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

// Emitter births in [t0, t1) at `rate` per second while the window overlaps [from, to).
int Births(float* acc, float rate, float t0, float t1, float from = 0, float to = 1e9f) {
  const float a = std::max(t0, from), b = std::min(t1, to);
  if (b <= a || rate <= 0) return 0;
  *acc += rate * (b - a);
  const int n = static_cast<int>(*acc);
  *acc -= static_cast<float>(n);
  return n;
}

// A direction inside a cone of half angle `half` around up (z), or anywhere for half >= pi.
void Direction(Rng& r, float half, float* x, float* y, float* z) {
  const float th = r.Range(0, 2 * kPi);
  const float cz = Lerp(1.0f, std::cos(std::min(half, kPi)), r.Next());
  const float s = std::sqrt(std::max(0.0f, 1 - cz * cz));
  *x = s * std::cos(th);
  *y = s * std::sin(th);
  *z = cz;
}

// A point on a creature's body: within `rad` m of its axis, z0..z1 m above its feet.
void BodyPoint(Rng& r, float rad, float z0, float z1, Particle* q) {
  const float th = r.Range(0, 2 * kPi), d = rad * std::sqrt(r.Next());
  q->x = d * std::cos(th);
  q->y = d * std::sin(th);
  q->z = r.Range(z0, z1);
}

void Tint(Particle* q, float r0, float g0, float b0, float r1, float g1, float b1) {
  q->r0 = r0, q->g0 = g0, q->b0 = b0, q->r1 = r1, q->g1 = g1, q->b1 = b1;
}

int Pick(Rng& r, int n) { return static_cast<int>(r.Next() * static_cast<float>(n)) % n; }

// A puff of simulated smoke, its frame and turn by chance.
void Smoke(Rng& r, Particle* q, float lit) {
  q->strip = kSmokeStrip;
  q->sframe = r.Range(0, 32);
  q->sfps = r.Range(9, 14);
  q->rot = r.Range(0, 2 * kPi);
  q->vrot = r.Range(-0.5f, 0.5f);
  q->lit = lit;
}

// Acid and venom. Tints over the atlas' olive green (premultiplied: over 1 brightens).
struct Liquid {
  float r, g, b;     // runs, patch, puddles
  float dr, dg, db;  // the flying drop (a white cell)
};
const Liquid kAcidTint = {1.35f, 1.5f, 1.2f, 0.7f, 0.95f, 0.18f};
const Liquid kVenomTint = {0.65f, 1.3f, 1.0f, 0.22f, 0.62f, 0.14f};

void MakeLiquid(Particle* q, const Liquid& c) {
  q->additive = false;
  q->lit = 0.4f;  // some light of its own
  q->acid = true;
  Tint(q, c.r, c.g, c.b, c.r, c.g, c.b);
}

// A thread running down from the chest (mode 6); Update lets its bead go at the end.
void Run(Rng& r, Particle* q, const Liquid& c, float size) {
  q->x = r.Range(-0.21f, 0.21f), q->y = -0.13f;
  q->top_z = q->z = r.Range(1.12f, 1.42f);
  q->vz = -r.Range(0.65f, 1.1f);
  q->gz = -r.Range(0.1f, 0.6f);
  q->life = r.Range(0.4f, 0.7f);
  q->size0 = q->size1 = r.Range(0.13f, 0.21f) * size;
  q->a0 = q->a1 = 0.97f;
  q->fade_in = 0.04f;
  q->strip = kDripStrip;
  q->still = true;
  q->sframe = static_cast<float>(Pick(r, 4));
  q->mode = 6;
  MakeLiquid(q, c);
}

void Warped(Particle* q, WarpKind k, float x, float z, float life, float size0, float size1, float strength) {
  q->warp = k;
  q->x = x, q->z = z;
  q->life = life;
  q->size0 = size0, q->size1 = size1;
  q->a0 = strength, q->a1 = 0;
}

int Scaled(float n, float power, Rng& r) {  // n x power, the fraction rounded by chance
  const float v = n * power;
  const int k = static_cast<int>(v);
  return k + (r.Next() < v - static_cast<float>(k) ? 1 : 0);
}

}  // namespace

const StripDef kStrips[kStripCount] = {{0, 0, 1, 1, 1, 1},         {0, 0, 128, 256, 16, 32},   {0, 512, 128, 256, 16, 32},
                                       {0, 1024, 204, 204, 10, 25}, {0, 1636, 128, 128, 16, 32}, {0, 1892, 128, 128, 4, 4},
                                       {512, 1892, 64, 128, 4, 4},  {0, 2020, 204, 204, 10, 20},
                                       {768, 1892, 128, 128, 4, 4}, {0, 2428, 128, 128, 16, 32}, {0, 2684, 128, 256, 16, 32}};

const char* FxName(Fx f) { return f < Fx::Count ? kNames[static_cast<int>(f)] : "?"; }

bool FxFromName(const std::string& name, Fx* out) {
  std::string n;
  for (char c : name) n += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  for (int i = 0; i < static_cast<int>(Fx::Count); ++i)
    if (n == kNames[i]) {
      *out = static_cast<Fx>(i);
      return true;
    }
  return false;
}

bool IsLoop(Fx f) { return f == Fx::Fear || f == Fx::FearOld || f == Fx::StunLoop || f == Fx::Confuse; }

float FxLength(Fx f) {
  switch (f) {
    case Fx::Fear:
    case Fx::FearOld: return 1.5f;
    case Fx::Stun: return 0.967f;      // vim_mentstun emits 0.033..0.967 (1.97 s with its tail)
    case Fx::StunLoop: return 1.0f;    // vdr_mindhit03 "duration"
    case Fx::Blind: return 1.0f;       // vim_blinddeaf emits 0..1.0
    case Fx::Acid: return 0.65f;
    case Fx::Sonic: return 0.967f;     // vim_shwngsonc01 "impact"
    case Fx::Mantle: return 0.833f;    // vim_cntmantle "impact"
    case Fx::Confuse: return 1.0f;     // one turn of the rings
    case Fx::Burn:
    case Fx::Spectral:
    case Fx::Blast: return 0.8f;
    case Fx::Flare: return 0.6f;
    case Fx::Frost:
    case Fx::Rime: return 0.6f;
    case Fx::Shock: return 0.45f;
    case Fx::Corrode: return 0.65f;
    case Fx::Toxin: return 0.6f;
    case Fx::Daze: return 0.4f;
    default: return 1.0f;
  }
}

float Rng::Next() {
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return static_cast<float>(s >> 8) / 16777216.0f;
}

float PxPerMetre(float head_px) {
  if (head_px <= 0) head_px = 70;
  return std::clamp(head_px / (1.9f * kCosE), 18.0f, 80.0f);
}

namespace {
// Each ring: its tilt from level (rad), which way it faces about the vertical at the start (rad), how fast its
// head goes round (rad/s; the middle one the other way), the phase its head starts at. The three cross like an
// atom's orbits; all of them turn slowly about the vertical, so the knot keeps changing.
struct SwirlRing {
  float tilt, yaw, spin, phase;
};
constexpr SwirlRing kSwirl[kSwirlRings] = {{1.05f, 0.0f, 6.6f, 0.0f}, {1.2f, 2.1f, -7.4f, 2.0f}, {0.85f, 4.2f, 7.0f, 4.1f}};
constexpr float kSwirlYawSpin = 0.55f;  // rad/s the whole knot turns about the vertical
}  // namespace

void SwirlPoint(int k, float t, float off, float* x, float* y, float* z) {
  const SwirlRing& r = kSwirl[((k % kSwirlRings) + kSwirlRings) % kSwirlRings];
  const float grow = t >= kSwirlGrow ? 1.0f : 0.35f + 0.65f * Clamp01(t / kSwirlGrow);
  const float rad = kSwirlR * grow;
  const float a = r.phase + r.spin * t - (r.spin < 0 ? -off : off);
  const float lx = rad * std::cos(a), ly = rad * std::sin(a);
  // tilt about x, then turn about the vertical
  const float ty = ly * std::cos(r.tilt), tz = ly * std::sin(r.tilt);
  const float yaw = r.yaw + kSwirlYawSpin * t, c = std::cos(yaw), s = std::sin(yaw);
  *x = lx * c - ty * s;
  *y = lx * s + ty * c;
  *z = kHeadM + kSwirlZ + tz + 0.025f * std::sin(1.9f * t);  // the knot bobs a little
}

Particle& System::Add(int32_t owner) {
  if (p.size() >= max_particles) p.erase(p.begin());  // oldest first
  p.emplace_back();
  p.back().owner = owner;
  p.back().ttl = ttl_;
  return p.back();
}

void System::Start(Fx fx, int32_t owner, float power) {
  if (IsLoop(fx))
    for (Instance& in : inst)
      if (in.fx == fx && in.owner == owner && !in.stopping) return;  // already running
  Instance in;
  in.fx = fx;
  in.owner = owner;
  in.power = power;
  inst.push_back(in);
}

void System::Stop(Fx fx, int32_t owner) {
  for (Instance& in : inst)
    if (in.fx == fx && in.owner == owner) in.stopping = true;
  if (fx == Fx::Confuse)  // the rings and stars fade out together, now: nothing outlasts the state by more than that
    for (Particle& q : p)
      if (q.swirl && q.owner == owner && q.ttl > kShowFade) q.ttl = kShowFade;
  if (fx == Fx::Fear)
    for (Particle& q : p)
      if (q.dread && q.owner == owner) q.ttl = std::min(q.ttl, kHauntEnd);
  if (fx == Fx::FearOld)
    for (Particle& q : p)
      if (q.haunt && q.owner == owner && q.life > q.age + kHauntEnd) q.life = q.age + kHauntEnd;
}

bool System::Active(Fx fx, int32_t owner) const {
  for (const Instance& in : inst)
    if (in.fx == fx && in.owner == owner && !in.stopping) return true;
  return false;
}

int System::Count(int32_t owner) const {
  int n = 0;
  for (const Particle& q : p) n += q.owner == owner;
  return n;
}

void System::Forget(int32_t owner) {
  inst.erase(std::remove_if(inst.begin(), inst.end(), [&](const Instance& i) { return i.owner == owner; }), inst.end());
  p.erase(std::remove_if(p.begin(), p.end(), [&](const Particle& q) { return q.owner == owner; }), p.end());
}

// Each effect, ported from its NWN model: emitter positions, rates, lives, speeds, sizes, colours.
void System::Emit(Instance& in, float t0, float t1) {
  Rng& r = rng;
  const int32_t o = in.owner;
  const float h = kHeadM;
  switch (in.fx) {
    case Fx::Fear: {
      // Small black skulls appear over the head one after another, each in its own fire, and sink past the body,
      // left and right in turn, fading out on the way down; embers rise off the creature. Five or so show at a time.
      constexpr float kEvery = 0.45f, kLife = 2.4f;  // s between two skulls, s one takes to the bottom
      constexpr float kTop = 0.78f, kBottom = 0.35f;  // of its centre: over the head, over the feet
      if (!in.fired) {
        in.fired = true;
        in.acc[0] = 1.0f;  // the first one at once
      }
      const int ns = Births(&in.acc[0], 1.0f / kEvery, t0, t1);
      for (int i = 0; i < ns; ++i) {
        const float side = in.acc[2] > 0 ? -1.0f : 1.0f;
        in.acc[2] = in.acc[2] > 0 ? 0.0f : 1.0f;
        const float x = side * r.Range(0.16f, 0.46f), y = r.Range(-0.2f, 0.05f);
        const float size = r.Range(0.44f, 0.54f);  // of the cell; the skull in it is 3/4 as high
        const float vz = (kBottom - (h + kTop)) / kLife;
        const auto falling = [&](Particle* q) {
          q->x = x, q->y = y, q->z = h + kTop;
          q->vx = -0.05f * side, q->vz = vz;
          q->life = kLife;
          q->a1 = 0.0f;
          q->fade_in = 0.25f;
          q->hold = 0.35f;
          q->dread = true;
        };
        for (int k = 0; k < 2; ++k) {  // its fire: two flames that stand on the jaw and stream up as it sinks
          Particle& q = Add(o);
          falling(&q);
          q.x += (k ? 0.05f : -0.03f) * side;
          q.z -= size * (k ? 0.40f : 0.46f);
          q.size0 = size * (k ? 2.7f : 2.2f);
          q.size1 = q.size0 * 1.1f;
          q.a0 = k ? 0.8f : 0.95f;
          q.strip = k ? kLickStrip : kFlameStrip;
          q.base = true;
          q.sframe = r.Range(0, 32);
          q.sfps = 26;
          q.rot = r.Range(-0.1f, 0.1f);
          Tint(&q, 1, 1, 1, 1.0f, 0.45f, 0.18f);  // a dying flame cools to red
        }
        Particle& q = Add(o);
        falling(&q);
        q.size0 = size, q.size1 = size * 0.85f;
        q.a0 = 1.0f;
        q.hold = 0.5f;  // black for longer than its fire is bright
        q.fade_in = 0.15f;
        q.strip = kSkullStrip;
        Tint(&q, 0.13f, 0.10f, 0.09f, 0.13f, 0.10f, 0.09f);  // the bone's relief just shows in the black
      }
      const int ne = Births(&in.acc[1], 9.0f, t0, t1);
      for (int i = 0; i < ne; ++i) {  // embers
        Particle& q = Add(o);
        BodyPoint(r, 0.42f, 0.7f, 2.3f, &q);
        q.vx = r.Range(-0.15f, 0.15f), q.vz = r.Range(0.5f, 1.1f);
        q.life = r.Range(0.5f, 0.9f);
        q.size0 = 0.05f, q.size1 = 0.015f;
        q.a1 = 0.0f;
        q.hold = 0.4f;
        q.cell = kStreak;
        q.mode = 1;
        q.dread = true;
        Tint(&q, 1.0f, 0.7f, 0.28f, 0.85f, 0.18f, 0.02f);
      }
      break;
    }
    case Fx::FearOld: {
      // A spectral skull slams in over the head and hangs there as long as the fear lasts, bobbing and screaming,
      // in violet shadow flame; shadow streams off it and round the shoulders. Stop lets it tear apart.
      // At the NWN numbers it read too big over a PST sprite: everything runs at 60 % of them.
      constexpr float kSkullZ = 0.74f;  // of the skull's centre over the head
      constexpr float kSize = 0.6f;
      if (!in.fired) {
        in.fired = true;
        Particle& q = Add(o);
        q.haunt = true;
        q.z = h + kSkullZ;
        q.life = 1e9f;
        q.size0 = q.size1 = 1.25f * kSize;
        q.a0 = q.a1 = 0.72f;  // the flame behind it shows through
        q.fade_in = 0.15f;
        q.strip = kSkullStrip;
        Tint(&q, 0.78f, 0.62f, 1.1f, 0.78f, 0.62f, 1.1f);
      }
      const int nf = Births(&in.acc[0], 13.0f, t0, t1);
      for (int i = 0; i < nf; ++i) {  // shadow flame behind the skull
        Particle& q = Add(o);
        q.x = r.Range(-0.3f, 0.3f);
        q.z = h + kSkullZ - r.Range(0.35f, 0.6f);
        q.vz = r.Range(0.05f, 0.25f);
        q.life = r.Range(0.5f, 0.8f);
        q.size0 = r.Range(1.5f, 2.2f) * kSize;
        q.size1 = q.size0 * 1.15f;
        q.a0 = 0.6f, q.a1 = 0.0f;
        q.fade_in = 0.15f;
        q.hold = 0.3f;
        q.strip = r.Next() < 0.5f ? kFlameStrip : kLickStrip;
        q.base = q.mono = true;
        q.sframe = r.Range(0, 32);
        q.sfps = 22;
        q.rot = r.Range(-0.25f, 0.25f);
        Tint(&q, 0.5f, 0.2f, 0.95f, 0.24f, 0.07f, 0.55f);
      }
      const int n = Births(&in.acc[1], 11.0f, t0, t1);
      for (int i = 0; i < n; ++i) {  // shadow round the head and shoulders
        Particle& q = Add(o);
        BodyPoint(r, 0.36f, 1.2f, 2.0f, &q);
        q.vx = q.x * 0.3f, q.vy = q.y * 0.3f, q.vz = r.Range(0.1f, 0.35f);
        q.life = r.Range(1.0f, 1.5f);
        q.size0 = 0.5f * kSize;
        q.size1 = 1.15f * kSize;
        q.a0 = 0.5f;
        q.a1 = 0.0f;
        q.fade_in = 0.3f;
        Smoke(r, &q, 0);
        q.spin = 1.4f;
        Tint(&q, 0.26f, 0.15f, 0.42f, 0.08f, 0.05f, 0.16f);
      }
      break;
    }
    case Fx::Stun: {
      // vim_mentstun: two star emitters circle the head (radius 0.5 m, about one turn a second) from 0.033 to
      // 1.0 s, 5 stars/s each (life 0.5 / 1.0 s, 0.3 -> 0 m, white fading out, 4 frames at 8 fps); a burst of
      // lightning streaks from the head (200/s in NWN, 0.033..0.967 s, life 0.3 s, 3 m/s any direction,
      // 0.5 -> 0 m, alpha 0.2 -> 0.5, light blue).
      for (int e = 0; e < 2; ++e) {
        const int n = Births(&in.acc[e], 5.0f, t0, t1, 0.033f, 1.0f);
        for (int i = 0; i < n; ++i) {
          const float t = Lerp(t0, t1, r.Next());
          const float ang = (e ? kPi : 0.0f) + 6.3f * t;
          Particle& q = Add(o);
          q.x = 0.5f * std::cos(ang);
          q.y = 0.5f * std::sin(ang);
          q.z = h + 0.05f;
          q.life = e ? 1.0f : 0.5f;
          q.size0 = 0.3f;
          q.size1 = 0.0f;
          q.r1 = q.g1 = q.b1 = 0.0f;  // white -> black (additive: fades out)
          q.cell = kGlint;
          q.frames = 4;
          q.fps = 8;
        }
      }
      const int n = Births(&in.acc[2], 120.0f, t0, t1, 0.033f, 0.967f);
      for (int i = 0; i < n; ++i) {
        Particle& q = Add(o);
        float dx, dy, dz;
        Direction(r, kPi, &dx, &dy, &dz);
        q.z = h + 0.13f;
        q.vx = dx * 3;
        q.vy = dy * 3;
        q.vz = dz * 3;
        q.life = 0.3f;
        q.size0 = 0.5f;
        q.size1 = 0.0f;
        q.a0 = 0.5f;
        q.a1 = 0.2f;
        q.r0 = q.r1 = 0.6f;
        q.g0 = q.g1 = 0.85f;
        q.cell = static_cast<uint8_t>(kBolt + static_cast<int>(r.Next() * 4) % 4);
        q.mode = 1;
      }
      break;
    }
    case Fx::Confuse: {
      // The Infinity Engine's confusion: thin yellow rings swirl over the head, crossing like an atom's orbits,
      // with violet stars riding them and small yellow sparkles twinkling on them. Each ring is drawn by its head
      // leaving short dashes behind it, which fade within half a turn: a swirling line. Opens from a third of its
      // size in kSwirlGrow s. Distinct from stun (stars circling level at the head, no rings) and fear (a skull).
      for (int k = 0; k < kSwirlRings; ++k) {
        const int n = Births(&in.acc[k], 48.0f, t0, t1);
        for (int i = 0; i < n; ++i) {  // the ring's line
          const float t = Lerp(t0, t1, (static_cast<float>(i) + r.Next()) / static_cast<float>(n));
          Particle& q = Add(o);
          SwirlPoint(k, t, 0, &q.x, &q.y, &q.z);
          float nx, ny, nz;  // the way the head goes, on screen: the dash lies along it
          SwirlPoint(k, t + 0.01f, 0, &nx, &ny, &nz);
          const float sx = nx - q.x, sy = -((nz - q.z) * kCosE + (ny - q.y) * kSinE);
          q.rot = std::atan2(sx, -sy);
          q.mode = 7;
          q.life = 0.8f;  // the line reaches nearly all the way round behind its head: an ellipse
          q.size0 = 0.075f;
          q.size1 = 0.055f;
          q.a0 = 0.95f, q.a1 = 0.0f;
          q.hold = 0.1f;
          Tint(&q, 0.95f, 1.0f, 0.4f, 0.62f, 0.6f, 0.68f);  // yellow-green at the head, a pale grey line behind
          q.cell = kStreak;
          q.swirl = q.dim_back = true;
        }
      }
      const int ns = Births(&in.acc[3], 2.0f, t0, t1);
      for (int i = 0; i < ns; ++i) {  // big violet stars riding the rings a little behind their heads
        const int k = Pick(r, kSwirlRings);
        const float rt0 = Lerp(t0, t1, r.Next()), off = r.Range(0.3f, 1.4f);
        const float life = r.Range(1.3f, 1.8f), size = r.Range(0.16f, 0.19f), rot = r.Range(0, kPi * 0.5f);
        const float vrot = (k % 2 ? -1.0f : 1.0f) * r.Range(1.0f, 2.0f);
        const bool lilac = r.Next() < 0.25f;
        for (int part = 0; part < 3; ++part) {  // a four-pointed star: two crossed tapered streaks and a bright core
          Particle& q = Add(o);
          q.ring = static_cast<int8_t>(k);
          q.ring_t0 = rt0;
          q.ring_off = off;
          SwirlPoint(k, rt0, off, &q.x, &q.y, &q.z);
          q.life = life;
          q.a0 = 1.0f, q.a1 = 0.0f;
          q.fade_in = 0.2f;
          q.hold = 0.65f;
          if (part < 2) {
            q.cell = kStreak;
            q.mode = 8;
            q.size0 = size;
            q.size1 = size * 0.85f;
            q.rot = rot + (part ? kPi * 0.5f : 0.0f);
            if (lilac) Tint(&q, 0.88f, 0.76f, 1.0f, 0.72f, 0.58f, 1.0f);
            else Tint(&q, 0.7f, 0.5f, 1.0f, 0.56f, 0.36f, 1.0f);  // violet
          } else {
            q.cell = kGlint;
            q.size0 = size * 0.7f;
            q.size1 = size * 0.6f;
            q.rot = rot;
            Tint(&q, 0.85f, 0.75f, 1.0f, 0.7f, 0.55f, 1.0f);  // its bright heart
          }
          q.vrot = vrot;
          q.swirl = q.dim_back = true;
        }
      }
      const int nk = Births(&in.acc[4], 9.0f, t0, t1);
      for (int i = 0; i < nk; ++i) {  // yellow sparkles on the rings, twinkling and gone
        Particle& q = Add(o);
        const int k = Pick(r, kSwirlRings);
        q.ring = static_cast<int8_t>(k);
        q.ring_t0 = Lerp(t0, t1, r.Next());
        q.ring_off = r.Range(0.0f, 2.5f);
        SwirlPoint(k, q.ring_t0, q.ring_off, &q.x, &q.y, &q.z);
        q.life = r.Range(0.3f, 0.5f);
        q.size0 = 0.0f;
        q.size1 = r.Range(0.09f, 0.13f);
        Tint(&q, 1.0f, 0.95f, 0.45f, 0.0f, 0.0f, 0.0f);  // additive: to black = out
        q.cell = kGlint;
        q.frames = 4;
        q.fps = 12;
        q.frame0 = static_cast<uint8_t>(Pick(r, 4));
        q.swirl = q.dim_back = true;
      }
      break;
    }
    case Fx::StunLoop: {
      // vdr_mindhit03: a dummy turning once a second (clockwise from above) carries two emitters 0.45 m out:
      // 8 blue stars/s (life 0.7 s, 0.3 -> 0 m, (0.44, 0.66, 1) -> (0.61, 0.77, 1), 20 fps, jitter 0.1 m/s)
      // and 5 white stars/s opposite (life 0.5 s, 0.2 -> 0.05 m, 30 fps). The stars turn with the dummy.
      const float spin = -2 * kPi;
      for (int e = 0; e < 2; ++e) {
        const int n = Births(&in.acc[e], e ? 5.0f : 8.0f, t0, t1);
        for (int i = 0; i < n; ++i) {
          const float t = Lerp(t0, t1, r.Next());
          const float ang = (e ? kPi * 0.5f : -kPi * 0.5f) + spin * t;
          Particle& q = Add(o);
          q.x = 0.45f * std::cos(ang);
          q.y = 0.45f * std::sin(ang);
          q.z = h + 0.02f;
          q.spin = spin;
          if (!e) {
            float dx, dy, dz;
            Direction(r, kPi, &dx, &dy, &dz);
            q.vx = dx * 0.1f, q.vy = dy * 0.1f, q.vz = dz * 0.1f;
            q.life = 0.7f;
            q.size0 = 0.3f;
            q.size1 = 0.0f;
            q.r0 = 0.44f, q.g0 = 0.66f, q.r1 = 0.61f, q.g1 = 0.77f;
            q.fps = 20;
          } else {
            q.life = 0.5f;
            q.size0 = 0.2f;
            q.size1 = 0.05f;
            q.fps = 30;
          }
          q.cell = kGlint;
          q.frames = 4;
          q.frame0 = static_cast<uint8_t>(r.Next() * 4) % 4;
        }
      }
      break;
    }
    case Fx::Blind: {
      // vim_blinddeaf: two emitters circle the head 0.43 m out (about 6.5 rad/s) for 1 s, 7 glints/s each:
      // life 1 s, growing 0 -> 1.5 m while they fade (white -> black), turning -2 rad/s, 16 fps.
      for (int e = 0; e < 2; ++e) {
        const int n = Births(&in.acc[e], 7.0f, t0, t1, 0.0f, 1.0f);
        for (int i = 0; i < n; ++i) {
          const float t = Lerp(t0, t1, r.Next());
          const float ang = (e ? kPi : 0.0f) + 6.5f * t;
          Particle& q = Add(o);
          q.x = 0.43f * std::cos(ang);
          q.y = 0.43f * std::sin(ang);
          q.z = h;
          q.life = 1.0f;
          q.size0 = 0.0f;
          q.size1 = 1.1f;
          q.r0 = 0.85f, q.g0 = 0.92f;
          q.r1 = q.g1 = q.b1 = 0.0f;
          q.vrot = -2.0f;
          q.cell = kGlint;
          q.frames = 4;
          q.fps = 16;
        }
      }
      break;
    }
    case Fx::Acid: {
      // Poisoned: venom sweats out of the chest, runs down and drips, a thin sick vapour hangs on the body. It
      // plays again every few seconds while the state lasts, so it is kept small. Nothing over the head.
      const int nr = Births(&in.acc[0], 11.0f, t0, t1);
      for (int i = 0; i < nr; ++i) Run(r, &Add(o), kVenomTint, 0.85f);
      const int nv = Births(&in.acc[1], 7.0f, t0, t1);
      for (int i = 0; i < nv; ++i) {
        Particle& q = Add(o);
        BodyPoint(r, 0.24f, 0.5f, 1.1f, &q);
        q.vz = r.Range(0.06f, 0.2f);
        q.life = r.Range(0.9f, 1.3f);
        q.size0 = 0.35f;
        q.size1 = 0.75f;
        q.a0 = 0.3f;
        q.a1 = 0.0f;
        q.fade_in = 0.25f;
        q.additive = false;
        Smoke(r, &q, 0.7f);
        Tint(&q, 0.45f, 0.75f, 0.28f, 0.28f, 0.45f, 0.2f);
      }
      break;
    }
    case Fx::Sonic: {
      // vim_shwngsonc01: four spark emitters wait at the head (0.2 m below the attach point), then from 0.3 to
      // 0.6 s swing out 0.37 m on the diagonals and in again to 0.5 m above it, 10 sparks/s each all along (life
      // 0.2 s, 0.6 -> 0.1 m, 3 frames at 15 fps). At 0.6 s it bursts there: one big glint (2 m in NWN) to 0.93 s
      // and 5 smoke puffs (0.5 + 0.3 m/s in a 120 degree cone up, life 1 s, 0.2 -> 1 m, turning 1 rad/s).
      const float gr = 1.0f, gg = 1.0f, gb = 1.0f;
      for (int e = 0; e < 4; ++e) {
        const int n = Births(&in.acc[e], 10.0f, t0, t1, 0.0f, 0.933f);
        for (int i = 0; i < n; ++i) {
          const float t = Lerp(t0, t1, r.Next());
          const float s = Clamp01((t - 0.3f) / 0.3f);
          const float ang = kPi * 0.25f + kPi * 0.5f * e;
          const float rad = t > 0.6f ? 0.0f : 0.37f * std::sin(kPi * s);
          Particle& q = Add(o);
          q.x = rad * std::cos(ang);
          q.y = rad * std::sin(ang);
          q.z = h - 0.2f + 0.7f * (1 - std::cos(kPi * s)) * 0.5f;
          q.life = 0.2f;
          q.size0 = 0.6f;
          q.size1 = 0.1f;
          q.cell = kGlint;
          q.frames = 3;
          q.fps = 15;
        }
      }
      if (!in.fired && t1 >= 0.6f) {
        in.fired = true;
        Particle& g = Add(o);
        g.z = h + 0.5f;
        g.life = 0.35f;
        g.size0 = 1.2f;
        g.size1 = 1.3f;
        g.a0 = 0.9f;
        g.a1 = 0.0f;
        g.hold = 0.5f;
        g.r0 = g.r1 = gr, g.g0 = g.g1 = gg, g.b0 = g.b1 = gb;
        g.cell = kBurst;
        g.rot = r.Range(0, 2 * kPi);
        g.vrot = 1.0f;
        for (int i = 0; i < 5; ++i) {
          Particle& q = Add(o);
          float dx, dy, dz;
          Direction(r, kPi / 3, &dx, &dy, &dz);
          const float v = 0.5f + r.Range(0, 0.3f);
          q.z = h + 0.5f;
          q.vx = dx * v, q.vy = dy * v, q.vz = dz * v;
          q.life = 1.0f;
          q.size0 = 0.2f;
          q.size1 = 1.0f;
          q.a0 = 0.8f;
          q.a1 = 0.0f;
          q.r1 = gr, q.g1 = gg, q.b1 = gb;
          q.cell = kSmoke;
          Smoke(r, &q, 0.3f);
        }
      }
      break;
    }
    case Fx::Mantle: {
      // vim_cntmantle: 12 columns x 4 rows of glassy panes on a cylinder round the body (rows 0.41, 1.01,
      // 1.58, 2.18 m; 1.5 m out in NWN), each 0.55 m, blue: they fade in in turn (0.1 .. 0.27 s), close in,
      // hold to 0.5 s and are gone by 0.73 s. A blue glow at the chest under them.
      if (in.fired) break;
      in.fired = true;
      static const float rows[4] = {0.41f, 1.01f, 1.58f, 2.18f};
      for (int c = 0; c < 12; ++c)
        for (int rw = 0; rw < 4; ++rw) {
          Particle& q = Add(o);
          q.theta = (c + 0.5f) * kPi / 6.0f;
          q.rad0 = 0.85f;  // NWN 1.5 m: too wide among PST's crowds
          q.rad1 = 0.62f;
          q.close_t = 0.3f;
          q.z = rows[rw];
          q.delay = r.Range(0.0f, 0.13f);
          q.life = 0.73f;
          q.fade_in = 0.14f;
          q.hold = 0.55f;
          q.a0 = 0.5f;  // 48 additive panes: brighter washes out to white
          q.a1 = 0.0f;
          q.size0 = q.size1 = 0.42f;
          q.r0 = q.r1 = 0.28f, q.g0 = q.g1 = 0.45f;
          q.cell = kShard;
          q.mode = 3;
        }
      Particle& g = Add(o);
      g.z = 1.0f;
      g.life = 0.6f;
      g.size0 = 1.6f;
      g.size1 = 2.2f;
      g.a0 = 0.35f;
      g.a1 = 0.0f;
      g.r0 = g.r1 = 0.25f, g.g0 = g.g1 = 0.4f;
      g.cell = kGlow;
      break;
    }
    case Fx::Burn:
    case Fx::Spectral:
    case Fx::Blast:
    case Fx::Flare: {
      // Fire: a fireball bursts at the chest and rolls into black smoke, tall flames stand on the body for a
      // second, small ones lick off it, embers spray, the air shimmers, a heavy hit sends out a shock wave.
      // Magic fire: the same hit in other sprites: a white-hot ball that burns out without smoke, soft golden flames,
      // twinkling sparks that float up instead of embers that fall.
      // Blast: two more balls burst beside the first, small ones are thrown out of it with big sparks, always with the shock wave.
      // Flare: no ball and no smoke: a blue flash, then a tall narrow jet of flame up the body with blue flames in it, embers shoot up.
      const bool magic = in.fx == Fx::Spectral, blast = in.fx == Fx::Blast, flare = in.fx == Fx::Flare;
      const float P = in.power, grow = PowerSize(P);
      if (!in.fired) {
        in.fired = true;
        in.acc[0] = in.acc[1] = 0.99f;  // the first flames at once, however light the hit
        if (P >= 0.6f && !flare) {  // a minor hit only licks and sparks
        Particle& b = Add(o);
        b.z = 1.0f;
        b.vz = 0.3f;
        b.life = 0.85f;
        b.size0 = 2.1f * grow;
        b.size1 = 2.6f * grow;
        b.a0 = 1.0f, b.a1 = 0.0f;
        b.hold = 0.55f;
        b.strip = kBoomStrip;
        if (magic) {  // swells, then burns out
          b.strip = kOrbStrip;
          b.sframe = r.Range(0, 32);
          b.sfps = 30;
          b.life = 0.6f;
          b.hold = 0.25f;
          b.size0 = 0.9f * grow;
          b.size1 = 2.3f * grow;
          Tint(&b, 1, 1, 1, 1.0f, 0.6f, 0.25f);
        }
        b.rot = r.Range(-0.5f, 0.5f);
        }
        for (int i = 0; blast && i < 2; ++i) {
          Particle& b = Add(o);
          b.x = (i ? 0.42f : -0.42f) * grow, b.z = 1.0f + (i ? 0.38f : -0.1f) * grow;
          b.delay = 0.07f + 0.07f * static_cast<float>(i);
          b.vz = 0.4f;
          b.life = 0.7f;
          b.size0 = 1.3f * grow, b.size1 = 1.8f * grow;
          b.a0 = 1.0f, b.a1 = 0.0f;
          b.hold = 0.5f;
          b.strip = kBoomStrip;
          b.rot = r.Range(0, 2 * kPi);
        }
        for (int i = 0; blast && i < 6; ++i) {  // smaller balls of fire thrown out of it
          Particle& q = Add(o);
          q.z = r.Range(0.9f, 1.2f);
          const float th = 2 * kPi * (static_cast<float>(i) + r.Next() * 0.7f) / 6.0f, v = r.Range(2.2f, 3.6f);
          q.vx = std::cos(th) * v, q.vy = std::sin(th) * v, q.vz = r.Range(0.6f, 2.0f);
          q.gz = -2.5f, q.drag = 1.6f;
          q.delay = r.Range(0.02f, 0.10f);
          q.life = r.Range(0.4f, 0.65f);
          q.size0 = r.Range(0.35f, 0.55f) * grow, q.size1 = q.size0 * 1.7f;
          q.a0 = 1.0f, q.a1 = 0.0f;
          q.hold = 0.45f;
          q.strip = kBoomStrip;
          q.rot = r.Range(0, 2 * kPi);
        }
        for (int i = 0; blast && i < 9; ++i) {  // and sparks big enough to follow
          Particle& q = Add(o);
          BodyPoint(r, 0.1f, 0.9f, 1.3f, &q);
          const float th = r.Range(0, 2 * kPi), v = r.Range(3.0f, 5.5f);
          q.vx = std::cos(th) * v, q.vy = std::sin(th) * v, q.vz = r.Range(1.0f, 3.8f);
          q.gz = -8.0f;
          q.floor = true;
          q.life = r.Range(0.6f, 0.95f);
          q.size0 = 0.17f, q.size1 = 0.05f;
          Tint(&q, 1.0f, 0.85f, 0.5f, 1.0f, 0.28f, 0.03f);
          q.cell = kStreak;
          q.mode = 1;
        }
        if (flare) {
          in.acc[0] = 3.2f, in.acc[3] = 4.2f;  // it is there with the hit
          Particle& b = Add(o);
          b.z = 1.0f;
          b.life = 0.28f;
          b.size0 = 0.9f * grow, b.size1 = 1.5f * grow;
          b.a0 = 0.9f, b.a1 = 0.0f;
          Tint(&b, 0.75f, 0.85f, 1.0f, 0.15f, 0.3f, 1.0f);
          b.cell = kBurst;
          b.rot = r.Range(0, 2 * kPi);
        }
        const int ne = Scaled(flare ? 26.0f : 20.0f, P, r);
        for (int i = 0; i < ne; ++i) {  // embers
          Particle& q = Add(o);
          BodyPoint(r, 0.15f, 0.7f, 1.3f, &q);
          float dx, dy, dz;
          Direction(r, kPi * (flare ? 0.12f : 0.42f), &dx, &dy, &dz);
          const float v = flare ? r.Range(2.0f, 5.0f) : r.Range(1.4f, 3.4f) * (blast ? 1.35f : 1.0f);
          q.vx = dx * v, q.vy = dy * v, q.vz = dz * v;
          q.gz = -3.0f;
          q.drag = 0.8f;
          q.life = r.Range(0.6f, 1.3f);
          q.size0 = 0.07f;
          q.size1 = 0.02f;
          Tint(&q, 1.0f, 0.75f, 0.3f, 0.85f, 0.18f, 0.02f);
          if (flare && i % 3 == 0) Tint(&q, 0.6f, 0.8f, 1.0f, 0.12f, 0.3f, 1.0f);
          q.cell = kStreak;
          q.mode = 1;
          if (magic) {
            q.cell = kGlint;
            q.frames = 4;
            q.fps = 14;
            q.mode = 0;
            q.gz = 0.8f;
            q.drag = 2.6f;
            q.size0 = 0.17f;
            q.size1 = 0.03f;
            Tint(&q, 1.0f, 0.88f, 0.5f, 1.0f, 0.45f, 0.08f);
          }
        }
        Particle& g = Add(o);  // the glow on the ground under it
        g.life = 1.1f;
        g.size0 = 1.6f * grow;
        g.size1 = 2.0f * grow;
        g.a0 = 0.4f;
        g.a1 = 0.0f;
        g.mode = 2;
        Tint(&g, 1.0f, 0.45f, 0.12f, 1.0f, 0.3f, 0.06f);
        g.cell = kGlow;
        Warped(&Add(o), WarpKind::Haze, 0, 1.45f, 1.4f, 1.9f * grow, 2.3f * grow, std::min(1.0f, P));
        if (blast || (P >= 1.5f && !flare)) Warped(&Add(o), WarpKind::Shock, 0, 0.9f, 0.4f, 4.0f * grow, 4.0f * grow, 0.8f);
      }
      const int nt = Births(&in.acc[0], 8.0f * P, t0, t1, 0.0f, 0.45f);
      for (int i = 0; i < nt; ++i) {  // standing flames
        Particle& q = Add(o);
        BodyPoint(r, 0.32f, 0.0f, 0.6f, &q);
        q.life = r.Range(0.65f, 0.95f);
        q.size0 = r.Range(1.6f, 2.3f) * grow;
        q.size1 = q.size0 * 1.25f;
        q.a0 = 0.8f, q.a1 = 0.0f;
        q.fade_in = 0.1f;
        q.hold = 0.45f;
        q.strip = magic ? kGlowFlameStrip : r.Next() < 0.5f ? kFlameStrip : kLickStrip;
        q.base = true;
        q.sframe = r.Range(0, 32);
        q.sfps = 26;
        q.rot = r.Range(-0.12f, 0.12f);
        Tint(&q, 1, 1, 1, 1.0f, 0.45f, 0.18f);  // a dying flame cools to red
        if (flare) {  // taller, and it lets go at once
          q.x *= 0.45f, q.y *= 0.45f;
          q.size0 = r.Range(2.2f, 2.9f) * grow, q.size1 = q.size0 * 1.35f;
          q.vz = r.Range(0.5f, 1.1f);
          q.life = r.Range(0.45f, 0.7f);
          q.fade_in = 0.03f;
          q.strip = i % 2 ? kFlameStrip : kLickStrip;
        }
      }
      const int nb = flare ? Births(&in.acc[3], 16.0f * P, t0, t1, 0.0f, 0.5f) : 0;
      for (int i = 0; i < nb; ++i) {  // blue flames at its heart
        Particle& q = Add(o);
        BodyPoint(r, 0.3f, 0.0f, 0.9f, &q);
        q.vz = r.Range(0.3f, 0.8f);
        q.life = r.Range(0.4f, 0.6f);
        q.size0 = r.Range(1.0f, 1.6f) * grow, q.size1 = q.size0 * 1.1f;
        q.a0 = 0.8f, q.a1 = 0.0f;
        q.fade_in = 0.03f, q.hold = 0.4f;
        q.strip = kLickStrip;
        q.base = true, q.mono = true;
        q.sframe = r.Range(0, 32), q.sfps = 30;
        q.rot = r.Range(-0.25f, 0.25f);
        Tint(&q, 0.16f, 0.42f, 1.0f, 0.10f, 0.16f, 0.9f);
      }
      const int nl = Births(&in.acc[1], 14.0f * P, t0, t1, 0.1f, 0.75f);
      for (int i = 0; i < nl; ++i) {  // small ones that let go and rise
        Particle& q = Add(o);
        BodyPoint(r, 0.3f, 0.3f, 1.35f, &q);
        q.vz = r.Range(0.35f, 0.8f);
        q.life = r.Range(0.35f, 0.6f);
        q.size0 = r.Range(0.7f, 1.1f) * grow;
        q.size1 = q.size0 * 0.8f;
        q.a0 = 0.75f, q.a1 = 0.0f;
        q.fade_in = 0.06f;
        q.hold = 0.3f;
        q.strip = magic ? kGlowFlameStrip : kLickStrip;
        q.base = true;
        q.sframe = r.Range(0, 32);
        q.sfps = 30;
        q.rot = r.Range(-0.3f, 0.3f);
        Tint(&q, 1, 1, 1, 1.0f, 0.45f, 0.18f);  // a dying flame cools to red
      }
      const int ns = magic || flare ? 0 : Births(&in.acc[2], 9.0f * P, t0, t1, 0.25f, 0.75f);
      for (int i = 0; i < ns; ++i) {  // soot
        Particle& q = Add(o);
        BodyPoint(r, 0.2f, 1.2f, 1.7f, &q);
        q.vz = r.Range(0.4f, 0.7f);
        q.vx = r.Range(-0.12f, 0.12f);
        q.life = r.Range(0.8f, 1.05f);
        q.size0 = 0.5f;
        q.size1 = 1.35f;
        q.a0 = 0.5f;
        q.a1 = 0.0f;
        q.fade_in = 0.2f;
        Smoke(r, &q, 1.0f);
        Tint(&q, 0.22f, 0.19f, 0.17f, 0.12f, 0.11f, 0.11f);
      }
      break;
    }
    case Fx::Frost:
    case Fx::Rime: {
      // Cold: ice shards burst from the chest and fall, lying on the floor a moment; frost dust swirls round
      // the body, a cold mist rolls out at the feet over a frost ring, a white flash. Magic cold: the
      // same hit in other sprites: broken lumps of ice are thrown out and tumble down instead of shards, over a shock wave, and
      // glints twinkle where the frost dust was. Nothing star or snowflake shaped in either.
      const bool magic = in.fx == Fx::Rime;
      const float P = in.power, grow = PowerSize(P);
      const float ir = 0.8f, ig = 0.92f, ib = 1.0f;  // ice
      const float mr = 0.65f, mg = 0.85f, mb = 1.0f; // mist, ring, flash
      if (!in.fired) {
        in.fired = true;
        const int ns = Scaled(11, P, r);
        for (int i = 0; i < ns; ++i) {
          Particle& q = Add(o);
          BodyPoint(r, 0.12f, 0.9f, 1.3f, &q);
          const float th = r.Range(0, 2 * kPi), v = r.Range(1.4f, 2.8f);
          q.vx = std::cos(th) * v, q.vy = std::sin(th) * v, q.vz = r.Range(0.4f, 1.6f);
          q.gz = -7.0f;
          q.floor = true;
          q.life = r.Range(1.2f, 1.7f);
          q.size0 = 0.2f * grow;
          q.size1 = 0.16f * grow;
          q.a0 = 0.95f;
          q.a1 = 0.0f;
          q.hold = 0.7f;
          Tint(&q, ir, ig, ib, ir, ig, ib);
          q.cell = static_cast<uint8_t>(kIce + static_cast<int>(r.Next() * 4) % 4);
          q.lit = 0.5f;
          q.additive = false;
          q.mode = 4;
          if (magic) {
            q.strip = kChunkStrip;
            q.still = true;
            q.sframe = static_cast<float>(Pick(r, 4));
            q.mode = 0;
            q.size0 = r.Range(0.2f, 0.4f) * grow;
            q.size1 = q.size0 * 0.85f;
            q.gz = -6.0f;

            q.rot = r.Range(0, 2 * kPi);
            q.vrot = r.Range(-6.0f, 6.0f);
            Tint(&q, 1, 1, 1, 1, 1, 1);
          }
        }
        const int nm = Scaled(6, P, r);
        for (int i = 0; i < nm; ++i) {  // mist rolling out at the feet
          Particle& q = Add(o);
          const float th = r.Range(0, 2 * kPi), v = r.Range(1.0f, 1.7f);
          q.x = 0.3f * std::cos(th), q.y = 0.3f * std::sin(th);
          q.z = 0.12f;
          q.vx = std::cos(th) * v, q.vy = std::sin(th) * v;
          q.drag = 1.5f;
          q.life = r.Range(1.2f, 1.6f);
          q.size0 = 0.7f;
          q.size1 = 1.6f;
          q.a0 = 0.2f;
          q.a1 = 0.0f;
          q.fade_in = 0.1f;
          Tint(&q, mr, mg, mb, mr * 0.6f, mg * 0.6f, mb * 0.7f);
          q.additive = false;
          Smoke(r, &q, 0.5f);
        }
        Warped(&Add(o), WarpKind::Frost, 0, 1.0f, 1.15f, 2.1f * grow, 2.3f * grow, std::min(1.0f, 0.2f + 0.8f * P));
        if (magic) Warped(&Add(o), WarpKind::Shock, 0, 0.9f, 0.4f, 3.0f * grow, 3.0f * grow, std::min(1.0f, 0.3f + 0.5f * P));
        Particle& ring = Add(o);
        ring.life = 0.8f;
        ring.size0 = 0.6f * grow;
        ring.size1 = 1.7f * grow;
        ring.a0 = 0.75f;
        ring.a1 = 0.0f;
        Tint(&ring, mr, mg, mb, mr, mg, mb);
        ring.cell = kRing;
        ring.frames = 4;
        ring.fps = 6;
        ring.mode = 2;
        Particle& g = Add(o);
        g.z = 1.1f;
        g.life = 0.28f;
        g.size0 = 1.0f * grow;
        g.size1 = 1.25f * grow;
        g.a0 = 0.85f;
        g.a1 = 0.0f;
        g.hold = 0.3f;
        Tint(&g, mr, mg, mb, mr, mg, mb);
        g.cell = kBurst;
        g.rot = r.Range(0, 2 * kPi);
      }
      const int nf = Births(&in.acc[0], 26.0f * P, t0, t1, 0.0f, 0.6f);
      for (int i = 0; i < nf; ++i) {  // frost dust
        Particle& q = Add(o);
        BodyPoint(r, 0.42f, 0.3f, 1.8f, &q);
        q.vz = r.Range(-0.3f, 0.05f);
        q.spin = r.Next() < 0.5f ? 1.5f : -1.5f;
        q.life = r.Range(0.6f, 0.9f);
        q.size0 = 0.12f;
        q.size1 = 0.04f;
        q.vrot = r.Range(-2.0f, 2.0f);
        Tint(&q, 0.85f, 0.95f, 1.0f, mr, mg, mb);
        q.cell = kDust;
        q.size0 = 0.2f;
        q.size1 = 0.1f;
        if (magic) {
          q.cell = kGlint;
          q.frames = 4;
          q.fps = 12;
          q.size0 = 0.2f;
        }
      }
      break;
    }
    case Fx::Shock: {
      // Electricity: arcs (WarpKind::Arc) crawl over the body in short flickers, sparks spray out and die on the floor,
      // a blue-white flash and a crackle ring at the feet.
      const float P = in.power, grow = PowerSize(P);
      const int nb = Births(&in.acc[0], 30.0f * P, t0, t1, 0.0f, 0.42f);
      for (int i = 0; i < nb; ++i) {  // arcs over the body; every fourth strikes the floor beside it
        Particle& q = Add(o);
        BodyPoint(r, 0.26f, 0.5f, 1.65f, &q);
        Particle e;
        const bool down = r.Next() < 0.25f;
        BodyPoint(r, down ? 0.95f : 0.34f, down ? 0.0f : 0.2f, down ? 0.02f : 1.6f, &e);
        q.tx = e.x, q.ty = e.y, q.tz = e.z;
        q.warp = WarpKind::Arc;
        q.life = r.Range(0.07f, 0.15f);
        q.size0 = q.size1 = r.Range(0.34f, 0.5f) * grow;
        q.a0 = 1.0f;
        q.a1 = 0.4f;
      }
      if (!in.fired) {
        in.fired = true;
        const int ns = Scaled(16, P, r);
        for (int i = 0; i < ns; ++i) {
          Particle& q = Add(o);
          BodyPoint(r, 0.15f, 0.6f, 1.4f, &q);
          float dx, dy, dz;
          Direction(r, kPi, &dx, &dy, &dz);
          const float v = r.Range(2.0f, 4.0f);
          q.vx = dx * v, q.vy = dy * v, q.vz = std::fabs(dz) * v;
          q.gz = -6.0f;
          q.floor = true;
          q.life = r.Range(0.35f, 0.65f);
          q.size0 = 0.12f;
          q.size1 = 0.05f;
          Tint(&q, 1.0f, 1.0f, 1.0f, 0.45f, 0.6f, 1.0f);
          q.cell = kStreak;
          q.mode = 1;
        }
        Particle& g = Add(o);
        g.z = 1.0f;
        g.life = 0.22f;
        g.size0 = 1.6f * grow;
        g.size1 = 1.9f * grow;
        g.a0 = 0.75f;
        g.a1 = 0.0f;
        Tint(&g, 0.6f, 0.75f, 1.0f, 0.6f, 0.75f, 1.0f);
        g.cell = kGlow;
        Particle& ring = Add(o);
        ring.life = 0.32f;
        ring.size0 = 0.5f * grow;
        ring.size1 = 1.3f * grow;
        ring.a0 = 0.8f;
        ring.a1 = 0.0f;
        Tint(&ring, 0.6f, 0.75f, 1.0f, 0.6f, 0.75f, 1.0f);
        ring.cell = kRing;
        ring.frames = 4;
        ring.fps = 12;
        ring.mode = 2;
      }
      break;
    }
    case Fx::Corrode: {
      // Acid: it hits the chest, sticks there and runs down the body in threads. Each thread ends in a heavy
      // drop that lets go, falls and makes a small fuming puddle. Nothing of it rises over the head.
      const float P = in.power, grow = PowerSize(P);
      if (!in.fired) {
        in.fired = true;
        for (int i = 0; i < 2; ++i) {  // the patch on the chest, sagging as it eats
          Particle& q = Add(o);
          q.x = r.Range(-0.13f, 0.13f), q.y = -0.12f, q.z = r.Range(1.25f, 1.42f);
          q.vz = -0.05f;
          q.life = r.Range(1.4f, 1.8f);
          q.size0 = r.Range(0.2f, 0.27f) * grow;
          q.size1 = q.size0 * 1.15f;
          q.a0 = 0.95f, q.a1 = 0.0f;
          q.hold = 0.6f;
          q.strip = kSplatStrip;
          q.still = true;
          q.sframe = static_cast<float>(Pick(r, 4));
          q.rot = r.Range(0, 2 * kPi);
          MakeLiquid(&q, kAcidTint);
        }
        const int nd = Scaled(6, P, r);
        for (int i = 0; i < nd; ++i) {  // the splash: a few drops knocked off, low and short
          Particle& q = Add(o);
          q.x = r.Range(-0.12f, 0.12f), q.y = -0.12f, q.z = r.Range(1.2f, 1.4f);
          const float th = r.Range(0, 2 * kPi), v = r.Range(0.4f, 1.1f);
          q.vx = std::cos(th) * v, q.vy = -std::fabs(std::sin(th)) * v, q.vz = r.Range(0.0f, 0.7f);  // toward the viewer
          q.gz = -7.5f;
          q.floor = true;
          q.life = 3.0f;
          q.size0 = q.size1 = r.Range(0.05f, 0.075f) * grow;
          q.a0 = q.a1 = 0.95f;
          q.cell = static_cast<uint8_t>(kDrop + Pick(r, 2));
          q.mode = 4;
          MakeLiquid(&q, kAcidTint);
          Tint(&q, kAcidTint.dr, kAcidTint.dg, kAcidTint.db, kAcidTint.dr, kAcidTint.dg, kAcidTint.db);
        }
      }
      const int nr = Births(&in.acc[0], 11.0f * P, t0, t1, 0.0f, 0.6f);
      for (int i = 0; i < nr; ++i) Run(r, &Add(o), kAcidTint, grow);
      const int nf = Births(&in.acc[1], 8.0f * P, t0, t1, 0.1f, 0.65f);
      for (int i = 0; i < nf; ++i) {  // thin fumes off the chest
        Particle& q = Add(o);
        BodyPoint(r, 0.16f, 0.8f, 1.1f, &q);
        q.vz = r.Range(0.12f, 0.25f);
        q.life = r.Range(0.7f, 1.0f);
        q.size0 = 0.2f;
        q.size1 = 0.5f;
        q.a0 = 0.28f;
        q.a1 = 0.0f;
        q.fade_in = 0.2f;
        Smoke(r, &q, 0.7f);
        Tint(&q, 0.75f, 0.85f, 0.4f, 0.5f, 0.55f, 0.3f);
      }
      break;
    }
    case Fx::Toxin: {
      // Poison: a sickly green cloud wells out of the body (dark, normal blend), motes and a few bubbles
      // drift up through it.
      const float P = in.power, grow = PowerSize(P);
      const int nc = Births(&in.acc[0], 15.0f * P, t0, t1, 0.0f, 0.8f);
      for (int i = 0; i < nc; ++i) {
        Particle& q = Add(o);
        BodyPoint(r, 0.28f, 0.5f, 1.6f, &q);
        q.vx = q.x * 0.5f, q.vy = q.y * 0.5f, q.vz = r.Range(0.1f, 0.3f);
        q.life = r.Range(0.9f, 1.15f);
        q.size0 = 0.5f * grow;
        q.size1 = 1.5f * grow;
        q.a0 = std::min(0.55f, 0.25f + 0.2f * P);
        q.a1 = 0.0f;
        q.fade_in = 0.2f;
        Tint(&q, 0.48f, 0.68f, 0.2f, 0.28f, 0.4f, 0.13f);
        q.additive = false;
        Smoke(r, &q, 0.7f);
      }
      const int nm = Births(&in.acc[1], 16.0f * P, t0, t1, 0.0f, 0.8f);
      for (int i = 0; i < nm; ++i) {
        Particle& q = Add(o);
        BodyPoint(r, 0.3f, 0.4f, 1.6f, &q);
        q.vz = r.Range(0.2f, 0.45f);
        q.life = r.Range(0.7f, 1.0f);
        const bool bub = r.Next() < 0.3f;
        q.size0 = bub ? 0.05f : 0.1f;
        q.size1 = bub ? 0.12f : 0.03f;
        Tint(&q, 0.55f, 0.95f, 0.25f, 0.2f, 0.5f, 0.05f);
        q.cell = bub ? static_cast<uint8_t>(kBubble) : static_cast<uint8_t>(kGlint);
        q.frames = bub ? 1 : 4;
        q.fps = 10;
      }
      break;
    }
    case Fx::Daze: {
      // Stunning (non-lethal) damage: violet glints pop round the head and a small burst.
      if (in.fired) break;
      in.fired = true;
      const int n = Scaled(8, in.power, r);
      for (int i = 0; i < n; ++i) {
        Particle& q = Add(o);
        const float th = r.Range(0, 2 * kPi);
        q.x = 0.35f * std::cos(th);
        q.y = 0.35f * std::sin(th);
        q.z = h + r.Range(-0.1f, 0.2f);
        q.delay = r.Range(0.0f, 0.25f);
        q.life = 0.45f;
        q.size0 = 0.0f;
        q.size1 = 0.5f;
        Tint(&q, 0.75f, 0.55f, 1.0f, 0.0f, 0.0f, 0.0f);
        q.cell = kGlint;
        q.frames = 4;
        q.fps = 12;
      }
      Particle& g = Add(o);
      g.z = h;
      g.life = 0.3f;
      g.size0 = 0.6f;
      g.size1 = 0.8f;
      g.a0 = 0.7f;
      g.a1 = 0.0f;
      Tint(&g, 0.65f, 0.45f, 1.0f, 0.65f, 0.45f, 1.0f);
      g.cell = kBurst;
      g.rot = r.Range(0, 2 * kPi);
      break;
    }
    default:
      break;
  }
}

void System::Update(float dt) {
  if (dt < 0) dt = 0;
  // emitters
  for (Instance& in : inst) {
    const float t0 = in.t, t1 = in.t + dt;
    ttl_ = IsLoop(in.fx) ? 1e9f : kShowTime - t0;
    if (!in.stopping) {
      if (IsLoop(in.fx)) {
        Emit(in, t0, t1);
      } else if (t0 < FxLength(in.fx)) {
        Emit(in, t0, std::min(t1, FxLength(in.fx)));
      }
    }
    in.t = t1;
    if (!IsLoop(in.fx) && in.t >= FxLength(in.fx)) in.stopping = true;
  }
  // a stopped loop and a finished impact go; the particles they made live on by themselves
  inst.erase(std::remove_if(inst.begin(), inst.end(), [](const Instance& i) { return i.stopping; }), inst.end());
  // particles
  std::vector<Particle> born;
  for (Particle& q : p) {
    q.ttl -= dt;
    if (q.delay > 0) {
      q.delay -= dt;
      continue;
    }
    q.age += dt;
    if (q.drag > 0) {
      const float k = std::max(0.0f, 1 - q.drag * dt);
      q.vx *= k, q.vy *= k, q.vz *= k;
    }
    if (q.grav > 0) {  // p2p gravity toward a turning target
      const float ang = q.tphase + q.tspin * q.age, c = std::cos(ang), s = std::sin(ang);
      const float gx = q.tx * c - q.ty * s - q.x, gy = q.tx * s + q.ty * c - q.y, gz = q.tz - q.z;
      const float len = std::sqrt(gx * gx + gy * gy + gz * gz) + 1e-6f;
      q.vx += q.grav * gx / len * dt, q.vy += q.grav * gy / len * dt, q.vz += q.grav * gz / len * dt;
    }
    q.vz += q.gz * dt;
    q.x += q.vx * dt, q.y += q.vy * dt, q.z += q.vz * dt;
    if (q.ring >= 0) SwirlPoint(q.ring, q.ring_t0 + q.age, q.ring_off, &q.x, &q.y, &q.z);
    if (q.floor && q.z < 0) {  // lands: lies where it hit, turned as it flew, slides a little
      if (q.mode == 4 || q.mode == 1) {
        const float sx = q.vx, sy = -(q.vz * kCosE + q.vy * kSinE);
        q.rot = std::atan2(sx, -sy);
        if (q.mode == 1) q.life = std::min(q.life, q.age + 0.15f);  // a spark dies on the floor
        q.mode = 0;
      }
      q.z = 0;
      q.vz = 0;
      q.gz = 0;
      q.vx *= 0.3f, q.vy *= 0.3f;
      q.drag = 6.0f;
      if (q.acid) {  // a small puddle that fumes a moment
        q.acid = false;
        q.strip = kSplatStrip;
        q.still = true;
        q.sframe = static_cast<float>(Pick(rng, 4));
        q.mode = 2;
        q.vx = q.vy = 0;
        q.rot = 0;
        q.age = 0;
        q.life = rng.Range(1.0f, 1.5f);
        q.size0 = q.size0 * 4.0f;
        q.size1 = q.size0 * 1.35f;
        q.a0 = 0.9f, q.a1 = 0.0f;
        q.hold = 0.5f;
        const Liquid& c = q.r0 < 0.5f ? kVenomTint : kAcidTint;
        Tint(&q, c.r, c.g, c.b, c.r, c.g, c.b);
        if (rng.Next() < 0.4f) {
          Particle f;
          f.owner = q.owner;
          f.ttl = q.ttl;
          f.x = q.x, f.y = q.y, f.z = 0.05f;
          f.vz = rng.Range(0.1f, 0.22f);
          f.life = rng.Range(0.6f, 0.9f);
          f.size0 = 0.12f, f.size1 = 0.4f;
          f.a0 = 0.25f, f.a1 = 0.0f;
          f.fade_in = 0.15f;
          Smoke(rng, &f, 0.7f);
          Tint(&f, 0.75f, 0.85f, 0.4f, 0.5f, 0.55f, 0.3f);
          born.push_back(f);
        }
      }
    }
    if (q.mode == 6 && q.acid && q.age >= q.life) {  // the thread breaks: its bead falls
      Particle d;
      d.owner = q.owner;
      d.ttl = q.ttl;
      d.x = q.x, d.y = q.y, d.z = std::max(0.02f, q.z);
      d.vz = q.vz;
      d.gz = -7.5f;
      d.floor = d.acid = true;
      d.life = 3.0f;
      d.size0 = d.size1 = q.size0 * 0.32f;
      d.a0 = d.a1 = 0.95f;
      d.additive = false;
      d.lit = q.lit;
      const Liquid& c = q.r0 < 1.0f ? kVenomTint : kAcidTint;
      Tint(&d, c.dr, c.dg, c.db, c.dr, c.dg, c.db);
      d.cell = kDrop;
      d.mode = 4;
      born.push_back(d);
    }
    q.rot += q.vrot * dt;
    if (q.trail > 0 && q.age < q.life && q.age < (q.trail_until > 0 ? q.trail_until : q.life)) {
      q.trail_acc += q.trail * dt;
      while (q.trail_acc >= 1) {
        q.trail_acc -= 1;
        Particle f;
        f.owner = q.owner;
        f.x = q.x + rng.Range(-0.04f, 0.04f);
        f.y = q.y + rng.Range(-0.04f, 0.04f);
        f.z = q.z - 0.02f;
        f.vz = 0.2f + rng.Range(0, 0.1f);
        f.life = 1.0f;
        f.size0 = 0.16f;  // x kSmallBoost: the skull (0.4 m drawn) stays visible inside its flame
        f.size1 = 0.28f;
        const float fade = q.a0 * (1 - Clamp01((q.age / q.life - q.hold) / (1 - q.hold)));
        f.a0 = 0.85f * fade;
        f.a1 = 0.0f;
        f.cell = kFire;
        f.frames = 8;
        f.fps = 15;
        f.frame0 = static_cast<uint8_t>(rng.Next() * 8) % 8;
        born.push_back(f);
      }
    }
  }
  p.erase(std::remove_if(p.begin(), p.end(), [](const Particle& q) { return q.age >= q.life || q.ttl <= 0; }), p.end());
  for (const Particle& f : born) {
    if (p.size() >= max_particles) break;
    p.push_back(f);
  }
}

void System::Draw(int32_t owner, const Anchor& a, std::vector<Quad>* out, std::vector<Warp>* warps) const {
  const float ppm = PxPerMetre(a.head_px) * scale;
  const size_t first = out->size();
  for (const Particle& q : p) {
    if (q.owner != owner || q.delay > 0) continue;
    const float f = Clamp01(q.age / q.life);
    float alpha = q.a0;
    if (f > q.hold) alpha = Lerp(q.a0, q.a1, Clamp01((f - q.hold) / std::max(1e-3f, 1 - q.hold)));
    if (q.fade_in > 0) alpha *= Clamp01(q.age / q.fade_in);
    alpha *= Clamp01(q.ttl / kShowFade);
    float x = q.x, y = q.y;
    const float z = q.z;
    if (q.spin != 0) {
      const float ang = q.spin * q.age, c = std::cos(ang), s = std::sin(ang);
      x = q.x * c - q.y * s;
      y = q.x * s + q.y * c;
    }
    if (q.warp != WarpKind::None) {
      if (!warps || alpha <= 0.004f) continue;
      Warp w;
      w.kind = q.warp;
      w.x = a.x + x * ppm;
      w.y = a.y - (z * kCosE + y * kSinE) * ppm;
      w.w = w.h = Lerp(q.size0, q.size1, f) * ppm;
      if (q.warp == WarpKind::Shock) w.h *= 0.8f;
      if (q.warp == WarpKind::Arc) {
        w.x2 = a.x + q.tx * ppm;
        w.y2 = a.y - (q.tz * kCosE + q.ty * kSinE) * ppm;
      }
      w.a = Clamp01(alpha);
      w.f = f;
      w.age = q.age;
      w.seed = std::fmod(std::fabs(q.tx * 37.0f + q.ty * 91.0f + q.x * 53.0f) + static_cast<float>(owner % 97), 64.0f);
      warps->push_back(w);
      continue;
    }
    if (q.strip != kNoStrip) {
      const StripDef& s = kStrips[q.strip];
      Quad d{};
      d.h = Lerp(q.size0, q.size1, f) * ppm;
      d.w = d.h * static_cast<float>(s.w) / static_cast<float>(s.h);
      d.rot = q.rot;
      d.x = a.x + x * ppm;
      d.y = a.y - (z * kCosE + y * kSinE) * ppm;
      if (q.haunt) {  // slams in from twice its size, then bobs and sways
        const float k = 1 + std::exp(-q.age * 9.0f);
        d.w *= k, d.h *= k;
        d.x += 0.05f * ppm * std::sin(q.age * 1.7f);
        d.y += 0.06f * ppm * std::sin(q.age * 2.6f);
        d.rot = 0.09f * std::sin(q.age * 1.7f);
      }
      if (q.mode == 2) d.h *= kSinE;
      if (q.mode == 6) {  // a thread from top_z down to z, its width kept
        d.w = Lerp(q.size0, q.size1, f) * ppm;
        d.h = std::max(d.w * 1.1f, (q.top_z - z) * kCosE * ppm + d.w);
        d.y = a.y - (q.top_z * kCosE + y * kSinE) * ppm + d.h * 0.5f;
      } else if (q.base) {  // stands on its point, leaning about it
        d.x += std::sin(q.rot) * d.h * 0.5f;
        d.y -= std::cos(q.rot) * d.h * 0.5f;
      }
      if (alpha <= 0.004f || d.w < 0.5f) continue;
      d.strip = q.strip;
      if (q.haunt) {  // frames 4..8: the jaw opens and shuts; 9..19: it tears apart
        const float left = q.life - q.age;
        d.frame = left < kHauntEnd ? 9.0f + 10.0f * Clamp01(1 - left / kHauntEnd) : 6.0f - 2.0f * std::cos(q.age * 3.6f);
      } else if (q.dread && q.strip == kSkullStrip) {  // the same scream; whole frames: two blended ones let the fire through
        d.frame = std::round(6.0f - 2.0f * std::cos(q.age * 4.4f));
      } else if (q.still) d.frame = q.sframe;
      else if (q.sfps > 0) d.frame = std::fmod(q.sframe + q.age * q.sfps, static_cast<float>(s.n));
      else d.frame = f * static_cast<float>(s.n - 1);
      d.mono = q.mono;
      d.lit = q.lit;
      d.r = Lerp(q.r0, q.r1, f), d.g = Lerp(q.g0, q.g1, f), d.b = Lerp(q.b0, q.b1, f);
      d.a = Clamp01(alpha);
      d.additive = false;
      d.layer = q.strip == kSmokeStrip || q.mode == 2 ? 0 : (q.strip == kSplatStrip || q.strip == kDripStrip || q.strip == kSkullStrip ||
                                                        q.strip == kChunkStrip) ? 3 : 1;
      out->push_back(d);
      if (q.strip == kSkullStrip) {  // eyes burning in the sockets (of the cell: 17 % left and 4 % right of its middle, 6 % up)
        const float flick = 0.8f + 0.2f * std::sin(q.age * 23.0f);
        const float gone = q.haunt ? Clamp01((q.life - q.age) / (0.5f * kHauntEnd) - 1) : 1.0f;
        const float c = std::cos(d.rot), s2 = std::sin(d.rot);
        for (float ex : {-0.17f, 0.04f}) {
          Quad e{};
          const float ox = ex * d.w, oy = -0.06f * d.h;
          e.x = d.x + ox * c - oy * s2, e.y = d.y + ox * s2 + oy * c;
          e.w = e.h = 0.17f * d.h;
          e.cell = kGlow;
          if (q.haunt) e.r = 0.85f, e.g = 0.5f, e.b = 1.0f;
          else e.r = 1.0f, e.g = 0.42f, e.b = 0.08f;
          e.a = d.a * flick * gone;
          e.additive = true;
          e.layer = 3;
          if (e.a > 0.004f) out->push_back(e);
        }
      }
      continue;
    }
    // PST's sprites are small next to NWN's models: small particles (stars, skulls, sparks, flames, smoke)
    // draw kSmallBoost times their NWN size so they read; positions, glows and mantle panes keep theirs.
    const bool big = q.cell == kBurst || q.cell == kGlow || q.cell == kShard;
    float w = Lerp(q.size0, q.size1, f) * ppm * (big ? 1.0f : kSmallBoost), hh = w;
    float rot = q.rot;
    if (q.mode == 3) {  // mantle pane on the cylinder
      const float rad = Lerp(q.rad0, q.rad1, Clamp01(q.age / q.close_t));
      x = rad * std::cos(q.theta);
      y = rad * std::sin(q.theta);
      const float face = std::fabs(std::sin(q.theta));
      w *= 0.25f + 0.75f * face;
      hh *= 0.9f;
      if (y > 0) alpha *= 0.45f;  // behind the creature: dimmer
    } else if (q.mode == 1) {  // streak along its screen velocity
      const float sx = q.vx, sy = -(q.vz * kCosE + q.vy * kSinE);
      rot = std::atan2(sx, -sy);
      hh = w * 1.4f;
      w *= 0.45f;
    } else if (q.mode == 4) {  // turned along its screen velocity, its own aspect a little stretched
      const float sx = q.vx, sy = -(q.vz * kCosE + q.vy * kSinE);
      rot = std::atan2(sx, -sy);
      hh = w * 1.25f;
    } else if (q.mode == 2) {
      hh *= kSinE;
    } else if (q.mode == 7) {  // a dash of a line, lying along q.rot
      hh = w * 2.2f;
      w *= 0.4f;
    } else if (q.mode == 8) {  // a star's pair of points, lying along q.rot: shorter and fuller than a dash
      hh = w * 1.6f;
      w *= 0.8f;
    }
    if (q.dim_back && y > 0) alpha *= 1 - 0.45f * Clamp01(y / kSwirlR);  // the far side of the knot, behind the head
    if (alpha <= 0.004f || w < 0.5f) continue;
    Quad d{};
    d.x = a.x + x * ppm;
    d.y = a.y - (z * kCosE + y * kSinE) * ppm;
    d.w = w;
    d.h = hh;
    d.rot = rot;
    uint8_t fr = q.frame0;
    if (q.fps > 0 && q.frames > 1) fr = static_cast<uint8_t>((q.frame0 + static_cast<int>(q.age * q.fps)) % q.frames);
    d.cell = static_cast<uint8_t>(q.cell + fr);
    d.r = Lerp(q.r0, q.r1, f);
    d.g = Lerp(q.g0, q.g1, f);
    d.b = Lerp(q.b0, q.b1, f);
    d.a = Clamp01(alpha);
    d.additive = q.additive;
    d.lit = q.lit;
    d.layer = q.mode == 2 ? 0 : q.additive ? 2 : 3;
    out->push_back(d);
  }
  std::stable_sort(out->begin() + static_cast<std::ptrdiff_t>(first), out->end(),
                   [](const Quad& m, const Quad& n) { return m.layer < n.layer; });
}

// --- watcher -----------------------------------------------------------------------------------------
namespace {
struct Rule {
  uint32_t bit;
  Fx impact;  // Count = none
  Fx loop;    // Count = none
};
constexpr int kRuleCount = 6;
const Rule kRules[kRuleCount] = {{kStatePanic, Fx::Count, Fx::Fear},
                                 {kStateStunned, Fx::Stun, Fx::StunLoop},
                                 {kStateBlind, Fx::Blind, Fx::Count},
                                 {kStatePoisoned, Fx::Acid, Fx::Count},
                                 {kStateSilenced, Fx::Sonic, Fx::Count},
                                 {kStateConfused, Fx::Count, Fx::Confuse}};
bool RuleOn(int i, const Toggles& on) {
  switch (i) {
    case 0: return on.fear;
    case 1: return on.stun;
    case 2: return on.blind;
    case 3: return on.poison;
    case 4: return on.silence;
    default: return on.confusion;
  }
}
}  // namespace

// The loop rule `r` holds now; *other = the one it holds when the player prefers the other look (Count = none).
static Fx LoopOf(const Rule& r, const Toggles& on, Fx* other) {
  *other = Fx::Count;
  if (r.loop != Fx::Fear) return r.loop;
  *other = on.fear_old ? Fx::Fear : Fx::FearOld;
  return on.fear_old ? Fx::FearOld : Fx::Fear;
}

uint32_t Watcher::Bits(int32_t id) const {
  const auto it = s_.find(id);
  return it == s_.end() ? 0 : it->second.bits;
}

void Watcher::Step(int32_t id, uint32_t state, double now, System* sys) {
  if (state & kStateDead) state = 0;
  S& s = s_[id];
  for (int i = 0; i < kRuleCount; ++i) {
    const Rule& r = kRules[i];
    const bool was = (s.bits & r.bit) != 0, is = (state & r.bit) != 0 && RuleOn(i, on);
    Fx other;
    const Fx loop = LoopOf(r, on, &other);
    if (is && !was) {
      if (r.impact != Fx::Count) sys->Start(r.impact, id);
      if (loop != Fx::Count) sys->Start(loop, id);
      s.last[i] = now;
    } else if (is && r.loop == Fx::Count && repeat > 0 && now - s.last[i] >= repeat) {
      sys->Start(r.impact, id);
      s.last[i] = now;
    } else if (!is && was && r.loop != Fx::Count) {
      sys->Stop(loop, id);
      if (other != Fx::Count) sys->Stop(other, id);
    } else if (is && other != Fx::Count && sys->Active(other, id)) {  // the look was switched while it lasts
      sys->Stop(other, id);
      sys->Start(loop, id);
    }
    if (is) s.bits |= r.bit;
    else s.bits &= ~r.bit;
  }
}

int Watcher::Keep(const std::set<int32_t>& present, System* sys) {
  std::set<int32_t> gone;
  for (const auto& [id, st] : s_)
    if (!present.count(id)) gone.insert(id);
  for (const Instance& in : sys->inst)
    if (!present.count(in.owner)) gone.insert(in.owner);
  for (const Particle& q : sys->p)
    if (!present.count(q.owner)) gone.insert(q.owner);
  for (int32_t id : gone) {
    s_.erase(id);
    sys->Forget(id);
  }
  return static_cast<int>(gone.size());
}

float PulseAt(double t) {
  return 0.625f + 0.375f * static_cast<float>(std::cos(2 * 3.14159265358979 * t / kPulseSeconds));
}

// --- damage hits ---------------------------------------------------------------------------------------
int DamageFx(uint32_t bits, Fx out[8]) {
  static const struct {
    uint32_t bit;
    Fx fx;
  } kMap[] = {{0x200, Fx::Spectral}, {0x400, Fx::Rime},  {0x8, Fx::Burn},   {0x2, Fx::Frost},
              {0x4, Fx::Shock},      {0x1, Fx::Corrode}, {0x20, Fx::Toxin}, {0x800, Fx::Daze}};
  int n = 0;
  for (const auto& m : kMap)
    if (bits & m.bit) {
      if (m.fx == Fx::Burn && (bits & 0x200)) continue;   // magic fire draws its own flame
      if (m.fx == Fx::Frost && (bits & 0x400)) continue;  // magic cold its own ice
      out[n++] = m.fx;
    }
  return n;
}

bool IsDamageFx(Fx f) { return f >= Fx::Burn && f < Fx::Count; }

float DamagePower(int amount) {
  const float n = static_cast<float>(std::max(1, amount));
  if (n <= 5) return Lerp(0.35f, 0.5f, (n - 1) / 4);
  if (n <= 10) return Lerp(0.5f, 1.0f, (n - 5) / 5);
  return Lerp(1.0f, 2.0f, Clamp01((n - 10) / 10));
}

bool DamageLight(Fx f, HitLight* out) {
  switch (f) {
    case Fx::Burn: *out = {1.0f, 0.52f, 0.18f, 210, 45, 0.05f, 1.2f, 1}; return true;
    case Fx::Blast: *out = {1.0f, 0.52f, 0.18f, 260, 45, 0.03f, 1.2f, 1}; return true;
    case Fx::Flare: *out = {0.85f, 0.55f, 0.45f, 190, 55, 0.04f, 0.9f, 1}; return true;
    case Fx::Spectral: *out = {1.0f, 0.6f, 0.24f, 230, 45, 0.05f, 1.2f, 1}; return true;
    case Fx::Frost: *out = {0.55f, 0.78f, 1.0f, 170, 40, 0.03f, 0.55f, 0}; return true;
    case Fx::Rime: *out = {0.55f, 0.78f, 1.0f, 190, 40, 0.03f, 0.9f, 0}; return true;
    case Fx::Shock: *out = {0.65f, 0.78f, 1.0f, 220, 50, 0.01f, 0.4f, 2}; return true;
    case Fx::Corrode: *out = {0.5f, 0.9f, 0.12f, 120, 35, 0.05f, 0.5f, 0}; return true;
    case Fx::Toxin: *out = {0.3f, 0.6f, 0.15f, 90, 35, 0.15f, 0.6f, 0}; return true;
    case Fx::Daze: *out = {0.6f, 0.42f, 1.0f, 90, 60, 0.03f, 0.3f, 0}; return true;
    default: return false;
  }
}

int HitThrottle::Hit(int32_t owner, uint32_t bits, int amount, double now, System* sys, Fx started[8]) {
  Fx fx[8];
  const int n = DamageFx(bits, fx);
  int k = 0;
  for (int i = 0; i < n; ++i) {
    const auto key = std::make_pair(owner, static_cast<int>(fx[i]));
    const auto it = last_.find(key);
    Instance* run = nullptr;
    if (it != last_.end() && now - it->second < gap)
      for (Instance& in : sys->inst)
        if (in.owner == owner && in.fx == fx[i] && !in.stopping) run = &in;
    last_[key] = now;
    if (run) {
      run->amount += amount;
      const float power = DamagePower(run->amount);
      if (power >= run->burst + 0.4f) {  // a much heavier hit than the one shown: its burst again, at this size
        run->t = 0;
        run->fired = false;
        run->burst = power;
        started[k++] = fx[i];
      }
      run->power = power;
      continue;
    }
    sys->Start(fx[i], owner, DamagePower(amount));
    sys->inst.back().amount = amount;
    sys->inst.back().burst = sys->inst.back().power;
    started[k++] = fx[i];
  }
  return k;
}

void HitThrottle::Forget(int32_t owner) {
  for (auto it = last_.lower_bound({owner, -1}); it != last_.end() && it->first.first == owner;) it = last_.erase(it);
}

// --- spell distortion ----------------------------------------------------------------------------------
std::vector<SpellWarpRow> ParseSpellWarps(const std::string& text) {
  std::vector<SpellWarpRow> out;
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream f(line);
    std::string pat, kind;
    float size = 0, strength = 0;
    if (!(f >> pat >> kind >> size >> strength) || size <= 0 || strength <= 0) continue;
    SpellWarpRow r{pat, WarpKind::None, size / 100.0f, Clamp01(strength / 100.0f)};
    if (kind == "haze") r.kind = WarpKind::Haze;
    else if (kind == "shock") r.kind = WarpKind::Shock;
    else if (kind == "frost") r.kind = WarpKind::Frost;
    else continue;
    out.push_back(r);
  }
  return out;
}

namespace {
bool Matches(const std::string& pat, const std::string& name) {
  if (pat.size() != name.size()) return false;
  for (size_t i = 0; i < pat.size(); ++i)
    if (pat[i] != '?' && pat[i] != name[i]) return false;
  return true;
}
constexpr double kShockLife = 0.55, kShockGone = 0.5;
}  // namespace

void SpellWarps::Step(const std::vector<SpellDraw>& draws, double now, std::vector<Warp>* out) {
  for (const SpellDraw& d : draws)
    for (const SpellWarpRow& r : rows) {
      if (!Matches(r.pattern, d.resref)) continue;
      if (r.kind == WarpKind::Shock) {
        Live* l = nullptr;
        for (Live& k : live_)
          if (k.resref == d.resref && std::fabs(k.x - d.x) <= 96 && std::fabs(k.y - d.y) <= 96) l = &k;
        if (!l) {
          live_.push_back({d.resref, d.x, d.y, 0, r.strength, now, now});
          l = &live_.back();
          ++shocks;
        }
        l->seen = now;
        l->size = std::max(l->size, std::max(d.w, d.h) * r.size);  // an explosion's first frames are small
        continue;
      }
      Warp w{r.kind, d.x, d.y, d.w * r.size, d.h * r.size};
      if (r.kind == WarpKind::Haze) w.y -= w.h * 0.18f;  // hot air rises
      w.a = r.strength;
      w.age = static_cast<float>(std::fmod(now, 512.0));
      w.seed = static_cast<float>(d.resref.back() % 61);
      out->push_back(w);
    }
  live_.erase(std::remove_if(live_.begin(), live_.end(),
                             [&](const Live& l) { return now - l.seen > kShockGone && now - l.born > kShockLife; }),
              live_.end());
  for (const Live& l : live_) {
    const float f = static_cast<float>((now - l.born) / kShockLife);
    if (f >= 1.0f) continue;
    Warp w{WarpKind::Shock, l.x, l.y, l.size, l.size * 0.8f};
    w.a = l.strength;
    w.f = f;
    out->push_back(w);
  }
}

// --- glows -------------------------------------------------------------------------------------------
bool ReplacedStateOpcode(int op, const Toggles& on) {
  switch (op) {
    case 24: return on.fear;     // horror (panic)
    case 45: return on.stun;     // stun
    case 74: return on.blind;    // blindness
    case 25: return on.poison;   // poison
    case 38: return on.silence;  // silence
    case 128: return on.confusion;  // confusion: its pulsing colour glow ends at once
    default: return false;
  }
}

CutPlan GlowCutter::Plan(int32_t id, const std::vector<EffectInfo>& effs, double now) {
  CutPlan plan;
  std::set<std::string> replaced, blinding;
  for (const EffectInfo& e : effs) {
    if (e.parent.empty()) continue;
    if (ReplacedStateOpcode(e.opcode, on)) replaced.insert(e.parent);
    if (e.opcode == 74 && on.blind) blinding.insert(e.parent);
  }
  std::set<uint64_t> seen;
  for (const EffectInfo& e : effs) {
    if (e.opcode == 369 && (e.type == 6 || e.type == 7 || e.type == 8) && blinding.count(e.parent) &&
        e.res != kBlankBam) {
      plan.blank.push_back(e.key);
      continue;
    }
    if (!IsGlowOpcode(e.opcode) || e.equipped || e.type != 4096) continue;
    seen.insert(e.key);
    const auto k = std::make_pair(id, e.key);
    auto it = first_.find(k);
    if (it == first_.end()) it = first_.emplace(k, now).first;
    if (!e.parent.empty() && replaced.count(e.parent)) plan.expire.push_back(e.key);
    else if (cut_after > 0 && now - it->second >= cut_after) plan.expire.push_back(e.key);
  }
  for (auto it = first_.lower_bound({id, 0}); it != first_.end() && it->first.first == id;) {
    if (!seen.count(it->first.second)) it = first_.erase(it);
    else ++it;
  }
  return plan;
}

void GlowCutter::Forget(int32_t id) {
  for (auto it = first_.lower_bound({id, 0}); it != first_.end() && it->first.first == id;) it = first_.erase(it);
}

}  // namespace pstf::statusfx
