// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org> (ScenePolish materials and
// hit particles, gemrb/core/ScenePolish.cpp)
#include "modules/gore/gore_logic.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

#include "core/engine_names.h"
#include "modules/chargen/chargen_body.h"

namespace pstf::gore {
namespace {
constexpr float kGravity = 520.0f;
constexpr float kPi = 3.14159265f;

std::string Upper(std::string s) {
  for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
  return s;
}
}  // namespace

const char* MaterialName(Material m) {
  static const char* names[] = {"FLESH", "LEATHER", "ARMORED", "ARMORED_BONE", "HOLLOW", "STONE",
                                "BONE",  "SPIRIT",  "METAL",   "SHADOW",       "FIRE"};
  const size_t i = size_t(m);
  return i < sizeof names / sizeof *names ? names[i] : "?";
}

Material MaterialForArmor(int armor) {
  switch (armor) {
    case 1: return Material::Leather;  // thugs, Dak'kon, githzerai
    case 2: return Material::Armored;  // guards, Mercykillers, Harmonium
    case 3: return Material::Stone;    // golems, statues
    case 4: return Material::Bone;     // Morte, skeletons
    case 6: return Material::Spirit;   // Deionarra, the Transcendent One
    case 7: return Material::Metal;    // modrons, Nordom
    case 9: return Material::Shadow;
    case 10: return Material::Fire;    // Ignus
    default: return Material::Flesh;   // 0 townies, 5 fiends / zombies, 8 the Nameless One
  }
}

bool MaterialFromName(const std::string& name, Material* out) {
  const std::string u = Upper(name);
  for (int i = 0; i <= int(Material::Fire); ++i)
    if (u == MaterialName(Material(i))) {
      *out = Material(i);
      return true;
    }
  return false;
}

Material MaterialTable::Of(int anim_id) const {
  // The made characters' bodies are people in leather. RESDATA's `armor` is only the sound of a blow on them.
  if (chargen::HeroOf(chargen::BodyOf(anim_id)) >= 0) return Material::Flesh;
  // An id nobody has a row for is flesh. By its low byte another mod's Ice Devil (0xF110) was a drone and threw sparks.
  const int section = AnimSection(anim_id);
  for (const int id : {anim_id, section}) {
    auto a = anim_rows.find(id);
    if (a != anim_rows.end()) return a->second;
  }
  auto r = armor_of_anim.find(anim_id);
  if (r == armor_of_anim.end()) r = armor_of_anim.find(section);
  if (r == armor_of_anim.end()) return Material::Flesh;
  auto o = armor_rows.find(r->second);
  return o != armor_rows.end() ? o->second : MaterialForArmor(r->second);
}

bool ParseHitmat(const std::string& text, MaterialTable* out) {
  std::istringstream in(text);
  std::string line;
  if (!std::getline(in, line) || Upper(line).find("2DA") == std::string::npos) return false;
  std::getline(in, line);  // default value
  std::getline(in, line);  // column names
  while (std::getline(in, line)) {
    std::istringstream ls(line);
    std::string row, value;
    if (!(ls >> row >> value)) continue;
    Material m;
    if (!MaterialFromName(value, &m)) continue;
    row = Upper(row);
    if (row.rfind("ANIM", 0) == 0) out->anim_rows[std::atoi(row.c_str() + 4)] = m;
    else if (row.rfind("ARMOR", 0) == 0) out->armor_rows[std::atoi(row.c_str() + 5)] = m;
  }
  return true;
}

void ParseArmorList(const std::string& text, MaterialTable* out) {
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream ls(line);
    int anim = -1, armor = -1;
    if (ls >> anim >> armor && anim >= 0 && armor >= 0) out->armor_of_anim[anim] = armor;
  }
}

int GushSeverity(int t) {
  switch (t) {
    case 3: return 1;  // GUSH_LOW
    case 4: return 2;  // GUSH_MEDIUM
    case 5: return 3;  // GUSH_HIGH
    case 6: return 3;  // PULSATING_ARTERY
    case 7: return 0;  // EXPLODING_DEATH
    default: return -1;
  }
}

float Rng::Next() {
  s ^= s << 13;
  s ^= s >> 17;
  s ^= s << 5;
  return float(s >> 8) / 16777216.0f;
}

