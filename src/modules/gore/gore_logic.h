// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Contributors to the GemRB project <https://gemrb.org> (ScenePolish materials and
// hit particles, gemrb/core/ScenePolish.cpp)
// Material hit effects instead of the engine's blood animations: what a creature is made of (RESDATA.INI
// "armor" = its hit sound set, refined per animation by hitmat.2da) decides blood, sparks, bone dust and
// chips, stone grit, spirit wisps, shadow smoke or embers. Blood and chips land and stay on the floor as
// stains / debris. Presentation only: the engine's damage, sounds and scripts are untouched. Pure logic.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace pstf::gore {

enum class Material : uint8_t {
  Flesh,        // cloth, skin: blood
  Leather,      // blood
  Armored,      // chain / plate over a living body: blood and sparks
  ArmoredBone,  // armoured skeleton: sparks, bone dust and chips
  Hollow,       // empty animated armour (Vhailor): sparks only
  Stone,        // grit and stone chips
  Bone,         // bone dust and chips that stay on the floor
  Spirit,       // pale wisps
  Metal,        // constructs: sparks and metal bits
  Shadow,       // dark wisps
  Fire          // embers (Ignus)
};
const char* MaterialName(Material m);
// PST RESDATA.INI "armor" (the HIT_0<type><A+armor> sound set) -> material (GemRB MaterialForArmor).
Material MaterialForArmor(int armor);
bool MaterialFromName(const std::string& name, Material* out);  // FLESH, ARMORED_BONE, ... (any case)
inline bool Bleeds(Material m) { return m == Material::Flesh || m == Material::Leather || m == Material::Armored; }
inline bool Sparks(Material m) {
  return m == Material::Armored || m == Material::ArmoredBone || m == Material::Hollow || m == Material::Metal;
}

// hitmat.2da (ANIM<id> rows: single creatures; ARMOR<n> rows: whole sound sets) + the armor value of each
// animation (tools/hitmat.py: "anim armor" lines from RESDATA.INI). The id itself, else its section (AnimSection).
struct MaterialTable {
  std::map<int, Material> anim_rows, armor_rows;
  std::map<int, int> armor_of_anim;
  Material Of(int anim_id) const;
};
bool ParseHitmat(const std::string& text, MaterialTable* out);      // 2DA V1.0; false if not a 2DA
void ParseArmorList(const std::string& text, MaterialTable* out);   // "anim armor", '#' comments

// CBlood types passed to CGameSprite::AddBlood (win 1403B83F0 / lin 50D8F0, values from StartSpriteEffect's
// switch, win 1403EC260): 3/4/5 gush low/medium/high, 6 pulsating artery, 7 exploding death, 8 whiff,
// 9 glancing sparks, 10..17 the PST critical-hit animations (ch01nuke, critanna, ...).
// Severity of a gush (1..3, 0 = gory death), -1 for anything else.
int GushSeverity(int blood_type);
inline bool IsCriticalAnim(int blood_type) { return blood_type >= 10 && blood_type <= 17; }
// The type whose blood we draw. Spiritual Hammer asks for a critical-hit animation with every blow (up to seven at once),
// but only a weapon makes criticals: a spell's hit bleeds by the damage it did, by the engine's own rule for any other
// hit (lin 1EFAC0: over 5 = a medium gush, 1..5 = a low one, none = glancing sparks).
inline int BloodTypeFor(int blood_type, bool spell, int damage) {
  if (!spell || !IsCriticalAnim(blood_type)) return blood_type;
  return damage > 5 ? 4 : damage > 0 ? 3 : 9;
}

struct Rng {
  uint32_t s = 0x9E3779B9u;
  float Next();  // [0, 1)
  float Range(float lo, float hi) { return lo + (hi - lo) * Next(); }
};

enum class Kind : uint8_t { Spark, Ember, Blood, Stain, Dust, Chip, Debris, Smoke, Wisp };
struct Particle {
  float x = 0, y = 0, z = 0;     // ground point (area px) and height above it
  float vx = 0, vy = 0, vz = 0;  // px / s
  float age = 0, life = 0;       // s
  float size = 0;
  float r = 0, g = 0, b = 0, a = 0;
  Kind kind = Kind::Blood;
  bool landed = false;
  // Its look: `seed` (0..1) picks the outline of a stain or chip; `angle` (radians, screen: 0 = right) is a
  // chip's turn (it tumbles at `spin` rad/s while it flies) or the way a stain ran when the drop hit;
  // `stretch` (>= 1) is how long a stain ran (a fast drop leaves a streak) or how thin a chip is (> 1.5 = a splinter).
  float angle = 0, spin = 0, seed = 0, stretch = 1;
  float wait = 0;      // s until it leaves the wound (Tear: one spurt after another)
  float drag = 0.8f;   // how fast the air slows a flying drop or chip along the floor, 1/s (a fine speck of blood: more)
  int32_t owner = -1;  // the sprite the hit or the bleed came from: its occlusion anchors the pixels
                       // (engine::CreatureDrawSlot); -1 = unknown, drawn ungated
};
inline bool IsDecal(Kind k) { return k == Kind::Stain || k == Kind::Debris; }
inline bool IsAdditive(Kind k) { return k == Kind::Spark || k == Kind::Ember || k == Kind::Wisp; }

