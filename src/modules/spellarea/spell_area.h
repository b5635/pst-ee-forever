// SPDX-License-Identifier: GPL-2.0-or-later
// What a spell covers (pure): the shape on the ground, where it is centred, whom it takes. PST:EE hardcodes almost every spell
// in its own projectile class, so the areas come from that code (docs/SPELL_AREAS.md: function and measured search per
// spell); a projectile not in the table (another mod's, the Negative Token's) is read from its .PRO file.
//
// The idea and the two looks (dim the ground outside, a glowing rim) come from BG2RadarOverlay by Aleksandra Lukianchenko
// (tapahob), MIT, notice in third_party/bg2-radar-overlay: Readers/SpellArea.cs, WPFFrontend/SpellAreaRenderer.cs.
//
// The engine's rule (CGameArea::GetAllInRange, lin 1A88B0 / win 1401930E0): the ground is drawn squashed to 3/4, so a circle of
// r px is an ellipse r wide and 3/4 r high: dx^2 + (4/3 dy)^2 <= r^2, integers. Then a line of sight from the centre.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace pstf::spellarea {

enum class Shape : uint8_t { Circle, Cone, Meteors };
enum class Centre : uint8_t { Aim, Caster };
// Whom it takes, seen from the caster's side (EA.IDS cutoffs, OfType lin 5E1470).
enum class Who : uint8_t {
  Foes,        // GetEnemyOf: hostile creatures only
  NotFriends,  // everyone but the party and its allies: bystanders too
  Friends,     // the party and its allies
  Everyone,    // friend and foe
  Nobody,      // locks: no creature is marked
};
enum Only : uint8_t { kAny = 0, kUndeadOnly = 1, kLivingOnly = 2, kNotSelf = 4, kFriendsGain = 8 /* good for the caster's side */,
                      kMenWithWits = 16 /* GENDER male, INT over 4 */ };

struct AreaRow {
  int projectile;     // the number in the SPL / ITM header
  Shape shape;
  Centre centre;
  Who who;
  int radius;         // area px; with per_level: per caster level
  int per_level;      // 0, or the level cap the radius grows to
  int low_level;      // 0, or: up to this caster level the radius is `low_radius`
  int low_radius;
  uint8_t only;       // Only bits
  bool sight;         // needs a line of sight from the centre
  const char* spells;
};

constexpr int kPrayer = 1303, kAntimagic = 2601;  // spells known by name, as their script number: no projectile goes that high