float DirectionAngle(int d) {
  // 0 south (+y), 4 west (-x), 8 north, 12 east: a quarter turn per 4 steps, clockwise from south.
  return kPi * 0.5f + float(d & 15) * (2.0f * kPi / 16.0f);
}

float SplatStretch(float floor_speed) { return 1.0f + std::clamp((floor_speed - 30.0f) / 40.0f, 0.0f, 5.0f); }
float DropStretch(float screen_speed) { return 1.0f + std::clamp(screen_speed / 40.0f, 0.0f, 7.0f); }

void Particles::Land(Particle& q) {
  if (q.kind == Kind::Blood) {  // splat: a flat stain, a little bigger than the drop, that dries darker
    // It runs the way the drop flew: in the floor's own plane (stains are drawn half as high as wide) the
    // screen's vy is twice as long; a fast drop leaves a streak, a drip a round splash.
    q.angle = std::atan2(q.vy * 2.0f, q.vx);
    q.stretch = SplatStretch(std::hypot(q.vx, q.vy / 0.6f));
    q.kind = Kind::Stain;
    q.size *= rng.Range(1.3f, 2.4f);
    if (q.stretch <= 1.0f && q.size < 1.2f) q.size *= 1.5f;  // a small drop falling straight splashes wide (its crown)
    q.r *= 0.8f;
    q.a = rng.Range(0.6f, 0.85f);
  } else if (!q.landed) {  // chips bounce once
    q.landed = true;
    q.z = 0.0f;
    q.vz = -q.vz * 0.3f;
    q.vx *= 0.45f;
    q.vy *= 0.45f;
    q.spin *= 0.4f;
    return;
  } else {
    q.kind = Kind::Debris;
  }
  q.z = 0.0f;
  q.vx = q.vy = q.vz = 0.0f;
  q.age = 0.0f;
  q.life = linger * rng.Range(0.85f, 1.15f);
}

void Particles::TrimDecals() {
  size_t decals = 0;
  for (const Particle& q : p) decals += IsDecal(q.kind);
  if (decals <= max_decals) return;
  size_t drop = decals - max_decals;  // oldest first (pushed earlier)
  p.erase(std::remove_if(p.begin(), p.end(),
                         [&drop](const Particle& q) {
                           if (drop && IsDecal(q.kind)) {
                             --drop;
                             return true;
                           }
                           return false;
                         }),
          p.end());
}

void Particles::Simulate(float dt) {
  if (dt <= 0.0f) return;
  for (Particle& q : p) {
    if (q.wait > 0) {
      q.wait -= dt;
      continue;
    }
    q.age += dt;
    switch (q.kind) {
      case Kind::Spark:
        q.vz -= 420.0f * dt;
        q.vx *= 1.0f - 2.5f * dt;
        q.vy *= 1.0f - 2.5f * dt;
        break;
      case Kind::Chip:
      case Kind::Blood:
        q.angle += q.spin * dt;  // a chip tumbles
        q.vz -= kGravity * dt;
        q.vx *= 1.0f - std::min(1.0f, q.drag * dt);
        q.vy *= 1.0f - std::min(1.0f, q.drag * dt);
        break;
      case Kind::Dust:
        q.vx *= 1.0f - 3.0f * dt;
        q.vy *= 1.0f - 3.0f * dt;
        q.vz *= 1.0f - 1.5f * dt;
        q.size += 3.5f * dt;
        break;
      case Kind::Smoke:
        q.vx *= 1.0f - 2.0f * dt;
        q.vy *= 1.0f - 2.0f * dt;
        q.vx += rng.Range(-20.0f, 20.0f) * dt;
        q.size += 4.0f * dt;
        break;
      case Kind::Wisp:
        q.vx *= 1.0f - 1.5f * dt;
        q.vy *= 1.0f - 1.5f * dt;
        q.vx += rng.Range(-30.0f, 30.0f) * dt;
        q.vz += 20.0f * dt;
        break;
      case Kind::Ember:
        q.vz *= 1.0f - 0.6f * dt;
        q.vx += rng.Range(-40.0f, 40.0f) * dt;
        break;
      case Kind::Stain:
      case Kind::Debris:
        continue;  // lying still on the floor
    }
    q.x += q.vx * dt;
    q.y += q.vy * dt;
    q.z += q.vz * dt;
    if (q.kind == Kind::Spark && q.z < 0.0f) {  // bounce once, dimmer
      q.z = 0.0f;
      q.vz = -q.vz * 0.3f;
      q.a *= 0.6f;
    } else if ((q.kind == Kind::Blood || q.kind == Kind::Chip) && q.z <= 0.0f) {
      Land(q);
    }
  }
  TrimDecals();
  p.erase(std::remove_if(p.begin(), p.end(), [](const Particle& q) { return q.age >= q.life; }), p.end());
  for (Flash& f : flashes) f.age += dt;
  flashes.erase(std::remove_if(flashes.begin(), flashes.end(), [](const Flash& f) { return f.age >= f.life; }),
                flashes.end());
}

