// SPDX-License-Identifier: GPL-2.0-or-later
// The party that plays itself ([tbc] auto_party): what a good player would do with this turn. Pure: the catalogue of
// abilities and the scoring, no engine calls (party_ai.inl reads the fight into a View and gives the order).
// Every option is worth the hit points it is expected to save the party ("a foe that would have dealt 12 more damage
// dies: 12"), so an attack, a heal, a buff and a disable compare directly. docs/PARTY_AI.md explains the numbers.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace pstf::tbc::ai {

// --- the catalogue ------------------------------------------------------------------------------------------------
enum class Role : uint8_t {
  Damage,     // base + per_level hit points off each target
  Disable,    // the target loses its turns for the rounds
  Hinder,     // the target's attacks lose `base` of their worth (0..1) for the rounds
  ArmorTo,    // armour class becomes `base` (when that is better)
  ArmorBy,    // armour class improves by `base`
  Attack,     // to hit and damage improve by `base`
  Swings,     // attacks per round times `base`
  Absorb,     // takes `base` damage for its bearer
  Heal,       // base + per_level
  Revive,
};
enum class Who : uint8_t { Foe, Foes, Everyone, Self, Ally, Allies };  // Foes / Allies / Everyone: in `radius` round the aim
enum class Save : uint8_t { None, Half, Negates };
enum class Element : uint8_t { Magic, Fire, Cold, Electric, Acid, Weapon };
enum class Living : uint8_t { Any, LivingOnly, UndeadOnly };
struct Ability {
  const char* res;
  Role role;
  Who who;
  int level;           // spell level: what it costs to spend it
  double base, per_level;
  int level_cap;       // per_level counts up to this caster level
  Save save;
  Element element;
  int radius;          // pixels, 16 to the foot
  double rounds, rounds_per_level;
  Living living;
  int most;            // targets at most (0 = everyone in the area)
};
// From the SPL files and the descriptions (docs/SPELL_TEST_PLAN.md 3, docs/SPELL_AREAS.md). A spell that is not here is
// never cast: Identify, Friends, Knock and the like, and the ones that hurt more than they help (Fist of Iron stops
// casting, Antimagic Shell too, Blood Bridge takes the caster's own blood).
inline const std::vector<Ability>& Catalogue() {
  using R = Role;
  using W = Who;
  using S = Save;
  using E = Element;
  using L = Living;
  static const std::vector<Ability> k = {
      // damage, one foe
      {"SPWI107", R::Damage, W::Foe, 1, 1.75, 1.75, 9, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"SPWI121", R::Damage, W::Foe, 1, 2.25, 2.25, 9, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"SPWI116", R::Damage, W::Foe, 1, 1.25, 1.25, 9, S::None, E::Fire, 0, 0, 0, L::Any, 0},
      {"SPWI101", R::Damage, W::Foe, 1, 1, 1.4, 12, S::Negates, E::Magic, 0, 0, 0, L::Any, 0},
      {"SPWI201", R::Damage, W::Foe, 2, 5, 1.2, 15, S::None, E::Acid, 0, 0, 0, L::Any, 0},
      {"SPWI202", R::Damage, W::Foe, 2, 10, 0, 0, S::None, E::Weapon, 0, 0, 0, L::Any, 0},
      {"SPWI218", R::Damage, W::Foe, 2, 5, 0, 0, S::None, E::Fire, 0, 0, 0, L::Any, 0},
      {"SPWI305", R::Damage, W::Foe, 3, 0, 4, 10, S::None, E::Fire, 0, 0, 0, L::Any, 0},
      {"SPWI309", R::Damage, W::Foe, 3, 0, 1.75, 12, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"SPWI310", R::Damage, W::Foe, 3, 10, 0, 0, S::Negates, E::Weapon, 0, 0, 0, L::Any, 0},
      {"SPPR204", R::Damage, W::Foe, 2, 0, 2.6, 12, S::Half, E::Weapon, 0, 0, 0, L::Any, 0},
      {"SPWI803", R::Damage, W::Foe, 8, 60, 0, 0, S::Half, E::Magic, 0, 0, 0, L::Any, 0},
      {"SPWI807", R::Damage, W::Foe, 8, 60, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"SPWI909", R::Damage, W::Foe, 9, 120, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"SPWI912", R::Damage, W::Foe, 9, 90, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"SPIN102", R::Damage, W::Foe, 1, 0, 2.5, 30, S::None, E::Weapon, 0, 0, 0, L::Any, 0},
      {"SPIN107", R::Damage, W::Foe, 1, 5, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      // damage, an area
      {"SPWI301", R::Damage, W::Foes, 3, 6, 0, 0, S::Half, E::Electric, 160, 0, 0, L::Any, 4},
      {"SPWI313", R::Damage, W::Foes, 3, 15, 0, 0, S::None, E::Fire, 80, 0, 0, L::Any, 0},
      {"SPWI501", R::Damage, W::Foes, 5, 7, 0, 0, S::None, E::Magic, 400, 0, 0, L::LivingOnly, 0},
      {"SPWI502", R::Damage, W::Foes, 5, 10, 2.5, 20, S::Half, E::Cold, 120, 0, 0, L::Any, 0},
      {"SPWI505", R::Damage, W::Foes, 5, 22, 0, 0, S::Half, E::Fire, 400, 0, 0, L::Any, 0},
      {"SPWI604", R::Damage, W::Foes, 6, 38, 0, 0, S::Half, E::Electric, 400, 0, 0, L::Any, 0},
      {"SPWI701", R::Damage, W::Foes, 7, 0, 3.5, 20, S::Half, E::Acid, 400, 0, 0, L::Any, 0},
      {"SPWI702", R::Damage, W::Foes, 7, 40, 0, 0, S::Half, E::Weapon, 400, 0, 0, L::Any, 0},
      {"SPWI705", R::Damage, W::Foes, 7, 36, 0, 0, S::Half, E::Cold, 400, 0, 0, L::Any, 0},
      {"SPWI802", R::Damage, W::Foes, 8, 65, 0, 0, S::Half, E::Fire, 400, 0, 0, L::Any, 0},
      {"SPWI804", R::Damage, W::Foes, 8, 60, 0, 0, S::Half, E::Fire, 400, 0, 0, L::Any, 0},
      {"SPWI901", R::Damage, W::Foes, 9, 80, 0, 0, S::None, E::Magic, 400, 0, 0, L::Any, 0},
      {"SPWI905", R::Damage, W::Foes, 9, 50, 0, 0, S::None, E::Fire, 240, 0, 0, L::Any, 0},
      {"SPWI914", R::Damage, W::Foes, 9, 65, 0, 0, S::None, E::Magic, 400, 0, 0, L::Any, 0},
      // damage, an area that hits the party too
      {"SPPR301", R::Damage, W::Everyone, 3, 9, 4.5, 25, S::Half, E::Electric, 120, 0, 0, L::Any, 0},
      {"SPWI207", R::Damage, W::Everyone, 2, 2.5, 2.5, 11, S::None, E::Cold, 60, 0, 0, L::Any, 0},
      {"SPWI405", R::Damage, W::Everyone, 4, 2, 2.2, 25, S::None, E::Magic, 72, 0, 0, L::Any, 0},
      {"SPWI410", R::Damage, W::Everyone, 4, 2, 1.8, 25, S::None, E::Fire, 72, 0, 0, L::Any, 0},
      {"SPWI506", R::Damage, W::Everyone, 5, 21, 0, 0, S::Half, E::Fire, 360, 0, 0, L::Any, 0},
      {"SPWI902", R::Damage, W::Everyone, 9, 45, 0, 0, S::None, E::Fire, 120, 0, 0, L::Any, 0},
      // foes out of the fight
      {"SPWI213", R::Disable, W::Foes, 2, 0, 0, 0, S::Negates, E::Magic, 360, 6, 0, L::LivingOnly, 0},
      {"SPWI217", R::Disable, W::Foes, 2, 0, 0, 0, S::Negates, E::Magic, 360, 6, 0, L::LivingOnly, 0},
      {"SPWI108", R::Disable, W::Foes, 1, 0, 0, 0, S::Negates, E::Magic, 480, 4, 0, L::LivingOnly, 4},
      {"SPWI307", R::Disable, W::Foes, 3, 0, 0, 0, S::Negates, E::Magic, 360, 5, 1, L::UndeadOnly, 3},
      {"SPWI308", R::Disable, W::Foes, 3, 0, 0, 0, S::Negates, E::Magic, 400, 1.5, 0, L::LivingOnly, 0},
      {"SPWI401", R::Disable, W::Foes, 4, 0, 0, 0, S::Negates, E::Magic, 360, 5, 0, L::Any, 0},
      {"SPWI402", R::Disable, W::Foes, 4, 0, 0, 0, S::Negates, E::Magic, 480, 3, 0.2, L::Any, 0},
      {"SPWI603", R::Disable, W::Foes, 6, 0, 0, 0, S::Negates, E::Magic, 400, 4, 0, L::Any, 0},
      {"SPWI805", R::Disable, W::Foes, 8, 0, 0, 0, S::None, E::Magic, 180, 4, 0, L::Any, 0},
      // foes made worse
      {"SPWI115", R::Hinder, W::Foe, 1, 0.45, 0, 0, S::Negates, E::Magic, 0, 12, 0, L::Any, 0},
      {"SPWI120", R::Hinder, W::Foe, 1, 0.45, 0, 0, S::Negates, E::Magic, 0, 6, 0, L::Any, 0},
      {"SPIN101", R::Hinder, W::Foe, 1, 0.4, 0, 0, S::Negates, E::Magic, 0, 2, 2, L::LivingOnly, 0},
      {"SPWI212", R::Hinder, W::Foes, 2, 0.35, 0, 0, S::None, E::Magic, 100, 3, 0, L::Any, 0},
      {"SPPR103", R::Hinder, W::Foes, 1, 0.1, 0, 0, S::None, E::Magic, 600, 6, 0, L::Any, 0},
      {"SPWI117", R::Hinder, W::Foes, 1, 0.1, 0, 0, S::None, E::Magic, 600, 6, 0, L::Any, 0},
      // the party made better
      {"SPWI119", R::ArmorTo, W::Ally, 1, 2, 0, 0, S::None, E::Magic, 0, 0, 2.4, L::Any, 0},
      {"SPWI111", R::ArmorTo, W::Ally, 1, 3, 0, 0, S::None, E::Magic, 0, 12, 0, L::Any, 0},
      {"SPWI102", R::ArmorTo, W::Ally, 1, 6, 0, 0, S::None, E::Magic, 0, 12, 0, L::Any, 0},
      {"SPWI216", R::ArmorBy, W::Self, 2, 3, 0, 0, S::None, E::Magic, 0, 3, 1, L::Any, 0},
      {"SPWI408", R::ArmorBy, W::Ally, 4, 4, 0, 0, S::None, E::Magic, 0, 4, 2, L::Any, 0},
      {"SPWI704", R::ArmorBy, W::Self, 7, 15, 0, 0, S::None, E::Magic, 0, 10, 1, L::Any, 0},
      {"SPWI304", R::Absorb, W::Self, 3, 7.5, 1, 30, S::None, E::Magic, 0, 20, 0, L::Any, 0},
      {"SPWI203", R::Absorb, W::Self, 2, 6, 0, 0, S::None, E::Magic, 0, 4, 0, L::Any, 0},
      {"SPWI209", R::Absorb, W::Self, 2, 6, 0, 0, S::None, E::Magic, 0, 4, 0, L::Any, 0},
      {"SPWI219", R::Attack, W::Ally, 2, 1.5, 0, 0, S::None, E::Magic, 0, 30, 0, L::Any, 0},
      {"SPWI211", R::Attack, W::Ally, 2, 1.2, 0, 0, S::None, E::Magic, 0, 30, 0, L::Any, 0},
      {"SPWI406", R::Attack, W::Ally, 4, 4, 0, 0, S::None, E::Magic, 0, 30, 0, L::Any, 0},
      {"SPWI214", R::Attack, W::Ally, 2, 2.5, 0, 0, S::None, E::Magic, 0, 0, 1, L::Any, 0},
      {"SPWI311", R::Attack, W::Ally, 3, 1.5, 0, 0, S::None, E::Magic, 0, 8, 0, L::Any, 0},
      {"SPWI504", R::Swings, W::Ally, 5, 2, 0, 0, S::None, E::Magic, 0, 12, 0, L::Any, 0},
      {"SPPR101", R::Attack, W::Allies, 1, 0.7, 0, 0, S::None, E::Magic, 600, 6, 0, L::Any, 0},
      {"SPWI118", R::Attack, W::Allies, 1, 0.7, 0, 0, S::None, E::Magic, 600, 6, 0, L::Any, 0},
      {"SPPR303", R::Attack, W::Allies, 3, 1.5, 0, 0, S::None, E::Magic, 720, 0, 1, L::Any, 0},
      {"SPPR201", R::Attack, W::Ally, 2, 0.8, 0, 0, S::None, E::Magic, 0, 2, 2, L::Any, 0},
      // healing
      {"SPPR102", R::Heal, W::Ally, 1, 8, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"SPPR202", R::Heal, W::Ally, 2, 11, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"SPPR401", R::Heal, W::Ally, 4, 17, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"SPPR501", R::Heal, W::Ally, 5, 27, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"SPPR601", R::Heal, W::Ally, 6, 200, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"SPIN108", R::Revive, W::Ally, 2, 0, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"SPPR502", R::Revive, W::Ally, 5, 0, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      // items with an effect of their own (one that casts a spell counts as that spell)
      {"CLOTCHRM", R::Heal, W::Ally, 0, 9, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"BLOOCHRM", R::Heal, W::Ally, 1, 18, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"HEARCHRM", R::Heal, W::Ally, 2, 27, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"DLEGACY2", R::Heal, W::Ally, 2, 33, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"MASLOW", R::Heal, W::Ally, 0, 9, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"NEEDLE", R::Heal, W::Ally, 0, 6, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"BANDAGE", R::Heal, W::Ally, 0, 3, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"BLOODFLY", R::Heal, W::Ally, 0, 3, 0, 0, S::None, E::Magic, 0, 0, 0, L::Any, 0},
      {"BONECHRM", R::ArmorBy, W::Self, 0, 2, 0, 0, S::None, E::Magic, 0, 24, 0, L::Any, 0},
      {"ROCHCHRM", R::ArmorBy, W::Self, 0, 4, 0, 0, S::None, E::Magic, 0, 24, 0, L::Any, 0},
      {"MIRIMAG", R::Absorb, W::Self, 1, 14, 0, 0, S::None, E::Magic, 0, 24, 0, L::Any, 0},
      {"NTOKEN", R::Disable, W::Foe, 1, 0, 0, 0, S::None, E::Magic, 0, 4, 0, L::Any, 0},
  };
  return k;
}
// Death variables of those who take their followers with them (0208ATAK.BCS, 0209SKLD.BCS: Dead("Strahan") -> Kill(Myself)).
inline bool IsMaster(std::string name) {
  for (char& c : name) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
  return name == "strahan";
}
inline const Ability* Find(const std::string& res) {
  for (const Ability& a : Catalogue())
    if (res == a.res) return &a;
  return nullptr;
}
inline double Amount(const Ability& a, int level) {
  return a.base + a.per_level * (a.level_cap > 0 ? std::min(level, a.level_cap) : level);
}
inline double Rounds(const Ability& a, int level) { return a.rounds + a.rounds_per_level * level; }

// --- the fight as it stands ---------------------------------------------------------------------------------------
struct Unit {
  int32_t id = -1;
  bool ally = false, alive = true, undead = false;
  bool helpless = false;   // it loses its turns already (stunned, held, asleep, panicked, knocked down)
  bool hindered = false;   // blinded or taunted already
  bool seen = true;        // the one whose turn it is can aim at it
  int x = 0, y = 0;
  int hp = 1, max_hp = 1;
  int ac = 10, thac0 = 20;
  double apr = 1;          // swings per round
  double dmg = 4;          // average damage of a swing that hits
  double spell_dmg = 0;    // average damage per round of the spells it still has
  bool ranged = false;
  bool holds = false;      // its hits can paralyse or stun
  bool vital = false;      // the fight is lost with it: the Nameless One
  bool master = false;     // the other foes fall when it dies: Strahan and the dead he raised
  double dealt = 0;        // damage per round it has really done in this fight, 0 = not known yet
  int save_death = 14, save_spell = 14;
  int resist_magic = 0;    // percent, whole spells
  int resist[6] = {};      // percent, by Element
  double gap_ft = 0;       // from the one whose turn it is, straight
  std::vector<std::string> active;  // spells and items at work on it
  bool Has(const char* res) const {
    for (const auto& a : active)
      if (a == res) return true;
    return false;
  }
};
struct Known {
  const Ability* ability = nullptr;
  std::string res;     // the spell, or the item
  int level = 1;       // caster level
  int slot = -1;       // an item's slot, -1 = a spell
  int left = 1;        // uses left
};
struct View {
  std::vector<Unit> units;
  int me = 0;                 // index in units
  std::vector<Known> known;
  int swings = 1;             // this turn
  bool may_trip = false, may_block = false;
  double move_ft = 31;
  std::vector<int> needs;     // per unit: the lowest d20 that hits it (0 = not known)
  int idle_rounds = 0;        // rounds in which no foe came nearer or attacked
};

enum class Kind : uint8_t { Attack, Trip, Block, Hold, Use };
struct Option {
  Kind kind = Kind::Hold;
  int target = -1;     // index in units
  int known = -1;      // index in known
  double value = 0;
  bool closes = false;  // walks as far as it gets this turn (nobody in reach)
  std::string why;
};

inline double HitChance(int thac0, int ac) { return std::clamp((21.0 - (thac0 - ac)) / 20.0, 0.05, 0.95); }
inline double SaveFails(int save) { return std::clamp((save - 1) / 20.0, 0.0, 1.0); }
inline double PxGap(const Unit& a, const Unit& b) {
  const double dx = a.x - b.x, dy = (a.y - b.y) * 4.0 / 3.0;
  return std::sqrt(dx * dx + dy * dy);
}

// What the fight needs to know once per turn.
struct Reckoning {
  std::vector<double> threat;    // per foe: damage it deals the party per round
  std::vector<double> incoming;  // per ally: damage per round it should expect
  double party_dpr = 1, foe_hp = 0, rounds = 1, danger = 0;
};
constexpr double kHeldCost = 4;          // hit points: a friend who stands there held, half the time saved
constexpr double kReachNextTurnFt = 36;  // a foe this near can hit on its next turn

inline Reckoning Reckon(const View& v) {
  Reckoning r;
  r.threat.assign(v.units.size(), 0);
  r.incoming.assign(v.units.size(), 0);
  double ac = 0, foe_ac = 0, party_hp = 0;
  int allies = 0, foes = 0;
  for (const Unit& u : v.units) {
    if (!u.alive) continue;
    if (u.ally) ac += u.ac, party_hp += u.hp, ++allies;
    else foe_ac += u.ac, r.foe_hp += u.hp, ++foes;
  }
  if (!allies || !foes) return r;
  ac /= allies, foe_ac /= foes;
  r.party_dpr = 0;
  for (const Unit& u : v.units)
    if (u.alive && u.ally && !u.helpless) r.party_dpr += u.apr * u.dmg * HitChance(u.thac0, static_cast<int>(foe_ac)) + 0.5 * u.spell_dmg;
  r.party_dpr = std::max(1.0, r.party_dpr);
  r.rounds = std::clamp(r.foe_hp / r.party_dpr, 1.0, 8.0);
  double total = 0;
  for (size_t f = 0; f < v.units.size(); ++f) {
    const Unit& u = v.units[f];
    if (!u.alive || u.ally) continue;
    // whom it goes for: mostly the nearest
    int near = -1;
    for (size_t i = 0; i < v.units.size(); ++i)
      if (v.units[i].alive && v.units[i].ally && (near < 0 || PxGap(u, v.units[i]) < PxGap(u, v.units[near]))) near = static_cast<int>(i);
    const double swing = u.apr * (u.dmg + (u.holds ? kHeldCost : 0));
    r.threat[f] = std::max(u.spell_dmg, swing * HitChance(u.thac0, static_cast<int>(ac)));
    const double k = u.dealt > r.threat[f] ? (u.dealt + r.threat[f]) / 2 / std::max(0.5, r.threat[f]) : 1.0;  // it hits harder than it looks
    r.threat[f] = std::max(0.5, r.threat[f] * k);
    total += r.threat[f];
    if (u.helpless) continue;
    for (size_t i = 0; i < v.units.size(); ++i) {
      const Unit& a = v.units[i];
      if (!a.alive || !a.ally) continue;
      const double share = static_cast<int>(i) == near ? 0.7 + 0.3 / allies : 0.3 / allies;
      const bool far = !u.ranged && PxGap(u, a) / 16.0 > kReachNextTurnFt;
      r.incoming[i] += share * k * std::max(u.spell_dmg, (far ? 0.25 : 1.0) * swing * HitChance(u.thac0, a.ac));
    }
  }
  for (size_t f = 0; f < v.units.size(); ++f)  // the others go with it
    if (v.units[f].master && v.units[f].alive && !v.units[f].ally) r.threat[f] = total;
  r.danger = std::clamp(total * r.rounds * 0.6 / std::max(1.0, party_hp), 0.0, 2.0);
  return r;
}

// Hit points off foe `f`, in hit points saved: its threat goes with it. Killing it now counts most, so the party's blows
// land on the same foe; damage beyond what it has left counts for nothing.
inline double WorthOfDamage(const Unit& u, double threat, double rounds, double dmg, double p_kill) {
  const double done = std::min(dmg, static_cast<double>(u.hp));
  const double left = std::max(1.0, std::min(rounds, 5.0));
  return done / std::max(1, u.hp) * threat * left * 0.7 + p_kill * threat * left * 0.6 + done * 0.35;
}
// One swing's or spell's chance to bring it down: damage `d` on average, spread about half to one and a half times.
inline double KillChance(int hp, double d) {
  if (d <= 0) return 0;
  return std::clamp((1.5 * d - hp) / d + 0.05, 0.0, 1.0);
}
inline double Taken(const Unit& u, const Ability& a) {
  const double el = 1.0 - std::clamp(u.resist[static_cast<int>(a.element)], -100, 100) / 100.0;
  const double mr = a.element == Element::Weapon ? 1.0 : 1.0 - std::clamp(u.resist_magic, 0, 100) / 100.0;
  const double s = a.save == Save::None ? 1.0 : a.save == Save::Negates ? SaveFails(u.save_spell) : 0.5 + 0.5 * SaveFails(u.save_spell);
  return el * mr * s;
}
inline bool Affects(const Unit& u, const Ability& a) {
  return a.living == Living::Any || (a.living == Living::UndeadOnly) == u.undead;
}
// Being down is worse than the hit points: its turns are lost and it has to be raised.
inline double WorthOfHealing(const Unit& u, double incoming, double amount) {
  const double real = std::min(amount, static_cast<double>(u.max_hp - u.hp));
  if (real <= 0) return 0;
  const double after = u.hp - incoming * 1.6;       // a bad round
  const double frac = static_cast<double>(u.hp) / std::max(1, u.max_hp);
  double k = after <= 0 ? 2.2 : frac < 0.4 ? 1.1 : frac < 0.6 ? 0.6 : 0.12;
  if (after <= 0 && u.hp + real <= incoming * 0.8) k = 1.0;  // it goes down all the same
  if (u.vital && (after <= 0 || frac < 0.5)) k *= 2;
  return real * k;
}

inline void Consider(std::vector<Option>* out, Option o) {
  if (o.value > 0.05) out->push_back(std::move(o));
}

// Everything it could do this turn, the best first. `closes`: the engine side checks the way there (walks, attacks of
// opportunity) and takes the first one that works.
inline std::vector<Option> Plan(const View& v) {
  std::vector<Option> out;
  const Unit& me = v.units[static_cast<size_t>(v.me)];
  const Reckoning r = Reckon(v);
  const auto N = static_cast<int>(v.units.size());
  // --- swords
  for (int f = 0; f < N; ++f) {
    const Unit& u = v.units[static_cast<size_t>(f)];
    if (u.ally || !u.alive || !u.seen) continue;
    const int need = v.needs.size() > static_cast<size_t>(f) && v.needs[static_cast<size_t>(f)] > 0
                         ? v.needs[static_cast<size_t>(f)] : me.thac0 - u.ac;
    const double p = std::clamp((21.0 - need) / 20.0, 0.05, 1.0);
    const double weapon = 1.0 - std::clamp(u.resist[static_cast<int>(Element::Weapon)], -100, 100) / 100.0;
    const double each = me.dmg * weapon;
    const double one = p * KillChance(u.hp, each);
    const double all = p * v.swings * KillChance(u.hp, each * std::max(1.0, p * v.swings));
    Option o;
    o.kind = Kind::Attack, o.target = f;
    o.value = WorthOfDamage(u, r.threat[static_cast<size_t>(f)], r.rounds, p * v.swings * each, std::min(1.0, std::max(one, all)));
    o.why = "hits on " + std::to_string(need);
    Consider(&out, o);
    if (v.may_trip && !u.helpless) {
      // Its next turn is gone, and everyone hits it 4 easier until then; the swing itself does no damage.
      const double down = std::clamp((21.0 - (need + 2)) / 20.0, 0.05, 1.0) * SaveFails(u.save_death);
      double help = 0;
      for (const Unit& a : v.units)
        if (a.ally && a.alive && !a.helpless && a.id != me.id && PxGap(a, u) / 16.0 <= kReachNextTurnFt) help += 0.2 * a.apr * a.dmg;
      const double hp_worth = WorthOfDamage(u, r.threat[static_cast<size_t>(f)], r.rounds, 1, 0);
      o.kind = Kind::Trip;
      o.value = down * (r.threat[static_cast<size_t>(f)] + std::min(help, static_cast<double>(u.hp)) * hp_worth);
      if (v.swings > 1)  // the other swings land as usual, easier if it is down
        o.value += WorthOfDamage(u, r.threat[static_cast<size_t>(f)], r.rounds, (p + 0.2 * down) * (v.swings - 1) * each, 0);
      o.why = "down " + std::to_string(static_cast<int>(100 * down)) + "%";
      Consider(&out, o);
    }
  }
  // --- shield and patience
  {
    int melee = 0;
    bool beside = false;  // one stands next to it already: nothing to wait for
    double blow = 0;
    for (int f = 0; f < N; ++f) {
      const Unit& u = v.units[static_cast<size_t>(f)];
      if (u.ally || !u.alive || u.helpless || u.ranged || u.gap_ft > kReachNextTurnFt) continue;
      ++melee;
      beside = beside || u.gap_ft < 9;
      blow = std::max(blow, u.dmg * HitChance(u.thac0, me.ac));
    }
    if (v.may_block && melee) {
      const double stop = std::clamp((21.0 - (me.thac0 - 4)) / 20.0, 0.05, 0.95) * 0.7;
      Option o;
      o.kind = Kind::Block;
      o.value = std::min(v.swings, melee) * stop * blow * (me.hp <= r.incoming[static_cast<size_t>(v.me)] * 1.6 ? 2.0 : 1.0);
      o.why = std::to_string(melee) + " could swing";
      Consider(&out, o);
    }
    Option o;  // let them come: the one who walks up gives away the first blow
    o.kind = Kind::Hold;
    o.value = v.idle_rounds > 0 || beside ? 0.06 : 0.6;
    o.why = "lets them come";
    Consider(&out, o);
  }
  // --- spells, abilities, items
  for (size_t k = 0; k < v.known.size(); ++k) {
    const Known& w = v.known[k];
    if (!w.ability || w.left <= 0) continue;
    const Ability& a = *w.ability;
    const double amount = Amount(a, w.level), last = std::min(Rounds(a, w.level), r.rounds);
    // A strong spell is kept for a fight that needs it; the last charge of an item counts a little more.
    const double cost = (0.4 + 0.5 * a.level) * std::max(0.15, 1.0 - r.danger) + (w.slot >= 0 && w.left == 1 ? 0.3 : 0.0);
    const bool foe_aim = a.who == Who::Foe || a.who == Who::Foes || a.who == Who::Everyone;
    if (foe_aim) {
      for (int f = 0; f < N; ++f) {
        const Unit& u = v.units[static_cast<size_t>(f)];
        if (u.ally || !u.alive || !u.seen || !Affects(u, a)) continue;
        double val = 0;
        int hit = 0;
        for (int i = 0; i < N; ++i) {
          const Unit& t = v.units[static_cast<size_t>(i)];
          if (!t.alive || !Affects(t, a)) continue;
          if (i != f && (a.who == Who::Foe || PxGap(u, t) > a.radius)) continue;
          if (t.ally && a.who != Who::Everyone) continue;
          if (!t.ally && a.most && hit >= a.most) continue;
          const double part = Taken(t, a);
          const double th = r.threat[static_cast<size_t>(i)];
          if (t.ally) {
            const double d = amount * part;
            val -= 2.0 * std::min(d, static_cast<double>(t.hp)) + (d >= t.hp * 0.8 ? 25 : 0);  // its own friends: never for a small gain
            continue;
          }
          ++hit;
          if (a.role == Role::Damage) {
            const double d = amount * (a.save == Save::Negates ? 1.0 : part);
            const double p = a.save == Save::Negates ? part : 1.0;
            val += p * WorthOfDamage(t, th, r.rounds, d, KillChance(t.hp, d));
          } else if (!t.helpless && !t.Has(a.res)) {
            // One that dies this round anyway is not worth a spell.
            const double lives = std::clamp(t.hp / r.party_dpr, 0.3, last);
            if (a.role == Role::Disable) val += part * (th * std::min(last, lives + 1) + 0.15 * r.party_dpr);
            else if (!t.hindered) val += part * a.base * th * lives;
          }
        }
        if (val <= 0) continue;
        Option o;
        o.kind = Kind::Use, o.target = f, o.known = static_cast<int>(k), o.value = val - cost;
        o.why = std::to_string(hit) + (hit == 1 ? " foe" : " foes");
        Consider(&out, o);
      }
      continue;
    }
    double party_wide = 0;
    for (int i = 0; i < N; ++i) {
      const Unit& t = v.units[static_cast<size_t>(i)];
      if (!t.ally) continue;
      if (a.who == Who::Self && i != v.me) continue;
      const double in = r.incoming[static_cast<size_t>(i)];
      double val = 0;
      std::string why;
      if (a.role == Role::Revive) {
        if (t.alive) continue;
        val = 4 + t.apr * t.dmg * 0.5 * std::min(r.rounds, 5.0);  // up again with few hit points, but it draws and deals blows
        why = "is down";
      } else if (!t.alive) {
        continue;
      } else if (a.role == Role::Heal) {
        val = WorthOfHealing(t, in, amount);
        why = std::to_string(t.hp) + "/" + std::to_string(t.max_hp);
      } else {
        if (t.Has(a.res) || t.Has(w.res.c_str())) continue;
        const double kept = std::max(0.0, last - 0.5);
        const double dpr = t.helpless ? 0 : t.apr * t.dmg * 0.5;
        // Nobody can be saved from more damage than they would live to take.
        const double would = std::min(in * kept, t.hp * (t.vital ? 1.6 : 1.2));
        if (a.role == Role::ArmorTo || a.role == Role::ArmorBy) {
          const double better = a.role == Role::ArmorTo ? t.ac - a.base : a.base;
          if (better <= 0) continue;
          double saved = 0;  // the same foes against the new armour
          for (int f = 0; f < N; ++f) {
            const Unit& u = v.units[static_cast<size_t>(f)];
            if (u.ally || !u.alive || u.helpless) continue;
            const double was = HitChance(u.thac0, t.ac), now = HitChance(u.thac0, t.ac - static_cast<int>(better));
            saved += std::max(0.0, (was - now) / was);
          }
          int n = 0;
          for (const Unit& u : v.units) n += !u.ally && u.alive && !u.helpless;
          val = n ? saved / n * would : 0;
        } else if (a.role == Role::Absorb) {
          val = std::min(amount, would) * 0.8;
        } else if (a.role == Role::Attack) {
          val = (0.05 * t.apr * t.dmg + 0.5 * t.apr) * amount * kept * 0.35;
        } else if (a.role == Role::Swings) {
          val = dpr * (a.base - 1) * kept * 0.8;
        }
        why = "for " + std::to_string(static_cast<int>(last + 0.5)) + " rounds";
      }
      if (a.who == Who::Allies) {
        if (PxGap(me, t) <= a.radius) party_wide += val;
        continue;
      }
      Option o;
      o.kind = Kind::Use, o.target = i, o.known = static_cast<int>(k), o.value = val - cost, o.why = why;
      Consider(&out, o);
    }
    if (a.who == Who::Allies && party_wide > 0) {
      Option o;
      o.kind = Kind::Use, o.target = v.me, o.known = static_cast<int>(k), o.value = party_wide - cost, o.why = "the whole party";
      Consider(&out, o);
    }
  }
  std::stable_sort(out.begin(), out.end(), [](const Option& a, const Option& b) { return a.value > b.value; });
  return out;
}

// The way there, asked of the engine for one option at a time.
struct Way {
  bool reached = false;   // there is one at all
  bool now = false;       // within this turn's movement
  int provokes = 0;       // foes that swing at it as it goes
};
// The option's value with its way counted in. An attack that only closes in this turn: worth it against those who shoot
// or cast, or when nobody comes; else the foe that walks up gives us the first blow.
inline double WithWay(const View& v, const Option& o, const Way& w) {
  if (o.kind == Kind::Block || o.kind == Kind::Hold) return o.value;
  if (!w.reached) return -1;
  const Unit& me = v.units[static_cast<size_t>(v.me)];
  double val = o.value;
  if (w.provokes) {
    double blow = 0;
    for (const Unit& u : v.units)
      if (!u.ally && u.alive) blow = std::max(blow, u.dmg * HitChance(u.thac0, me.ac));
    val -= w.provokes * blow * (me.hp <= blow * 2 ? 2.5 : 1.0);
  }
  if (w.now) return val;
  if (o.kind == Kind::Use) return -1;  // out of range this turn: another option
  const Unit& t = v.units[static_cast<size_t>(o.target)];
  const bool shoots = t.ranged || t.spell_dmg > 0 || t.master;
  return val * (v.idle_rounds > 0 ? 0.6 : shoots ? 0.45 : 0.08);
}

}  // namespace pstf::tbc::ai