inline constexpr AreaRow kAreas[] = {
    // blessings and curses round a point
    {256, Shape::Circle, Centre::Aim, Who::Friends, 600, 0, 0, 0, kAny, true, "SPPR101 Blessing, SPWI118 Scripture of Steel"},
    {257, Shape::Circle, Centre::Aim, Who::Foes, 600, 0, 0, 0, kAny, true, "SPPR103 Curse, SPWI117 Seeking Flames"},
    {259, Shape::Circle, Centre::Aim, Who::Foes, 480, 0, 0, 0, kAny, true, "SPPR105 Halo of Lesser Revelation"},
    {261, Shape::Circle, Centre::Aim, Who::Everyone, 120, 0, 0, 0, kAny, true, "SPPR301 Call Lightning"},
    {218, Shape::Circle, Centre::Aim, Who::NotFriends, 36, 13, 0, 0, kAny, true, "SPWI212 Swarm Curse"},
    {235, Shape::Circle, Centre::Aim, Who::Foes, 360, 0, 0, 0, kLivingOnly, true, "SPWI213 Horror"},
    {278, Shape::Circle, Centre::Aim, Who::Foes, 360, 0, 0, 0, kLivingOnly, true, "SPWI217 Ignus' Terror"},
    {236, Shape::Circle, Centre::Aim, Who::Nobody, 180, 0, 0, 0, kAny, true, "SPWI215 Knock (locks)"},
    {240, Shape::Circle, Centre::Aim, Who::NotFriends, 600, 0, 0, 0, kLivingOnly | kMenWithWits, true, "SPWI308 Tasha's Unbearable Derisive Laughter"},
    {301, Shape::Circle, Centre::Aim, Who::NotFriends, 480, 0, 9, 360, kAny, true, "SPWI401 Blacksphere"},
    {264, Shape::Circle, Centre::Aim, Who::NotFriends, 720, 0, 0, 0, kAny, true, "SPWI402 Confusion"},
    {230, Shape::Circle, Centre::Aim, Who::Foes, 400, 0, 0, 0, kAny, true, "SPWI501 Cloudkill"},
    {244, Shape::Circle, Centre::Aim, Who::Foes, 400, 0, 0, 0, kAny, true, "SPWI505 Desert Hell"},
    {231, Shape::Circle, Centre::Aim, Who::NotFriends, 400, 0, 0, 0, kAny, true, "SPWI603 Howl of Pandemonium"},
    {246, Shape::Circle, Centre::Aim, Who::Foes, 400, 0, 0, 0, kAny, true, "SPWI604 Chain Lightning Storm"},
    {247, Shape::Circle, Centre::Aim, Who::Foes, 400, 0, 0, 0, kAny, true, "SPWI701 Acid Storm"},
    {232, Shape::Circle, Centre::Aim, Who::Foes, 400, 0, 0, 0, kAny, true, "SPWI702 Blade Storm"},
    {248, Shape::Circle, Centre::Aim, Who::Foes, 400, 0, 0, 0, kAny, true, "SPWI705 Stygian Ice Storm"},
    {249, Shape::Circle, Centre::Aim, Who::Foes, 400, 0, 0, 0, kAny, true, "SPWI802 Meteor Storm Bombardment"},
    {251, Shape::Circle, Centre::Aim, Who::Foes, 400, 0, 0, 0, kAny, true, "SPWI804 Ignus' Fury"},
    {254, Shape::Circle, Centre::Aim, Who::Foes, 400, 0, 0, 0, kAny, true, "SPWI901 Celestial Host"},
    {233, Shape::Meteors, Centre::Aim, Who::Foes, 240, 0, 0, 0, kAny, true, "SPWI905 Elysium's Fires"},
    {243, Shape::Cone, Centre::Caster, Who::Foes, 0, 0, 0, 0, kAny, false, "SPWI502 Cone of Cold"},
    // round the creature it is aimed at
    {221, Shape::Circle, Centre::Aim, Who::Everyone, 60, 0, 0, 0, kAny, true, "SPWI207 Ice Knife"},
    {239, Shape::Circle, Centre::Aim, Who::Foes, 80, 0, 0, 0, kAny, true, "SPWI305 Elysium's Tears"},
    {280, Shape::Circle, Centre::Aim, Who::Foes, 80, 0, 0, 0, kAny, true, "SPWI313 Fiery Rain"},
    {227, Shape::Circle, Centre::Aim, Who::Everyone, 72, 0, 0, 0, kAny, true, "SPWI405 Force Missiles"},
    {281, Shape::Circle, Centre::Aim, Who::Everyone, 72, 0, 0, 0, kAny, true, "SPWI410 Elemental Strike"},
    {245, Shape::Circle, Centre::Aim, Who::Everyone, 360, 0, 0, 0, kNotSelf, true, "SPWI506 Fire and Ice"},
    {252, Shape::Circle, Centre::Aim, Who::Foes, 180, 0, 0, 0, kAny, true, "SPWI805 Power Word, Blind"},
    {270, Shape::Circle, Centre::Aim, Who::Everyone, 120, 0, 0, 0, kAny, true, "SPWI902 Conflagration"},
    {269, Shape::Circle, Centre::Aim, Who::NotFriends, 360, 0, 0, 0, kLivingOnly, true, "SPIN106 Aura of Fear (creatures only)"},
    // round the caster
    {222, Shape::Circle, Centre::Caster, Who::NotFriends, 2160, 0, 0, 0, kAny, true, "SPWI108 Pacify"},
    {237, Shape::Circle, Centre::Aim, Who::Everyone, 2160, 0, 0, 0, kUndeadOnly, true, "SPWI307 Hold Undead"},
    {266, Shape::Circle, Centre::Caster, Who::Everyone, 120, 0, 0, 0, kFriendsGain, true, "SPWI602 Globe of Invulnerability"},
    {300, Shape::Circle, Centre::Caster, Who::Foes, 400, 0, 0, 0, kAny, true, "SPWI914 Rune of Torment"},
    // no projectile of its own: an effect on the caster looks round itself (CPersistantEffectPrayer::AIUpdate win 1401BD860)
    {kPrayer, Shape::Circle, Centre::Caster, Who::Everyone, 720, 0, 0, 0, kFriendsGain, false, "SPPR303 Prayer"},
    // the shell's attached object (op 375, 8) dispels all magic round itself every round (CProjectilePSTSpriteAttachedObject::AIUpdate)
    {kAntimagic, Shape::Circle, Centre::Caster, Who::Everyone, 120, 0, 0, 0, kAny, true, "SPWI601 Antimagic Shell"},
};