void Particles::Drip(float x, float y, float height, int32_t owner) {
  if (!Room()) return;
  Particle q;
  q.kind = Kind::Blood;
  q.owner = owner;
  q.x = x + rng.Range(-7.0f, 7.0f);
  q.y = y + rng.Range(-3.0f, 3.0f);
  q.z = std::max(4.0f, height);
  // it runs off the body already falling, thin: a dark streak down to the floor (DropStretch), not a ball
  q.vx = rng.Range(-12.0f, 12.0f);
  q.vy = rng.Range(-2.0f, 2.0f);
  q.vz = rng.Range(-70.0f, -40.0f);
  q.life = 4.0f;  // until it lands
  q.seed = rng.Next();
  q.size = rng.Range(0.35f, 0.65f);
  q.r = rng.Range(0.38f, 0.52f);
  q.g = q.b = 0.02f;
  q.a = 0.95f;
  p.push_back(q);
}

float DripRate(int hp, int max_hp) {
  if (max_hp <= 0 || hp <= 0) return 0.0f;
  const float r = float(hp) / float(max_hp);
  if (r >= 0.75f) return 0.0f;
  return 0.5f + 4.5f * (0.75f - r) / 0.75f;
}

float WoundDripRate(int hp, int max_hp, bool open_wound) {
  const float rate = DripRate(hp, max_hp);
  return open_wound && hp > 0 && max_hp > 0 ? std::max(3.0f, rate * 1.8f) : rate;
}

int DripClock::Step(int32_t id, float rate, float dt) {
  if (rate <= 0.0f) {
    acc.erase(id);
    return 0;
  }
  if (dt <= 0.0f) return 0;  // a frame on the same clock tick: the carry stays
  float& a = acc[id];
  a += rate * dt;
  const int n = int(a);
  a -= float(n);
  return n;
}

int BloodDrops(int severity, bool crit) {
  if (crit) return 100;
  switch (severity) {
    case 1: return 21;
    case 2: return 33;
    case 3: return 78;
    default: return severity <= 0 ? 120 : 78;
  }
}

