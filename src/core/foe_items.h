// SPDX-License-Identifier: GPL-2.0-or-later
// [gameplay] enemy_items: people who fight the party carry the Planes' consumables and use them. Pure rules and the table;
// both options windows draw it from here, the engine side is modules/gameplay/foe_items_module.cpp.
//
// The idea (enemies get such things by class and level when they appear, use up the same stock the player could find, and
// most of what they leave can't be picked up) is from "Potions for NPC" in Sword Coast Stratagems by DavidW
// (gibberlings3.github.io/Documentation/readmes/readme-stratagems.html). No code or table of it is used here.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/text_en.h"

namespace pstf::foe {

inline constexpr const char* kKeyOn = "gameplay.enemy_items";
inline constexpr const char* kKeyChance = "gameplay.enemy_items_chance";    // percent of the table's chances, 10..200
inline constexpr const char* kKeyRecover = "gameplay.enemy_items_recover";  // percent of the leftovers the party can take
inline constexpr int kDefaultRecover = 25;

// ---- who ----
// GENERAL.IDS 1 HUMANOID, 8 GOOD, 9 BAD. Not 2 ANIMAL, 3 DEAD, 4 UNDEAD, 255 MONSTER.
constexpr bool IsPersonGeneral(int general) { return general == 1 || general == 8 || general == 9; }
// RACE.IDS: human, aasimar, githyanki, githzerai, Thokola, tiefling, bariaur. Everything else (ghouls 27, wererats 69 and 70,
// fiends, modrons, constructs, dabus ..) uses nothing.
constexpr bool IsPersonRace(int race) {
  return race == 1 || race == 2 || race == 29 || race == 30 || race == 63 || race == 64 || race == 73;
}
// FACTION.IDS 2 DUSTMEN, RACE.IDS 30 GITHZERAI: their own rolls below.
constexpr int kFactionDustmen = 2;
constexpr int kRaceGithzerai = 30;
// Bodies the game's files call HUMAN (or that are somebody's own story): the Transcendent One, Trias, the incarnations, the
// Nameless One, Ignus, the Lady, Annah and Dak'kon before they join or as the fortress shows them, a glabrezu, a nupperibo,
// the worm creature, Fell, a zombie and the foundry's gears.
constexpr bool IsStoryBody(int anim) {
  switch (anim) {
    case 0xF002: case 0xF00D: case 0xF01E: case 0xF024: case 0xF027: case 0xF032: case 0xF035: case 0xF041:
    case 0xF044: case 0xF04A: case 0xF04C: case 0xF04D: case 0xF060: case 0xF061: case 0x2000:
      return true;
    default:
      return false;
  }
}
constexpr int kPlotHp = 1000;     // more hit points than this: a script keeps it alive, it isn't there to be fought
constexpr int kNoClass = 255;     // CLASS.IDS NO_CLASS: townsfolk
constexpr int kEaHostile = 200;   // EA_EVILCUTOFF
constexpr int kEaFriendly = 30;   // EA_GOODCUTOFF: the party and its allies

enum class Calling : uint8_t { Fighter, Mage, Priest };  // Fighter: anyone who relies on arms, thieves and townsfolk too
constexpr Calling CallingOf(int cls) {  // CLASS.IDS
  switch (cls) {
    case 1: case 13: case 14: return Calling::Mage;     // mage, mage-thief, cleric-mage
    case 3: case 11: case 15: return Calling::Priest;   // cleric, druid, cleric-thief
    default: return Calling::Fighter;
  }
}

struct Person {
  int general = -1, race = -1, anim = -1, cls = -1, faction = 0, ea = 0, max_hp = 0, level = 1;
  bool party = false, alive = false;
};
// Somebody who knows what a charm is for.
constexpr bool CanCarry(const Person& p) {
  return p.alive && !p.party && p.ea > kEaFriendly && IsPersonGeneral(p.general) && IsPersonRace(p.race) && !IsStoryBody(p.anim) &&
         p.max_hp > 0 && p.max_hp <= kPlotHp;
}
constexpr bool IsHostile(const Person& p) { return p.ea >= kEaHostile; }
// When the items are handed out: an enemy as soon as the party is near; someone who isn't one yet only if it has a fighting
// class (most of the game's thugs start neutral and turn on you in a dialogue). Townsfolk get them if they become enemies.
constexpr bool MayStock(const Person& p) { return CanCarry(p) && (IsHostile(p) || p.cls != kNoClass); }

// ---- what ----
enum class Group : uint8_t { Healing, Protection, MageArmor, Might, Tricks, Candies, Dustmen, Githzerai, Count };
enum class Use : uint8_t {
  Heal,    // hit points back: the user or an ally
  Ward,    // a protective spell on the user
  Might,   // Strength or Luck: the user, or an ally when the item can name one
  Bless,   // a blessing from the user on its side round it
  Foe,     // one enemy
  Area,    // an area on an enemy
  Embalm,  // an undead ally
  None,    // nothing it means to use in a fight
};
constexpr bool GroupFits(Group g, Calling c) {
  switch (g) {
    case Group::Healing: case Group::Tricks: case Group::Candies: case Group::Dustmen: case Group::Githzerai: return true;
    case Group::Protection: case Group::Might: return c == Calling::Fighter;
    case Group::MageArmor: return c == Calling::Mage;
    default: return false;
  }
}
// Dustmen and githzerai have a roll of their own, whatever their class.
inline bool GroupAllows(Group g, const Person& p) {
  if (g == Group::Dustmen) return p.faction == kFactionDustmen;
  if (g == Group::Githzerai) return p.race == kRaceGithzerai;
  return GroupFits(g, CallingOf(p.cls));
}

constexpr int kBands = 4;
constexpr int kBandFrom[kBands] = {1, 3, 6, 9};
constexpr int BandOf(int level) { return level >= 9 ? 3 : level >= 6 ? 2 : level >= 3 ? 1 : 0; }

struct Item {
  const char* res;     // ITM
  Group group;
  Use use;
  int amount;          // hit points it heals, armor class it gives
  bool ally;           // the game lets it name another creature (its target is a creature, not the user)
  int radius;          // feet: an Area item's reach round its target
  int chance[kBands];  // percent, by level
  T name, effect;      // its name, and what it does (with {0} = amount)
  const char* gives;   // the spell (or item) its effects carry: two with the same one give the same thing. "" = may be repeated
};

// One roll per group and at most one item of it: the chances of a group add up to 100 or less. The dearer the charm in the
// game's shops (Clot Charm 50 coppers, Heart 200, Bone 333, Cockroach 500), the higher the level it starts at.
// PFEJAR is EMBALM made to name a creature (the game's Jar is self-only): the same jar, so an enemy can use it on an undead.
inline constexpr Item kItems[] = {
    // Healing (everyone): the weaker things fade out as levels rise.
    {"BANDAGE", Group::Healing, Use::Heal, 3, true, 0, {20, 10, 0, 0}, T::foe_bandage, T::foe_heals, ""},
    {"BLOODFLY", Group::Healing, Use::Heal, 3, true, 0, {10, 10, 15, 5}, T::foe_bloodfly, T::foe_heals_regen, ""},
    {"NEEDLE", Group::Healing, Use::Heal, 6, true, 0, {10, 15, 5, 0}, T::foe_needle, T::foe_heals, ""},
    {"CLOTCHRM", Group::Healing, Use::Heal, 9, true, 0, {25, 40, 20, 0}, T::foe_clot, T::foe_heals, ""},
    {"BLOOCHRM", Group::Healing, Use::Heal, 18, true, 0, {0, 15, 40, 35}, T::foe_blood, T::foe_heals, ""},
    {"HEARCHRM", Group::Healing, Use::Heal, 27, true, 0, {0, 0, 15, 45}, T::foe_heart, T::foe_heals, ""},
    // Protection (not mages or priests)
    {"BONECHRM", Group::Protection, Use::Ward, 2, false, 0, {0, 10, 15, 10}, T::foe_bone, T::foe_armor, "BONECHRM"},
    {"ROCHCHRM", Group::Protection, Use::Ward, 4, false, 0, {0, 0, 5, 15}, T::foe_roach, T::foe_armor, "ROCHCHRM"},
    // Protection (mages only)
    {"C_2102", Group::MageArmor, Use::Ward, 0, false, 0, {0, 20, 15, 10}, T::foe_crunch, T::foe_casts_armor, "SPWI102"},
    // Strength and luck (not mages or priests)
    {"KNOTCHRM", Group::Might, Use::Might, 0, true, 0, {0, 10, 15, 10}, T::foe_knot, T::foe_casts_strength, "SPWI211"},
    {"C_2214", Group::Might, Use::Might, 0, false, 0, {0, 0, 5, 10}, T::foe_lucky, T::foe_casts_luck, "SPWI214"},
    // Tricks (everyone)
    {"ADDRTEAR", Group::Tricks, Use::Foe, 0, true, 0, {10, 15, 20, 25}, T::foe_adders, T::foe_casts_adders, "SPWI201"},
    {"TBCHRM", Group::Tricks, Use::Foe, 0, true, 0, {10, 15, 15, 15}, T::foe_thrice, T::foe_casts_blindness, "SPWI115"},
    {"MURK", Group::Tricks, Use::Area, 0, false, 30, {0, 5, 10, 15}, T::foe_murk, T::foe_casts_blacksphere, "SPWI401"},
    // Candies (everyone)
    {"C_1101", Group::Candies, Use::Bless, 0, false, 0, {10, 15, 15, 15}, T::foe_blessed, T::foe_casts_blessing, "SPPR101"},
    {"C_1106", Group::Candies, Use::Ward, 0, false, 0, {10, 10, 10, 10}, T::foe_holy, T::foe_casts_protection, "SPPR106"},
    {"C_1301", Group::Candies, Use::None, 0, false, 0, {5, 10, 10, 10}, T::foe_mechanus, T::foe_casts_lightning, "SPPR301"},
    {"C_2114", Group::Candies, Use::None, 0, false, 0, {10, 10, 10, 10}, T::foe_frosty, T::foe_casts_friends, "SPWI114"},
    {"C_2211", Group::Candies, Use::Might, 0, false, 0, {10, 15, 15, 15}, T::foe_quivering, T::foe_casts_strength, "SPWI211"},
    // Dustmen: what they do to the dead
    {"EMBCHRM", Group::Dustmen, Use::Embalm, 5, true, 0, {30, 35, 35, 30}, T::foe_embchrm, T::foe_embalms, "SPWI103"},
    {"PFEJAR", Group::Dustmen, Use::Embalm, 5, true, 0, {15, 20, 20, 25}, T::foe_embalm, T::foe_embalms, "SPWI103"},
    // Githzerai: their own healing powder
    {"SPICE", Group::Githzerai, Use::Heal, 8, true, 0, {30, 40, 45, 50}, T::foe_spice, T::foe_heals_aid, ""},
};
inline constexpr int kItemCount = static_cast<int>(sizeof kItems / sizeof kItems[0]);

inline int FindItem(std::string_view res) {
  for (int i = 0; i < kItemCount; ++i)
    if (res == kItems[i].res) return i;
  return -1;
}
// Do two items give the same thing (the Knot Charm and the Quivering Candy: both the spell Strength)?
inline bool SameGift(int a, int b) { return *kItems[a].gives && std::string_view(kItems[a].gives) == kItems[b].gives; }
// The items whose effect a creature has already, as bits, by the names of the spells and items that run on it.
inline uint32_t GiftsOf(const std::vector<std::string>& running) {
  uint32_t m = 0;
  for (int i = 0; i < kItemCount; ++i)
    for (const std::string& r : running)
      if (const int j = FindItem(r); *kItems[i].gives && (r == kItems[i].gives || (j >= 0 && SameGift(i, j)))) m |= 1u << i;
  return m;
}

// The chance the player's setting makes of the table's. A group that would come to more than 100 % shares the 100 out
// (the rounding remainder goes to the earlier rows, so the group still adds up to the 100).
inline int Chance(int item, int band, int scale) {
  if (item < 0 || item >= kItemCount || band < 0 || band >= kBands || scale <= 0) return 0;
  int sum = 0;
  for (const Item& it : kItems)
    if (it.group == kItems[item].group) sum += it.chance[band];
  const int own = kItems[item].chance[band];
  if (sum * scale > 100 * 100) {
    int before = 0, through = 0;
    for (int i = 0; i < kItemCount; ++i)
      if (kItems[i].group == kItems[item].group) {
        if (i < item) before += kItems[i].chance[band];
        if (i <= item) through += kItems[i].chance[band];
      }
    return through * 100 / sum - before * 100 / sum;
  }
  return (own * scale + 50) / 100;
}

// The item this d100 (1..100) gives from a group, -1 = none.
inline int RollItem(Group g, int band, int scale, int d100) {
  int upto = 0;
  for (int i = 0; i < kItemCount; ++i) {
    if (kItems[i].group != g) continue;
    upto += Chance(i, band, scale);
    if (d100 <= upto) return i;
  }
  return -1;
}
// d100 (1..100): may the party take what is left of this one?
constexpr bool CanRecover(int d100, int percent) { return d100 <= percent; }

// ---- when ----
constexpr double kBuffFeet = 30;
constexpr double kHelpFeet = 80;      // how far an ally with something wrong may be to get an item (the module looks this near)
constexpr int kHealBelow = 50;        // percent of its hit points
constexpr int kHealAtLeast = 3;       // hit points missing
// The game's own feet: 16 x 12 pixels, as the turn-based code measures them.
constexpr double PxPerFootX = 16.0, PxPerFootY = 12.0;
inline double FeetBetween(int x1, int y1, int x2, int y2) {
  const double fx = (x2 - x1) / PxPerFootX, fy = (y2 - y1) / PxPerFootY;
  return std::sqrt(fx * fx + fy * fy);
}

struct Target {
  int32_t id = -1;
  int hp = 0, max_hp = 0, x = 0, y = 0;
  double feet = 0;
  bool undead = false, seen = true;
  Calling calling = Calling::Fighter;
  uint32_t has = 0;                  // bit = an item whose effect it has already (GiftsOf)
};
struct Need {
  int hp = 0, max_hp = 0;
  bool foe_near = false;             // an enemy it can see stands within kBuffFeet
  uint32_t active = 0;               // bit = a Group of which it used something on itself a short while ago
  uint32_t has = 0;                  // bit = an item whose effect it has already, whoever gave it (GiftsOf)
  int held[kItemCount] = {};         // how many it carries
  Calling calling = Calling::Fighter;
  int x = 0, y = 0;
  std::vector<Target> allies;        // other creatures on its side
  std::vector<Target> undead;        // the dead of the area it could embalm (not the party)
  std::vector<Target> foes;          // the party it can see
};
struct Plan {
  int item = -1;
  int32_t target = -1;               // -1 = the user; else the creature it is used on
};

inline bool IsBuffUse(Use use) { return use == Use::Ward || use == Use::Might || use == Use::Bless; }
// Which groups' effects keep a second one out of the pocket (and for how long, kActiveSeconds).
inline bool Lasts(Group g) {
  return g == Group::Protection || g == Group::MageArmor || g == Group::Might || g == Group::Candies;
}

// The best held healing item for a creature missing `missing` hit points: the biggest one that isn't mostly wasted, else
// the smallest it has. -1 = none.
inline int HealItemFor(const Need& n, int missing) {
  int fit = -1, least = -1;
  for (int i = 0; i < kItemCount; ++i) {
    if (kItems[i].use != Use::Heal || n.held[i] <= 0) continue;
    const int a = kItems[i].amount;
    if (missing * 10 >= a * 6 && (fit < 0 || a > kItems[fit].amount || (a == kItems[fit].amount && i > fit))) fit = i;
    if (least < 0 || a < kItems[least].amount || (a == kItems[least].amount && i > least)) least = i;
  }
  return fit >= 0 ? fit : least;
}

// A hurt creature (the user or an ally within reach) gets the item. The worst hurt comes first.
inline Plan PickHeal(const Need& n) {
  Plan out;
  int64_t best_hp = 0, best_max = 1;
  auto take = [&](int32_t id, int hp, int max_hp, bool seen, double feet) {
    if (!seen || feet > kHelpFeet || hp <= 0 || max_hp <= 0) return;
    const int missing = max_hp - hp;
    if (hp * 100 >= max_hp * kHealBelow || missing < kHealAtLeast) return;
    const int item = HealItemFor(n, missing);
    if (item < 0) return;
    const bool first = out.item < 0;
    const bool worse = !first && static_cast<int64_t>(hp) * best_max < static_cast<int64_t>(best_hp) * max_hp;
    const bool tie_worse = !first && static_cast<int64_t>(hp) * best_max == static_cast<int64_t>(best_hp) * max_hp &&
                           (max_hp - hp) > (best_max - best_hp);
    if (first || worse || tie_worse) {
      out.item = item, out.target = id;
      best_hp = hp, best_max = max_hp;
    }
  };
  take(-1, n.hp, n.max_hp, true, 0);
  for (const Target& a : n.allies) take(a.id, a.hp, a.max_hp, a.seen, a.feet);
  return out;
}

// An undead of the area gets the embalming charm, when there is a fight on.
inline Plan PickEmbalm(const Need& n) {
  Plan out;
  if (n.foes.empty()) return out;
  int item = -1;
  for (int i = 0; i < kItemCount; ++i)
    if (kItems[i].use == Use::Embalm && n.held[i] > 0) { item = i; break; }
  if (item < 0) return out;
  int64_t best_hp = 0, best_max = 1;
  for (const Target& u : n.undead) {
    if (!u.seen || u.feet > kHelpFeet || u.hp <= 0 || !u.undead || ((u.has >> item) & 1)) continue;  // embalmed already
    if (out.item < 0 || static_cast<int64_t>(u.hp) * best_max < static_cast<int64_t>(best_hp) * u.max_hp) {
      out.item = item, out.target = u.id;
      best_hp = u.hp, best_max = std::max(1, u.max_hp);
    }
  }
  return out;
}

// One enemy for a single-target item: the nearest one it can see that isn't under the same spell already.
inline int32_t PickFoe(const Need& n, int item) {
  int32_t best = -1;
  double best_ft = 0;
  for (const Target& u : n.foes) {
    if (!u.seen || u.hp <= 0 || ((u.has >> item) & 1)) continue;
    if (best < 0 || u.feet < best_ft) best = u.id, best_ft = u.feet;
  }
  return best;
}
// An enemy to put an area on: the one that catches the most of the party at once (Blacksphere's area is "all but the
// caster's friends", so its own side does not need to be out of it). -1 = none.
inline int32_t PickArea(const Need& n, int radius) {
  int32_t best = -1;
  int best_caught = 0;
  double best_ft = 0;
  for (const Target& u : n.foes) {
    if (!u.seen || u.hp <= 0) continue;
    int caught = 0;
    for (const Target& f : n.foes)
      if (f.seen && f.hp > 0 && FeetBetween(u.x, u.y, f.x, f.y) <= radius) ++caught;
    if (best < 0 || caught > best_caught || (caught == best_caught && u.feet < best_ft))
      best = u.id, best_caught = caught, best_ft = u.feet;
  }
  return best;
}
// A harmful item on the party (`Use::Foe` or `Use::Area`), if it has a target.
inline Plan PickOffense(const Need& n) {
  for (int i = 0; i < kItemCount; ++i) {
    if (n.held[i] <= 0) continue;
    if (kItems[i].use == Use::Foe) {
      if (const int32_t t = PickFoe(n, i); t >= 0) return {i, t};
    } else if (kItems[i].use == Use::Area) {
      if (const int32_t t = PickArea(n, kItems[i].radius); t >= 0) return {i, t};
    }
  }
  return {};
}
// Has it a protection of that kind? A second one, stronger or weaker, waits.
inline bool Guarded(uint32_t has, Group g) {
  if (g != Group::Protection && g != Group::MageArmor) return false;
  for (int i = 0; i < kItemCount; ++i)
    if (kItems[i].group == g && ((has >> i) & 1)) return true;
  return false;
}
// The nearest fighter on its side that hasn't got what this item gives. -1 = none.
inline int32_t PickFighter(const Need& n, int item) {
  int32_t best = -1;
  double best_ft = 0;
  for (const Target& a : n.allies) {
    if (!a.seen || a.hp <= 0 || a.feet > kHelpFeet || a.calling != Calling::Fighter || ((a.has >> item) & 1)) continue;
    if (best < 0 || a.feet < best_ft) best = a.id, best_ft = a.feet;
  }
  return best;
}
// A protection or blessing of its own, or a Strength handed to a fighter ally. Only with a foe close and while the user
// is still in good shape: hurt with nothing to heal, it fights on. Nobody gets what already runs on them.
inline Plan PickBuff(const Need& n) {
  Plan out;
  if (!n.foe_near || n.hp * 100 < n.max_hp * kHealBelow) return out;
  for (int g = 0; g < static_cast<int>(Group::Count) && out.item < 0; ++g) {
    const Group grp = static_cast<Group>(g);
    if (!Lasts(grp)) continue;
    for (int i = 0; i < kItemCount; ++i) {
      if (kItems[i].group != grp || n.held[i] <= 0 || !IsBuffUse(kItems[i].use)) continue;
      const bool self = !((n.active >> g) & 1) && !((n.has >> i) & 1) && !Guarded(n.has, grp);
      // A fighter takes the Strength itself and hands on a second one (the charm, when it has a candy that only works on
      // itself); a caster hands it over when a fighter is there.
      int32_t ally = -1;
      if (kItems[i].use == Use::Might && kItems[i].ally) {
        bool other = false;
        for (int j = 0; j < kItemCount; ++j) other = other || (j != i && n.held[j] > 0 && !kItems[j].ally && SameGift(i, j));
        if (n.calling != Calling::Fighter || !self || other) ally = PickFighter(n, i);
      }
      if (ally < 0 && !self) continue;
      out.item = i, out.target = ally;  // the stronger of the same kind is later in the table
    }
  }
  return out;
}

// What it uses now. Heals first; then its embalming of the dead, a harmful item, and only then a buff of its own.
inline Plan Select(const Need& n) {
  if (const Plan p = PickHeal(n); p.item >= 0) return p;
  if (const Plan p = PickEmbalm(n); p.item >= 0) return p;
  if (const Plan p = PickOffense(n); p.item >= 0) return p;
  return PickBuff(n);
}
// The item alone (the user itself), for callers that do not follow an ally target.
inline int PickUse(const Need& n) {
  const Plan p = Select(n);
  return p.target == -1 ? p.item : -1;
}

// How long a group's effect counts as running after one was used (the engine's own effect is what counts in the fight; this
// only keeps a second one in the pocket): the Bone Charm's 24 rounds.
constexpr uint32_t kActiveSeconds = 24 * 6;

// ---- the table for the options windows ----
inline const char* GroupTitle(Group g) {
  switch (g) {
    case Group::Healing: return Tx(T::foe_g_healing);
    case Group::Protection: return Tx(T::foe_g_protection);
    case Group::MageArmor: return Tx(T::foe_g_mage);
    case Group::Might: return Tx(T::foe_g_might);
    case Group::Tricks: return Tx(T::foe_g_tricks);
    case Group::Candies: return Tx(T::foe_g_candies);
    case Group::Dustmen: return Tx(T::foe_g_dustmen);
    case Group::Githzerai: return Tx(T::foe_g_githzerai);
    default: return "";
  }
}
inline std::string ItemText(int i) {
  return std::string(Tx(kItems[i].name)) + " (" + Txf(kItems[i].effect, {std::to_string(kItems[i].amount)}) + ")";
}
inline std::string BandText(int b) {
  return b + 1 < kBands ? std::to_string(kBandFrom[b]) + "-" + std::to_string(kBandFrom[b + 1] - 1) : std::to_string(kBandFrom[b]) + "+";
}
struct TableRow {
  bool head = false;         // a group's title: only `text`
  std::string text;
  std::string cell[kBands];  // "25%", "-" for none
};
inline constexpr int kTableRows = kItemCount + static_cast<int>(Group::Count);
// The rows under the column titles (BandText), as the chances stand with this setting.
inline TableRow TableRowAt(int row, int scale) {
  TableRow r;
  int at = 0;
  for (int i = 0; i < kItemCount; ++i) {
    if (i == 0 || kItems[i].group != kItems[i - 1].group) {
      if (at++ == row) {
        r.head = true, r.text = GroupTitle(kItems[i].group);
        return r;
      }
    }
    if (at++ == row) {
      r.text = ItemText(i);
      for (int b = 0; b < kBands; ++b) {
        const int c = Chance(i, b, scale);
        r.cell[b] = c ? std::to_string(c) + "%" : "-";
      }
      return r;
    }
  }
  return r;
}
// The feature whose card and details carry the table.
inline bool HasTable(std::string_view feature_id) { return feature_id == kKeyOn; }

}  // namespace pstf::foe