// Hardcoded projectiles that take one creature (or the caster): nothing to show.
inline constexpr int kSingle[] = {
    24,                                  // Chromatic Orb
    204, 205, 288,                       // Litany of Curses, Stories-Bones-Tell and Speak with Dead, Kiss
    206, 207, 208, 209, 210,             // Magic Missile
    216,                                 // Skull Mob
    223, 226, 228, 229, 287, 289,        // Strength, Blood Bridge, Improved Strength, Shroud of Shadows, Power of One, Embalming
    234, 238, 241, 250, 253, 265,        // Abyssal Fury, Missile of Patience, Ax of Torment, Deathbolt, Mechanus Cannon, PW Kill
    260, 263, 268, 279,                  // Spiritual Hammer, Vampiric Touch, Raise Dead, Infernal Orb
    273, 274, 275, 276, 277,             // Tongues of Flame
    282, 283, 284, 285, 286,             // Reign of Anger
    271, 291, 292, 293, 294, 295, 296, 297, 298, 299,  // traps: nobody aims them
    456, 457,                            // what Prayer casts at each creature
};

inline const AreaRow* FindArea(int projectile) {
  for (const AreaRow& r : kAreas)
    if (r.projectile == projectile) return &r;
  return nullptr;
}
inline const AreaRow* FindAreaOfSpell(const std::string& res) {
  return res == "SPPR303" ? FindArea(kPrayer) : res == "SPWI601" ? FindArea(kAntimagic) : nullptr;
}
inline bool IsSingle(int projectile) {
  return projectile <= 1 || std::find(std::begin(kSingle), std::end(kSingle), projectile) != std::end(kSingle);
}

// One creature aimed at ([spellarea] single): a ring under it and nothing on the ground.
constexpr uint32_t kSpellHostile = 0x400;  // SpellFacts::flags
constexpr bool AimsAtOne(int target) { return target == 1 || target == 3; }  // a creature, a dead one (SpellFacts::target)
// The target cursor holds a spell or an item: not the modes of an attack, a talk, a pickpocket, thieving (OnActionButton win 1403D52D0).
constexpr bool AimsASpell(int mode) { return mode != 12 && mode != 18 && mode != 24 && mode != 28; }
enum class RingTone : uint8_t { Foe, Friend, Helped };
// Amber under the other side; under your own: green for what helps, red for what harms.
constexpr RingTone SingleTone(bool same_side, bool hostile) {
  return !same_side ? RingTone::Foe : hostile ? RingTone::Friend : RingTone::Helped;
}

inline int RadiusAt(const AreaRow& r, int caster_level) {
  const int level = std::max(1, caster_level);
  if (r.per_level) return r.radius * std::min(level, r.per_level);
  if (r.low_level && level <= r.low_level) return r.low_radius;
  return r.radius;
}

struct Pos {
  int x = 0, y = 0;
};
struct Circle {
  Pos at;
  int r = 0;
};
// What one cast covers.
struct Area {
  std::vector<Circle> circles;  // Circle: one; Meteors: eight
  std::vector<Pos> poly;        // Cone: a triangle
  Who who = Who::Foes;
  uint8_t only = kAny;
  bool sight = true;
  bool empty() const { return circles.empty() && poly.empty(); }
};

// The engine's integer test.
inline bool InCircle(const Circle& c, Pos p) {
  const int dy = 4 * c.at.y / 3 - 4 * p.y / 3, dx = p.x - c.at.x;
  return std::abs(dy) <= c.r && dx * dx + dy * dy <= c.r * c.r;
}
inline bool InPoly(const std::vector<Pos>& v, Pos p) {
  bool in = false;
  for (size_t i = 0, j = v.size() - 1; i < v.size(); j = i++)
    if ((v[i].y > p.y) != (v[j].y > p.y) &&
        double(p.x) < double(v[j].x - v[i].x) * double(p.y - v[i].y) / double(v[j].y - v[i].y) + double(v[i].x))
      in = !in;
  return in;
}
inline bool Inside(const Area& a, Pos p) {
  if (!a.poly.empty()) return InPoly(a.poly, p);
  for (const Circle& c : a.circles)
    if (InCircle(c, p)) return true;
  return false;
}