void Particles::Hit(const HitEvent& e) {
  const Material mat = e.mat;
  const bool gore = e.severity <= 0, crit = e.crit;
  const float sev = (gore ? 4.0f : float(std::min(3, e.severity))) + (crit ? 2.0f : 0.0f);
  const float big = crit ? 0.3f : 0.0f;  // extra particle size
  const float dir = e.dir >= 0 ? e.dir : rng.Range(0.0f, 2.0f * kPi);

  auto spawn = [&](Kind kind, float spread, float speed_lo, float speed_hi, float vz_lo, float vz_hi) {
    Particle q;
    q.kind = kind;
    // crits: a third of everything goes out the other side
    const float ang = (crit && rng.Next() < 0.33f ? dir + 2.6f : dir) + rng.Range(-spread, spread);
    const float speed = rng.Range(speed_lo, speed_hi);
    q.x = e.x + rng.Range(-3.0f, 3.0f);
    q.y = e.y + rng.Range(-2.0f, 2.0f);
    q.z = e.height + rng.Range(-8.0f, 8.0f);
    q.vx = std::cos(ang) * speed;
    q.vy = std::sin(ang) * speed * 0.6f;
    q.vz = rng.Range(vz_lo, vz_hi);
    q.life = 4.0f;  // until it lands
    q.owner = e.owner;
    q.seed = rng.Next();
    return q;
  };

  if (Bleeds(mat)) {
    // The red it had from the start (a darker one, almost black, was tried and taken back): a directional spray of
    // drops, jets, a burst of fine specks, a few drips straight down and a quick dark mist.
    auto blood_colour = [&](Particle& q) {
      q.r = rng.Range(0.42f, 0.6f);
      q.g = rng.Range(0.0f, 0.04f);
      q.b = rng.Range(0.01f, 0.04f);
      q.a = 0.95f;
    };
    const int total = BloodDrops(e.severity, crit);
    // About a third of it lands in one splash at the feet.
    const int pool = total / 3;
    for (int i = 0; i < pool && Room(); ++i) {
      const bool drip = i % 5 == 0;  // some of it runs straight down
      Particle q = drip ? spawn(Kind::Blood, 3.2f, 0.0f, 18.0f, -10.0f, 15.0f)
                        : spawn(Kind::Blood, 0.9f, 8.0f, 50.0f + sev * 8.0f, -20.0f, 60.0f);
      q.size = rng.Range(0.5f, 1.35f) + (gore ? 0.5f : 0.0f) + big;
      blood_colour(q);
      p.push_back(q);
    }
    // A third goes in a few jets, each a string of drops flung along one line, smaller the further they go: the floor
    // gets lines running out of the splash with bare floor between them, not an even field of marks.
    const int flung = total / 3;
    for (int done = 0; done < flung;) {
      const float off = rng.Range(-0.55f, 0.55f), reach = rng.Range(0.5f, 1.0f);
      const int drops = std::min(flung - done, 3 + int(rng.Range(0.0f, 4.0f)));
      done += drops;
      for (int i = 0; i < drops && Room(); ++i) {
        const float along = (float(i) + rng.Next()) / float(drops);
        const float speed = (55.0f + (150.0f + sev * 15.0f) * along) * reach;
        Particle q = spawn(Kind::Blood, 0.05f, speed, speed, 20.0f, 70.0f);
        const float c = std::cos(off), s = std::sin(off), vx = q.vx, vy = q.vy / 0.6f;
        q.vx = c * vx - s * vy;
        q.vy = (s * vx + c * vy) * 0.6f;
        q.size = rng.Range(0.6f, 1.1f) * (1.0f - 0.5f * along) + big * 0.5f;
        blood_colour(q);
        p.push_back(q);
      }
    }
    // The rest is a burst of fine specks: thin streaks in the air, soon slowed by it (drag), so they come down as
    // small round dots around the splash, most of them near it.
    for (int i = pool + flung; i < total && Room(); ++i) {
      const float far = rng.Next() * rng.Next();
      const float speed = 130.0f + (200.0f + sev * 20.0f) * far;
      Particle q = spawn(Kind::Blood, 0.5f - 0.2f * far, speed, speed, 10.0f, 100.0f);
      const float u = rng.Next();
      q.size = 0.16f + 0.3f * u * u + big * 0.3f;
      q.drag = rng.Range(1.5f, 3.2f);
      blood_colour(q);
      p.push_back(q);
    }
    for (int i = 0; i < (crit ? 7 : 3) && Room(); ++i) {
      Particle q = spawn(Kind::Dust, 1.2f, 10.0f, 35.0f, -5.0f, 10.0f);
      q.life = rng.Range(0.25f, 0.45f) * (crit ? 1.6f : 1.0f);
      q.size = rng.Range(2.5f, 4.0f) + sev * 0.4f;
      q.r = 0.5f;
      q.g = q.b = 0.03f;
      q.a = 0.4f;
      p.push_back(q);
    }
  }

  if (Sparks(mat)) {
    const int n = int(5.0f + sev * 3.0f);
    for (int i = 0; i < n && Room(); ++i) {
      Particle q = spawn(Kind::Spark, 1.4f, 90.0f, 230.0f, 30.0f, 170.0f);
      q.life = rng.Range(0.15f, 0.4f);
      q.size = rng.Range(0.6f, 1.1f) + big * 0.5f;
      q.r = 1.0f;
      q.g = rng.Range(0.75f, 0.95f);
      q.b = rng.Range(0.35f, 0.6f);
      q.a = rng.Range(0.8f, 1.0f);
      p.push_back(q);
    }
    const float k = crit ? 1.6f : 1.0f;
    Flash f{e.x, e.y, e.height, 55.0f + sev * 10.0f, 0.5f * k, 0.4f * k, 0.22f * k, 0.0f, crit ? 0.22f : 0.12f};
    f.owner = e.owner;
    flashes.push_back(f);
  }

  // dust and chips that fall off and stay on the floor
  auto crumble = [&](float r, float g, float b, int chips, int puffs) {
    for (int i = 0; i < puffs && Room(); ++i) {
      Particle q = spawn(Kind::Dust, 3.2f, 8.0f, 30.0f, 3.0f, 22.0f);
      q.life = rng.Range(0.8f, 1.6f);
      q.size = rng.Range(2.5f, 4.5f);
      q.r = r * 0.9f;
      q.g = g * 0.9f;
      q.b = b * 0.9f;
      q.a = 0.32f;
      p.push_back(q);
    }
    for (int i = 0; i < chips && Room(); ++i) {
      Particle q = spawn(Kind::Chip, 1.6f, 30.0f, 100.0f + big * 80.0f, 30.0f, 120.0f + big * 60.0f);
      // angular chips, a third of them thin splinters, each tumbling its own way
      q.size = rng.Range(0.7f, 1.5f) + big * 0.6f;
      q.angle = rng.Range(0.0f, 2.0f * kPi);
      q.spin = rng.Range(-14.0f, 14.0f);
      q.stretch = rng.Next() < 0.35f ? rng.Range(2.6f, 4.2f) : 1.0f;
      const float k = rng.Range(0.82f, 1.0f);
      q.r = r * k;
      q.g = g * k;
      q.b = b * k;
      q.a = 0.95f;
      p.push_back(q);
    }
  };
  auto wisps = [&](Kind kind, int n, float r, float g, float b, float a, float s_lo, float s_hi, float l_lo,
                   float l_hi, float sp_hi, float vz_lo, float vz_hi) {
    for (int i = 0; i < n && Room(); ++i) {
      Particle q = spawn(kind, 3.2f, 10.0f, sp_hi, vz_lo, vz_hi);
      q.life = rng.Range(l_lo, l_hi);
      q.size = rng.Range(s_lo, s_hi);
      q.r = r;
      q.g = g;
      q.b = b;
      q.a = a;
      p.push_back(q);
    }
  };
  switch (mat) {
    case Material::Bone:
    case Material::ArmoredBone: crumble(0.9f, 0.86f, 0.74f, int(2.0f + sev * 3.0f), int(2.0f + sev)); break;
    case Material::Stone: crumble(0.55f, 0.53f, 0.5f, int(2.0f + sev * 3.0f), int(2.0f + sev)); break;
    case Material::Metal: crumble(0.36f, 0.38f, 0.42f, int(sev * 2.0f), 0); break;
    case Material::Spirit:
      wisps(Kind::Wisp, int(6.0f + sev * 3.0f), 0.6f, 0.8f, 1.0f, 0.5f, 1.5f, 3.0f, 0.8f, 1.5f, 50.0f, 15.0f, 50.0f);
      break;
    case Material::Shadow:
      wisps(Kind::Smoke, int(5.0f + sev * 2.0f), 0.03f, 0.02f, 0.05f, 0.45f, 3.0f, 6.0f, 0.9f, 1.6f, 40.0f, 10.0f,
            30.0f);
      break;
    case Material::Fire:
      for (int i = 0; i < int(8.0f + sev * 4.0f) && Room(); ++i) {
        Particle q = spawn(Kind::Ember, 3.2f, 20.0f, 90.0f, 30.0f, 90.0f);
        q.life = rng.Range(0.5f, 1.2f);
        q.size = rng.Range(0.7f, 1.4f);
        q.r = 1.0f;
        q.g = rng.Range(0.45f, 0.7f);
        q.b = 0.15f;
        q.a = rng.Range(0.7f, 1.0f);
        p.push_back(q);
      }
      break;
    default: break;
  }
}

