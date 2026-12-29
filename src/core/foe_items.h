// SPDX-License-Identifier: GPL-2.0-or-later
// [gameplay] enemy_items: people who fight the party carry the Planes' consumables and use them. Pure rules and the table;
// both options windows draw it from here, the engine side is modules/gameplay/foe_items_module.cpp.
//
// The idea (enemies get such things by class and level when they appear, use up the same stock the player could find, and
// most of what they leave can't be picked up) is from "Potions for NPC" in Sword Coast Stratagems by DavidW
// (gibberlings3.github.io/Documentation/readmes/readme-stratagems.html). No code or table of it is used here.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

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
  int general = -1, race = -1, anim = -1, cls = -1, ea = 0, max_hp = 0, level = 1;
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
enum class Group : uint8_t { Healing, Protection, MageArmor, Might, Count };
constexpr bool GroupFits(Group g, Calling c) {
  switch (g) {
    case Group::Healing: return true;
    case Group::Protection: case Group::Might: return c == Calling::Fighter;
    case Group::MageArmor: return c == Calling::Mage;
    default: return false;
  }
}

constexpr int kBands = 4;
constexpr int kBandFrom[kBands] = {1, 3, 6, 9};
constexpr int BandOf(int level) { return level >= 9 ? 3 : level >= 6 ? 2 : level >= 3 ? 1 : 0; }

struct Item {
  const char* res;     // ITM
  Group group;
  int amount;          // hit points it heals, armor class it gives
  int chance[kBands];  // percent, by level
  T name, effect;      // its name, and what it does (with {0} = amount)
};

// One roll per group and at most one item of it: the chances of a group add up to 100 or less. The dearer the charm in the
// game's shops (Clot Charm 50 coppers, Heart 200, Bone 333, Cockroach 500), the higher the level it starts at.
inline constexpr Item kItems[] = {
    {"CLOTCHRM", Group::Healing, 9, {25, 40, 20, 0}, T::foe_clot, T::foe_heals},
    {"BLOOCHRM", Group::Healing, 18, {0, 15, 40, 35}, T::foe_blood, T::foe_heals},
    {"HEARCHRM", Group::Healing, 27, {0, 0, 15, 45}, T::foe_heart, T::foe_heals},
    {"BONECHRM", Group::Protection, 2, {0, 10, 15, 10}, T::foe_bone, T::foe_armor},
    {"ROCHCHRM", Group::Protection, 4, {0, 0, 5, 15}, T::foe_roach, T::foe_armor},
    {"C_2102", Group::MageArmor, 0, {0, 20, 15, 10}, T::foe_crunch, T::foe_casts_armor},
    {"KNOTCHRM", Group::Might, 0, {0, 10, 15, 10}, T::foe_knot, T::foe_casts_strength},
    {"C_2214", Group::Might, 0, {0, 0, 5, 10}, T::foe_lucky, T::foe_casts_luck},
};
inline constexpr int kItemCount = static_cast<int>(sizeof kItems / sizeof kItems[0]);

inline int FindItem(std::string_view res) {
  for (int i = 0; i < kItemCount; ++i)
    if (res == kItems[i].res) return i;
  return -1;
}

// The chance the player's setting makes of the table's. A group that would come to more than 100 % shares the 100 out.
inline int Chance(int item, int band, int scale) {
  if (item < 0 || item >= kItemCount || band < 0 || band >= kBands || scale <= 0) return 0;
  int sum = 0;
  for (const Item& it : kItems)
    if (it.group == kItems[item].group) sum += it.chance[band];
  const int own = kItems[item].chance[band];
  if (sum * scale > 100 * 100) return own * 100 / sum;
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
struct Need {
  int hp = 0, max_hp = 0;
  bool foe_near = false;             // an enemy it can see stands within kBuffFeet
  uint32_t active = 0;               // bit = a Group whose effect still runs on it
  int held[kItemCount] = {};         // how many it carries
};
constexpr double kBuffFeet = 30;
constexpr int kHealBelow = 50;       // percent of its hit points
constexpr int kHealAtLeast = 3;      // hit points missing

// What it uses now, -1 = nothing. Badly hurt: a heal, the biggest that isn't mostly wasted. Else, with an enemy close and
// still in good shape: what makes it hard to hit, then what makes it hit harder. One item of a group at a time.
inline int PickUse(const Need& n) {
  if (n.hp <= 0 || n.max_hp <= 0) return -1;
  const int missing = n.max_hp - n.hp;
  if (n.hp * 100 < n.max_hp * kHealBelow && missing >= kHealAtLeast) {
    int best = -1;
    for (int i = 0; i < kItemCount; ++i) {  // rising in the table
      if (kItems[i].group != Group::Healing || n.held[i] <= 0) continue;
      if (best < 0 || missing * 10 >= kItems[i].amount * 6) best = i;
    }
    if (best >= 0) return best;
  }
  if (!n.foe_near || n.hp * 100 < n.max_hp * kHealBelow) return -1;
  int pick = -1;
  for (int i = 0; i < kItemCount; ++i) {
    const Group g = kItems[i].group;
    if (g == Group::Healing || n.held[i] <= 0 || (n.active >> static_cast<int>(g) & 1)) continue;
    if (pick < 0) pick = i;
    else if (kItems[pick].group == g) pick = i;  // the stronger of the same kind
  }
  return pick;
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
    default: return Tx(T::foe_g_might);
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