// CGameSprite::GetDirection(from, to) (lin 509BB0): 0 south, 4 west, 8 north, 12 east.
inline int Facing(Pos from, Pos to) {
  const int dx = to.x - from.x, dy = to.y - from.y, w = std::abs(dx), h = std::abs(dy);
  if (!w && !h) return 0;
  int k;  // steps from the vertical towards the side, 0..4
  if (6 * w >= 27 * h) k = 4;
  else if (16 * w >= 27 * h) k = 3;
  else if (38 * w >= 24 * h) k = 2;
  else k = 38 * w >= 7 * h ? 1 : 0;
  if (dy >= 0) return dx <= 0 ? k : (16 - k) % 16;
  return dx < 0 ? 8 - k : 8 + k;
}

// Cone of Cold (CProjectileConeOfCold::Fire, lin 2E01E0): a triangle that starts up to 10 px in front of the caster and grows by
// one layer per 32 px to the point aimed at. Its two far corners are not mirror images: the engine takes the sideways table
// twice for one of them.
// Where a spell leaves its caster (CProjectile::GetStart, lin 2C3A60 / win 14028DDE0): two selection circles (17 x 13 px for anybody man-sized) out
// in the direction faced, one half to the south. Measured: +34,+1 facing east, -20,-20 facing north-west.
inline Pos StartFrom(Pos caster, int facing) {
  static constexpr int kX[8] = {0, -20, -34, -20, 0, 20, 34, 20}, kY[8] = {6, 20, 1, -20, -26, -20, 1, 20};
  const int i = (facing & 15) >> 1;
  return {caster.x + kX[i], caster.y + kY[i]};
}

inline std::vector<Pos> ConeOf(Pos caster, Pos aim) {
  static constexpr int kSin[16] = {0, 383, 707, 924, 1000, 924, 707, 383, 0, -383, -707, -924, -1000, -924, -707, -383};
  // 10 px towards the point on each axis, and nothing at all when it is 10 px off or nearer (lin 2E01E0 L118-L139)
  const auto step = [](int from, int to) { return to - from > 10 ? from + 10 : to - from < -10 ? from - 10 : from; };
  caster = StartFrom(caster, Facing({caster.x, 4 * caster.y / 3}, {aim.x, 4 * aim.y / 3}));
  const Pos s{step(caster.x, aim.x), step(caster.y, aim.y)};
  const int f = Facing({s.x, 4 * s.y / 3}, {aim.x, 4 * aim.y / 3});
  const double dist = std::sqrt(double((s.x - aim.x) * (s.x - aim.x) + (s.y - aim.y) * (s.y - aim.y)));
  const int layers = int(dist) >> 5;
  if (layers <= 0) return {};
  const int fx = -kSin[f], fy = kSin[(f + 4) % 16];  // forward, thousandths
  const int sx = -fy, sy = fx;                       // to one side
  const auto corner = [&](int fwd1, int side1, int fwd2, int side2, int dir) {
    return Pos{s.x + layers * (fwd1 * fx + dir * side1 * sx) / 1000 + layers * (fwd2 * fx + dir * side2 * sx) / 1000,
               s.y + layers * (fwd1 * fy + dir * side1 * sy) / 1000 + layers * (fwd2 * fy + dir * side2 * sy) / 1000};
  };
  return {s, corner(32, 14, 50, 23, 1), corner(32, 14, 0, 73, -1)};
}