void Particles::Tear(const HitEvent& e, int cuts, float strength) {
  if (!Bleeds(e.mat)) return;
  const float S = std::clamp(strength, 0.05f, 4.0f);
  const auto count = [&](int n) { return std::max(1, static_cast<int>(std::lround(float(n) * S))); };
  const float dir = e.dir >= 0 ? e.dir : rng.Range(0.0f, 2.0f * kPi);
  // A drop from `from` px along the cut and `up` px over its middle, thrown the way `ang` at `speed` along the floor.
  const auto drop = [&](float from, float up, float ang, float speed, float vz, float size, float wait) {
    if (!Room()) return;
    Particle q;
    q.kind = Kind::Blood;
    q.x = e.x + std::cos(dir) * from * S + rng.Range(-1.0f, 1.0f);
    q.y = e.y + std::sin(dir) * from * 0.6f * S + rng.Range(-1.0f, 1.0f);
    q.z = std::max(4.0f, e.height + up * S);
    q.vx = std::cos(ang) * speed * S;
    q.vy = std::sin(ang) * speed * 0.6f * S;
    q.vz = vz * S;
    q.life = 4.0f;  // until it lands
    q.owner = e.owner;
    q.seed = rng.Next();
    q.size = size * S;
    q.wait = wait;
    q.r = rng.Range(0.42f, 0.6f), q.g = rng.Range(0.0f, 0.04f), q.b = rng.Range(0.01f, 0.04f);  // Hit's red
    q.a = 0.95f;
    p.push_back(q);
  };
  const auto mist = [&](float up, float wait) {
    if (!Room()) return;
    Particle q;
    q.kind = Kind::Dust;
    q.x = e.x + rng.Range(-5.0f, 5.0f) * S, q.y = e.y, q.z = e.height + up * S;
    q.vx = std::cos(dir) * 30.0f * S, q.vy = std::sin(dir) * 18.0f * S;
    q.life = rng.Range(0.35f, 0.55f);
    q.size = rng.Range(3.5f, 5.5f) * S;
    q.wait = wait;
    q.owner = e.owner;
    q.r = 0.5f, q.g = q.b = 0.03f, q.a = 0.42f;
    p.push_back(q);
  };
  if (cuts <= 1) {
    // The blade goes from low on one side to high on the other, and the blood follows it: three ribbons, each slower than the
    // one before, that bend over as they fall.
    for (int ribbon = 0; ribbon < 3; ++ribbon) {
      const int n = 46 - 10 * ribbon;
      const int shown = count(n);
      const float slow = 1.0f - 0.24f * float(ribbon);
      for (int i = 0; i < shown; ++i) {
        const float s = (float(i) + rng.Next() * 0.8f) / float(shown);
        const float ang = dir + (s - 0.55f) * 1.5f, speed = (70.0f + 175.0f * std::sin(kPi * (0.15f + 0.75f * s))) * slow;
        drop((s - 0.5f) * 20.0f, (s - 0.5f) * 30.0f, ang + rng.Range(-0.03f, 0.03f), speed * (1.05f - 0.32f * rng.Next() * rng.Next()),
             (25.0f + 190.0f * s) * slow * rng.Range(0.88f, 1.08f), rng.Range(0.4f, 1.05f) * (1.15f - 0.55f * s), 0.10f * s + 0.02f * float(ribbon));
      }
    }
    const int specks = count(26);
    for (int i = 0; i < specks; ++i) {  // fine specks ahead of it
      const float s = rng.Next();
      drop((s - 0.5f) * 20.0f, (s - 0.5f) * 30.0f, dir + (s - 0.55f) * 1.7f, rng.Range(170.0f, 330.0f), 40.0f + 200.0f * s, rng.Range(0.16f, 0.34f), 0.10f * s);
    }
    const int mists = count(4);
    for (int i = 0; i < mists; ++i) mist(float(i - 2) * 7.0f, 0.03f * float(i));
  } else {
    for (int c = 0; c < cuts; ++c) {
      const float off = float(c) - 0.5f * float(cuts - 1), wait = 0.08f * float(c);
      const float ang = dir + off * 0.55f, reach = 1.0f - 0.10f * std::fabs(off);
      for (int spurt = 0; spurt < 2; ++spurt) {  // a long jet, then a weaker one as the heart beats
        const int n = count(spurt ? 12 : 26);
        const float k = spurt ? 0.55f : 1.0f;
        for (int i = 0; i < n; ++i) {
          const float s = (float(i) + rng.Next()) / float(n);
          drop(off * 4.0f, off * -9.0f, ang + rng.Range(-0.035f, 0.035f), (45.0f + 215.0f * s) * reach * k * rng.Range(0.9f, 1.05f), (60.0f + 125.0f * s) * k * rng.Range(0.9f, 1.08f),
               rng.Range(0.6f, 1.1f) * (1.0f - 0.5f * s), wait + 0.26f * float(spurt) + 0.05f * (1.0f - s));
        }
      }
      const int loose = count(8);
      for (int i = 0; i < loose; ++i)
        drop(off * 4.0f, off * -9.0f, ang + rng.Range(-0.3f, 0.3f), rng.Range(120.0f, 280.0f), rng.Range(30.0f, 170.0f), rng.Range(0.16f, 0.32f), wait);
      mist(off * -9.0f, wait);
    }
  }
  const int rest = count(12);
  for (int i = 0; i < rest; ++i)  // the rest runs down
    drop(rng.Range(-6.0f, 6.0f), rng.Range(-10.0f, 4.0f), dir, rng.Range(0.0f, 28.0f), rng.Range(-20.0f, 20.0f), rng.Range(0.5f, 1.1f), rng.Range(0.05f, 0.4f));
}