struct Flash {  // spark impact light
  float x, y, z, radius, r, g, b, age, life;
  int32_t owner = -1;  // as Particle::owner
};

struct HitEvent {
  float x = 0, y = 0;     // feet, area px
  float height = 45;      // where it is hit, px above the feet
  Material mat = Material::Flesh;
  int severity = 1;       // 1..3, 0 = gory death
  bool crit = false;      // exaggerated: as if far more damage, a second spray out the other side
  float dir = -1;         // spray direction (radians, screen: 0 = right, pi/2 = down); < 0 = random
  int32_t owner = -1;     // the sprite hit (engine blood event sprite id, probe id); -1 = unknown
};

// Engine direction (0..15, 0 = south, 4 = west, 8 = north, 12 = east) -> screen angle (radians).
float DirectionAngle(int engine_dir);

// Drops of blood a hit throws: few for a light or middling one, so a long fight does not paint the whole floor, a lot
// more when it did heavy damage (severity 3), for a gory death (0) and for a critical.
int BloodDrops(int severity, bool crit);

class Particles {
 public:
  size_t max_particles = 1500, max_decals = 600;
  float linger = 30.0f;  // s a stain / debris stays
  Rng rng;
  std::vector<Particle> p;
  std::vector<Flash> flashes;

  void Hit(const HitEvent& e);
  // Wounds torn open (Lacerate, Rend): one cut throws a curved sheet of drops that whips round with the blade, several one long jet
  // each, one after the other. e.dir as for Hit; only for what bleeds. `strength` scales the spray's size and number of drops
  // (1 = full, 0.5 = the save held).
  void Tear(const HitEvent& e, int cuts, float strength = 1.0f);
  // One drop running off a wounded body: from `height` px above the feet (x, y), straight down, a small
  // stain where it lands. `owner` anchors the drop's occlusion to the bleeding creature.
  void Drip(float x, float y, float height, int32_t owner = -1);
  void Simulate(float dt);
  void Clear() {
    p.clear();
    flashes.clear();
  }

 private:
  bool Room() const { return p.size() < max_particles; }
  void Land(Particle& q);
  void TrimDecals();
};

// How the shader draws a quad (gore_shader.h u_form): a soft blob (dust, smoke, sparks), a hard disc, a
// drop in flight drawn out along its path, a splat on the floor (ragged edge, crown spikes, a streak and
// satellite drops the way it ran, a darker drying rim) or a shard (an angular chip: a triangle, a 4- or
// 5-sided flake or a thin splinter, lit on one face).
enum class Form : uint8_t { Blob, Disc, Drop, Splat, Shard };
inline bool HardEdge(Form f) { return f != Form::Blob; }

// Draw parameters of a particle at its age (GemRB DrawParticles / DrawGroundDecals): screen centre offset
// above the ground point, half extents of its quad (px), colour and alpha, and its form with the turn
// (radians), stretch and outline seed the shader needs.
struct Shape {
  float x, y, rx, ry, r, g, b, a;
  Form form;
  bool additive;
  float angle = 0, stretch = 1, seed = 0;
};
// The stretch of a stain from the drop's speed along the floor when it hit (area px / s): round below 25,
// a long flick up to 6 times as long.
float SplatStretch(float floor_speed);
// The stretch of a drop in flight from its speed on screen (px / s): 1 at rest, up to 8 (a thin streak).
float DropStretch(float screen_speed);
Shape ShapeOf(const Particle& q);

// --- Drips: a hurt creature bleeds onto the floor, faster as it nears death (bleeding materials only) ---
// Drops per second off the body: 0 at 75 % HP or more, then 0.5 rising to 5 toward 0 HP; 0 when dead
// (hp <= 0) or max unknown.
float DripRate(int hp, int max_hp);
// The same with an open wound (core/bleeding.h: Lacerate, Rend): it drips at any health, and clearly more than without.
float WoundDripRate(int hp, int max_hp, bool open_wound);
// Per-creature drip clock: Step adds rate * dt and returns how many drops fall now (the remainder carries).
struct DripClock {
  std::map<int32_t, float> acc;
  int Step(int32_t id, float rate, float dt);
  void Forget(int32_t id) { acc.erase(id); }
};

}  // namespace pstf::gore