// The area of `row` cast by a creature at `caster` at `aim` (a point, or the feet of the creature it is aimed at).
// facing: the caster's, 0..15 (it does not turn for a spell on itself).
inline Area AreaOf(const AreaRow& row, Pos caster, Pos aim, int caster_level, int facing = 0) {
  Area a;
  a.who = row.who, a.only = row.only, a.sight = row.sight;
  Pos at = row.centre == Centre::Caster ? caster : aim;
  if (row.projectile == 222 || row.projectile == 266) {  // Pacify and the Globe start in front of the caster
    const Pos s = StartFrom(caster, facing);
    const int dx = caster.x / 16 - s.x / 16, dy = caster.y / 12 - s.y / 12;
    if (dx * dx + dy * dy > 2) at = s;  // a start this near the target (itself) is dropped (PSTGameAnimatingObject::Fire, lin 2C7BA0)
  }
  if (row.projectile == 300) at.y += 22;  // Rune of Torment: the middle of the rune, measured
  if (row.projectile == 239 || row.projectile == 280 || row.projectile == 233) at.y -= 30;  // these burst 30 px up from where they were sent
  const int r = RadiusAt(row, caster_level);
  switch (row.shape) {
    case Shape::Circle: a.circles.push_back({at, r}); break;
    case Shape::Cone: a.poly = ConeOf(caster, aim); break;
    case Shape::Meteors: {  // CPsSpellElysiumsFires::X_OFFSET / Y_OFFSET (lin BFB1A0 / BFB180)
      static constexpr int kX[8] = {0, 120, 240, 120, 0, -120, -240, -120}, kY[8] = {-150, -75, 0, 75, 150, 75, 0, -75};
      for (int i = 0; i < 8; ++i) a.circles.push_back({{at.x + kX[i], at.y + kY[i]}, r});
      break;
    }
  }
  return a;
}

// The .PRO name of a projectile in PROJECTL.IDS ("189 NTOKEN // ..": the ids count from 0, the headers from 1).
inline std::string ProjectileName(const std::string& ids, int projectile) {
  for (size_t i = 0; i < ids.size();) {
    size_t e = ids.find('\n', i);
    if (e == std::string::npos) e = ids.size();
    char* end = nullptr;
    const std::string line = ids.substr(i, e - i);
    const long n = std::strtol(line.c_str(), &end, 0);
    if (end != line.c_str() && n == projectile - 1) {
      while (*end == ' ' || *end == '\t') ++end;
      std::string name;
      while (*end > ' ' && *end != '/') name += *end++;
      return name;
    }
    i = e + 1;
  }
  return "";
}

// CProjectile .PRO file (type 3, area) for a projectile the engine has no class of its own for: explosion size +0x206, flags
// +0x200 (0x40 not everyone: foes, with 0x80 friends instead). Cones (0x800) are left out: no PST spell of that kind is used.
inline bool AreaFromPro(const std::vector<uint8_t>& d, AreaRow* out) {
  if (d.size() < 0x218 || d[0] != 'P' || d[1] != 'R' || d[2] != 'O') return false;
  const auto u16 = [&](size_t o) { return d[o] | d[o + 1] << 8; };
  const int flags = u16(0x200), r = u16(0x206);
  if (u16(8) != 3 || (flags & 0x800) || r < 16) return false;
  *out = AreaRow{0, Shape::Circle, Centre::Aim, !(flags & 0x40) ? Who::Everyone : flags & 0x80 ? Who::Friends : Who::Foes, r, 0, 0, 0, kAny, true, "PRO"};
  return true;
}

struct Creature {
  uint8_t ea = 0;       // EA.IDS
  uint8_t general = 0;  // GENERAL.IDS (4 undead)
  bool self = false;    // the caster
  uint8_t gender = 1;   // GENDER.IDS (1 male)
  int intelligence = 10;
};
// Whether the spell takes this creature when it stands inside. A hostile caster's sides are swapped, as the engine does.
inline bool Takes(Who who, uint8_t only, uint8_t caster_ea, const Creature& c) {
  constexpr int kGoodCutoff = 30, kEvilCutoff = 200;
  if ((only & kUndeadOnly) && c.general != 4) return false;
  if ((only & kLivingOnly) && c.general == 4) return false;
  if ((only & kNotSelf) && c.self) return false;
  if ((only & kMenWithWits) && (c.gender != 1 || c.intelligence <= 4)) return false;
  const bool friendly = caster_ea < kEvilCutoff;
  switch (who) {
    case Who::Nobody: return false;
    case Who::Everyone: return true;
    case Who::Friends: return caster_ea <= kGoodCutoff ? c.ea <= kGoodCutoff : c.ea > kGoodCutoff;
    case Who::Foes: return friendly ? c.ea >= kEvilCutoff : c.ea <= kGoodCutoff;
    case Who::NotFriends: return caster_ea <= kGoodCutoff ? c.ea > kGoodCutoff : c.ea <= kGoodCutoff;
  }
  return false;
}
// It is there to help those it takes: the area is drawn in the calm colour.
inline bool Helps(const Area& a) { return a.who == Who::Friends || (a.only & kFriendsGain); }

}  // namespace pstf::spellarea