Shape ShapeOf(const Particle& q) {
  Shape s{};
  if (q.wait > 0) return s;
  const float t = q.life > 0 ? q.age / q.life : 1.0f;
  s.x = q.x;
  s.y = q.y - q.z;
  s.r = q.r;
  s.g = q.g;
  s.b = q.b;
  s.additive = IsAdditive(q.kind);
  s.seed = q.seed;
  // a splinter is longer than a flake of the same size, and thinner
  const float shard = 1.3f * (q.stretch > 1.5f ? std::sqrt(q.stretch) : 1.0f);
  if (q.kind == Kind::Stain) {  // spreads a touch as it soaks in, dries darker
    const float fade = t < 0.75f ? 1.0f : (1.0f - t) / 0.25f;
    const float spread = 1.0f + 0.25f * std::min(1.0f, q.age * 2.0f);
    // the body is size * 1.5 across (as the old round stain); the quad also holds its streak, spikes and
    // satellite drops: stretch + 0.8 times that (gore_shader.h Splat)
    s.rx = q.size * 1.5f * spread * (q.stretch + 0.8f);
    s.ry = s.rx * 0.5f;
    const float dry = 1.0f - 0.35f * std::min(1.0f, q.age / 6.0f);
    s.r *= dry;
    s.g *= dry;
    s.b *= dry;
    s.a = q.a * fade;
    s.form = Form::Splat;
    s.angle = q.angle;
    s.stretch = q.stretch;
    return s;
  }
  if (q.kind == Kind::Debris) {  // a chip lying flat where it stopped
    s.rx = q.size * shard;
    s.ry = s.rx * 0.6f;
    s.a = q.a * (t < 0.75f ? 1.0f : (1.0f - t) / 0.25f);
    s.form = Form::Shard;
    s.angle = q.angle;
    s.stretch = q.stretch;
    return s;
  }
  if (q.kind == Kind::Blood) {  // a drop drawn out along its path on screen (z lifts it: screen vy = vy - vz)
    // fine specks fly as thin streaks; a big drop stays a drop (up to 0.4 px of size streaks fully)
    const float fine = std::clamp(0.4f / std::max(q.size, 0.01f), 0.15f, 1.0f);
    s.stretch = 1.0f + (DropStretch(std::hypot(q.vx, q.vy - q.vz)) - 1.0f) * fine;
    s.angle = std::atan2(q.vy - q.vz, q.vx);
    s.rx = s.ry = q.size * s.stretch;
    s.a = q.a;
    s.form = Form::Drop;
    return s;
  }
  if (q.kind == Kind::Chip) {
    s.rx = s.ry = q.size * shard;
    s.a = q.a;
    s.form = Form::Shard;
    s.angle = q.angle;
    s.stretch = q.stretch;
    return s;
  }
  float fade;
  switch (q.kind) {
    case Kind::Ember: fade = (1.0f - t) * (0.75f + 0.25f * std::sin(q.age * 23.0f + q.x)); break;
    case Kind::Wisp:
    case Kind::Smoke: fade = std::sin(t * kPi); break;
    case Kind::Spark: fade = 1.0f - t * t; break;
    case Kind::Dust: fade = (1.0f - t) * std::min(1.0f, t * 8.0f + 0.3f); break;
    default: fade = 1.0f; break;
  }
  const float size = q.kind == Kind::Spark ? q.size * (1.0f - 0.5f * t) : q.size;
  s.form = Form::Blob;
  s.rx = s.ry = size * 1.6f;
  s.a = q.a * fade;
  return s;
}

}  // namespace pstf::gore
