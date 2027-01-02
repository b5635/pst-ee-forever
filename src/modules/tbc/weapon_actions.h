// SPDX-License-Identifier: GPL-2.0-or-later
// [gameplay] weapon_actions: BG3 style weapon attacks for turn-based fights (pure, unit-tested; the engine side is
// weapon_actions.inl). What a creature can do depends on the weapon in its hand, each action has its own 2 uses until the
// party rests, and only the first attack of the round is the action: the ones after it are plain attacks (Flurry of Blows
// apart). An action is armed before the attack, as Trip is, and shares Trip's swing (maneuvers.h SwingPace): a slow wind-up,
// then a quick follow-through. The engine makes every attack roll and every save; the weapon keeps its own sounds.
//
//   axe                 Cleave, Lacerate
//   hammer              Mighty Strike, Concussive Blow
//   club, mace          Sunder Armor, Concussive Blow
//   Dak'kon's blade     Cleave, Mighty Strike (and any other sword: the game has no more than a handful)
//   dagger, punch dagger  Precise Strike, Lacerate
//   fists, fist weapons, Fall-from-Grace's touch  Flurry of Blows, Concussive Blow
//   Ignus               Flare, Fire Blast
//   Morte               Chomp, Rend
//   Nordom              Steady Shot, Piercing Shot
//   beasts and other creatures without a weapon  what claws: Rend, what bites: Chomp, what slams: Brutal Slam (Mighty Strike's
//                       other name); 1 to 3 uses by their hit points
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/engine_names.h"
#include "core/foe_items.h"
#include "core/text_en.h"
#include "modules/gameplay/ghoul_touch.h"
#include "modules/tbc/combat_text.h"
#include "modules/tbc/maneuvers.h"

namespace pstf::tbc {

inline constexpr const char* kKeyWeaponActions = "gameplay.weapon_actions";
constexpr int kActUses = 2;  // of each action, until a rest; creatures: UsesFor

// --- the actions ------------------------------------------------------------------------------------------------
constexpr uint32_t kSaveSpell = 1, kSaveDeath = 4;        // feature block save bits
constexpr uint16_t kOpAc = 0, kOpDamage = 12, kOpThac0 = 54;
// Damage type of opcode 12 (its parameter 2; the effect's bits are param2 >> 16).
constexpr uint32_t kDamageCrushing = 0, kDamageFire = 0x80000, kDamagePiercing = 0x100000, kDamageMissile = 0x800000,
                   kDamageSlashing = 0x1000000;

struct ActRule {
  WeaponAct act;
  const char* id;     // PSTF_Maneuver's and the hotbar's name for it
  T name, desc;
  const char* icon;   // BAM in data/override
  const char* start;  // sound as the wind-up begins
  const char* loose;  // sound as the blow or shot goes off, hit or miss ("" none)
  const char* land;   // sound of a hit ("" none)
  int thac0;          // added to THAC0 for the action's attack roll (THAC0 rules: -2 is +2 to hit)
  bool halves;        // half the damage, on everyone it hits
  int others;         // so many more creatures than the target
  uint32_t save;      // against the lasting effect (0: no save)
  uint16_t opcode;    // the lasting effect ...
  int param1;         // ... and its size (0: none)
  int bleed;          // hit points lost at the start of each of the victim's next rounds
  int rounds;         // how long the lasting effect or the bleeding goes on
};
inline constexpr const char* kSoundWindup = "PFSNDTRP";
inline constexpr const char* kSoundMighty = "PFSNDMTY";
inline constexpr const char* kSoundCleave = "PFSNDCLV";
inline constexpr const char* kSoundFire = "PFSNDFBL";  // Ignus throws

inline constexpr ActRule kActs[] = {
    {WeaponAct::Cleave, "cleave", T::move_cleave, T::move_cleave_desc, "PFWCLEAV", kSoundWindup, kSoundCleave, "", 0, true, 3, 0, 0, 0, 0, 0},
    {WeaponAct::Lacerate, "lacerate", T::move_lacerate, T::move_lacerate_desc, "PFWLACER", kSoundWindup, "", "PFSNDMAI", 0, false, 0, kSaveDeath, 0, 0, 2, 2},
    {WeaponAct::MightyStrike, "mighty", T::move_mighty, T::move_mighty_desc, "PFWMIGHT", kSoundWindup, "", kSoundMighty, 0, false, 0, 0, 0, 0, 0, 0},
    {WeaponAct::ConcussiveBlow, "concussive", T::move_concussive, T::move_concussive_desc, "PFWCONCS", kSoundWindup, "", "PFSNDCNC", 0, false, 0, kSaveDeath, kOpThac0, -2, 0, 2},
    {WeaponAct::SunderArmor, "sunder", T::move_sunder, T::move_sunder_desc, "PFWSUNDR", kSoundWindup, "", "PFSNDSUN", 0, false, 0, kSaveDeath, kOpAc, -1, 0, 2},
    {WeaponAct::Flare, "flare", T::move_flare, T::move_flare_desc, "PFWFLARE", kSoundWindup, kSoundFire, "", 0, false, 0, kSaveSpell, kOpThac0, -1, 0, 3},
    {WeaponAct::FireBlast, "fireblast", T::move_fireblast, T::move_fireblast_desc, "PFWFIREB", kSoundWindup, kSoundFire, "", 0, false, 0, kSaveSpell, 0, 0, 0, 0},
    {WeaponAct::Chomp, "chomp", T::move_chomp, T::move_chomp_desc, "PFWCHOMP", kSoundWindup, "", kSoundMighty, 0, false, 0, 0, 0, 0, 0, 0},
    {WeaponAct::Rend, "rend", T::move_rend, T::move_rend_desc, "PFWREND", kSoundWindup, "", "PFSNDMAI", 0, false, 0, 0, 0, 0, 1, 2},
    {WeaponAct::PreciseStrike, "precise", T::move_precise, T::move_precise_desc, "PFWPRECS", kSoundWindup, "", kSoundMighty, -2, false, 0, 0, 0, 0, 0, 0},
    {WeaponAct::Flurry, "flurry", T::move_flurry, T::move_flurry_desc, "PFWFLURR", kSoundWindup, "", kSoundMighty, 2, false, 0, 0, 0, 0, 0, 0},
    {WeaponAct::SteadyShot, "steady", T::move_steady, T::move_steady_desc, "PFWSTEDY", "PFSNDPUL", "PFSNDSHT", kSoundMighty, -2, false, 0, 0, 0, 0, 0, 0},
    {WeaponAct::PiercingShot, "piercing", T::move_piercing, T::move_piercing_desc, "PFWPIERC", "PFSNDPUL", "PFSNDSHT", kSoundCleave, 0, true, 2, 0, 0, 0, 0, 0},
};
// The wind-up's whoosh is at its loudest as the blow lands and would cover it: the action's own sound cuts it off.
inline bool EndsWindup(const char* res) {
  for (const ActRule& r : kActs)
    if (*res && !std::strcmp(r.start, kSoundWindup) && (!std::strcmp(r.loose, res) || !std::strcmp(r.land, res))) return true;
  return false;
}
constexpr int kActCount = static_cast<int>(std::size(kActs));

inline const ActRule* RuleOf(WeaponAct a) {
  const int i = static_cast<int>(a) - 1;
  return i >= 0 && i < kActCount ? &kActs[i] : nullptr;
}
inline WeaponAct ActNamed(std::string_view id) {
  for (const ActRule& r : kActs)
    if (id == r.id) return r.act;
  return WeaponAct::None;
}
inline const char* ActName(WeaponAct a) {  // the log's
  const ActRule* r = RuleOf(a);
  return r ? r->id : "none";
}
inline int ActThac0(WeaponAct a) {
  const ActRule* r = RuleOf(a);
  return r ? r->thac0 : 0;
}
// What the text over its target says as the attack roll is known, as Trip's ("Cleave: Missed"). A blow that was blocked has failed.
// False: it hit and the save decides (Success or Failed once that is rolled), or there is no outcome (OnlyNamed).
// Just its name, once, over its user (the user's calls): Flurry of Blows is one more attack, nothing to succeed at, and Piercing Shot would
// say it over everybody in the bolt's way. Their targets show the damage or the plain "Miss!".
constexpr bool OnlyNamed(WeaponAct a) { return a == WeaponAct::Flurry || a == WeaponAct::PiercingShot; }
constexpr bool ActResultNow(const ActRule& r, bool rolled_hit, bool blocked, TakedownResult* out) {
  if (OnlyNamed(r.act)) return false;
  *out = !rolled_hit ? TakedownResult::Missed : blocked ? TakedownResult::Failed : TakedownResult::Success;
  return *out != TakedownResult::Success || !r.save;
}
// After a hit that allows a save: true = its picture shows now, on this PC (full size). False: the check that waits here shows it
// once the save is known, or the target's own PC does (`mine` false: that one rolls the save, and its picture goes to everybody).
constexpr bool StrikeShowsNow(bool save, bool mine, bool check_waits) { return save && mine && !check_waits; }
constexpr int kFlurryThac0 = 2;  // every attack of a flurry's round, not only the first

// --- who can do what --------------------------------------------------------------------------------------------
enum class WeaponKind : uint8_t { None, Axe, Hammer, Mace, Blade, Edged, Fist, Ignus, Morte, Nordom, Claw, Bite, Slam };

struct WeaponSeen {
  std::string res;      // the item in hand, "" = none
  int type = -1;        // ITM 0x1C
  int damage = 0;       // its damage type (ItemAbility::damage_type: 1 piercing, 2 crushing, 3 slashing), 0 = no item
  bool ranged = false;  // the selected ability shoots
  uint8_t specific = 0; // SPECIFIC.IDS of who holds it
  bool person = false;  // a party member or one of the peoples of the Planes: bare hands count as fists
  int general = -1;     // GENERAL.IDS
  int race = -1;        // RACE.IDS
  int anim = -1;        // animation id
};
// What only a body has, whatever type its file gives it: shadows, zombies, the shards.
inline bool NaturalWeapon(const std::string& res) {
  for (const char* n : {"ZFIST", "SHADOW", "SAVANT", "SHARD", "VARGBITE", "POLEARM"})
    if (res.compare(0, std::char_traits<char>::length(n), n) == 0) return true;
  return false;
}
// Hand to hand weapons with an edge: punch daggers, the small sword, Umei Kaihen. By name: the file's damage type does not say
// it (the iron knuckles IRON1..3 pierce, the spiked gauntlets too, Fall-from-Grace's touch and the leather gauntlets slash).
inline bool EdgedHandWeapon(const std::string& res) {
  return res.find("PUNCH") != std::string::npos || res == "ANNAHDAG" || res == "SMALLSWD" || res == "UMEI";
}
// --- creatures without a weapon (the user's rule: no humanoids, no undead but for ghouls; only what makes sense for the body) ---
// How the game's own creatures strike, by RESDATA.INI section (data/hitarmor.tsv). None of these bodies has a weapon drawn, so
// whatever item they hold is their own claws or teeth. `usual` = when the item says nothing: most of them only hold the engine's
// bare fists, and those crush. The other flags: what the item may turn it into.
struct BeastBody {
  int section;
  WeaponKind usual;
  bool claws, bites, slams;
};
inline constexpr BeastBody kBeasts[] = {
    {0, WeaponKind::Claw, true, true, false},    // abishai
    {90, WeaponKind::Claw, true, true, false},   //   green
    {91, WeaponKind::Claw, true, true, false},   //   red
    {4, WeaponKind::Bite, false, true, true},    // tuscampa: tusks
    {7, WeaponKind::Claw, true, true, false},    // cornugon
    {8, WeaponKind::Bite, false, true, false},   // cranium rat
    {23, WeaponKind::Claw, true, true, false},   // Fhjull
    {25, WeaponKind::Claw, true, true, false},   // ghoul, woman
    {26, WeaponKind::Claw, true, true, false},   //   man
    {28, WeaponKind::Claw, true, true, false},   //   Acaste
    {27, WeaponKind::Slam, false, false, true},  // stone golem
    {30, WeaponKind::Claw, true, true, false},   // glabrezu
    {33, WeaponKind::Claw, true, false, false},  // grillig: talons
    {34, WeaponKind::Slam, false, false, true},  // gronk: a stone head
    {35, WeaponKind::Slam, false, true, true},   // sohmien: hooves, teeth
    {38, WeaponKind::Bite, false, true, false},  // lim-lim
    {40, WeaponKind::Slam, true, false, true},   // lemure
    {45, WeaponKind::Slam, false, false, true},  // modron
    {53, WeaponKind::Slam, false, false, true},  // nupperibo
    {66, WeaponKind::Slam, true, false, true},   // trigit: a tree
    {67, WeaponKind::Claw, true, false, false},  // trelon: pincers
    {69, WeaponKind::Bite, false, true, false},  // trocopotaca: a crocodile
    {70, WeaponKind::Bite, false, true, false},  // vargouille
    {72, WeaponKind::Claw, true, true, false},   // wererat
    {73, WeaponKind::Claw, true, true, false},   //   Mantuok
    {74, WeaponKind::Bite, false, true, false},  // worm
};
inline const BeastBody* BeastOf(int anim) {
  for (const BeastBody& b : kBeasts)
    if (b.section == AnimSection(anim)) return &b;
  return nullptr;
}
// May it be a creature that fights with its body? The files call a few of the bodies above HUMANOID: the body decides there.
inline bool IsBeast(const WeaponSeen& w) {
  if (w.person || w.general < 0) return false;
  if (w.general == 3 || w.general == gameplay::kGeneralUndead) return gameplay::IsGhoul(w.race, w.anim);  // DEAD, UNDEAD
  return BeastOf(w.anim) || !foe::IsPersonGeneral(w.general);
}
inline WeaponKind BeastKind(const WeaponSeen& w) {
  const WeaponKind says = w.damage == 3 ? WeaponKind::Claw : w.damage == 1 ? WeaponKind::Bite : w.damage == 2 ? WeaponKind::Slam : WeaponKind::None;
  const BeastBody* b = BeastOf(w.anim);
  if (b) return (says == WeaponKind::Claw && b->claws) || (says == WeaponKind::Bite && b->bites) || (says == WeaponKind::Slam && b->slams) ? says : b->usual;
  if (gameplay::IsGhoul(w.race, w.anim)) return says == WeaponKind::Bite ? says : WeaponKind::Claw;
  // Somebody else's creature (a mod's): only a creature weapon of its own says how it strikes, the bare fists don't.
  const bool own = (w.type == 0x1C || w.type == 0x29) && w.res.compare(0, 4, "FIST") != 0 && !EdgedHandWeapon(w.res);
  return own ? says : WeaponKind::None;
}
constexpr bool FightsBare(WeaponKind k) { return k == WeaponKind::Claw || k == WeaponKind::Bite || k == WeaponKind::Slam; }
// A creature's uses of its action, by its maximum hit points (the user's numbers); everybody else has kActUses.
constexpr int UsesFor(WeaponKind k, int max_hp) {
  return !FightsBare(k) ? kActUses : max_hp >= 60 ? 3 : max_hp >= 35 ? 2 : max_hp >= 15 ? 1 : 0;
}

inline bool Shoots(int ability_type) { return ability_type == 2 || ability_type == 4; }  // ranged, launcher
// ITEMCAT.IDS as PST:EE's own files use it (docs/WEAPON_ACTIONS_PLAN.md has the counts).
inline WeaponKind KindOf(const WeaponSeen& w) {
  if (w.specific == kSpecificNordom) return w.ranged ? WeaponKind::Nordom : WeaponKind::None;
  if (w.specific == kSpecificIgnus) return WeaponKind::Ignus;
  if (w.specific == kSpecificMorte) return w.ranged ? WeaponKind::None : WeaponKind::Morte;
  if (w.ranged) return WeaponKind::None;
  const bool beast = IsBeast(w);
  if (beast && (BeastOf(w.anim) || w.res == "VARGBITE")) return w.res == "VARGBITE" ? WeaponKind::Bite : BeastKind(w);
  if (NaturalWeapon(w.res)) return WeaponKind::None;
  switch (w.type) {
    case 0x19: return WeaponKind::Axe;
    case 0x15: return WeaponKind::Hammer;
    case 0x11: return WeaponKind::Mace;
    case 0x13: case 0x14: case 0x39: case 0x45: return WeaponKind::Blade;
    case 0x10: return WeaponKind::Edged;
    case 0x1C:  // hand to hand: the rest are fists and what is worn on them
      if (EdgedHandWeapon(w.res)) return WeaponKind::Edged;
      return w.person ? WeaponKind::Fist : beast ? BeastKind(w) : WeaponKind::None;
    default: return beast ? BeastKind(w) : w.res.empty() && w.person ? WeaponKind::Fist : WeaponKind::None;
  }
}
inline std::array<WeaponAct, 2> ActsOf(WeaponKind k) {
  switch (k) {
    case WeaponKind::Axe: return {WeaponAct::Cleave, WeaponAct::Lacerate};
    case WeaponKind::Hammer: return {WeaponAct::MightyStrike, WeaponAct::ConcussiveBlow};
    case WeaponKind::Mace: return {WeaponAct::SunderArmor, WeaponAct::ConcussiveBlow};
    case WeaponKind::Blade: return {WeaponAct::Cleave, WeaponAct::MightyStrike};
    case WeaponKind::Edged: return {WeaponAct::PreciseStrike, WeaponAct::Lacerate};
    case WeaponKind::Fist: return {WeaponAct::Flurry, WeaponAct::ConcussiveBlow};
    case WeaponKind::Ignus: return {WeaponAct::Flare, WeaponAct::FireBlast};
    case WeaponKind::Morte: return {WeaponAct::Chomp, WeaponAct::Rend};
    case WeaponKind::Nordom: return {WeaponAct::SteadyShot, WeaponAct::PiercingShot};
    case WeaponKind::Claw: return {WeaponAct::Rend, WeaponAct::None};
    case WeaponKind::Bite: return {WeaponAct::Chomp, WeaponAct::None};
    case WeaponKind::Slam: return {WeaponAct::MightyStrike, WeaponAct::None};  // ActLabel: Brutal Slam
    default: return {WeaponAct::None, WeaponAct::None};
  }
}
inline bool HasAct(WeaponKind k, WeaponAct a) {
  const auto acts = ActsOf(k);
  return a != WeaponAct::None && (acts[0] == a || acts[1] == a);
}
inline const char* KindName(WeaponKind k) {
  static const char* const kNames[] = {"none", "axe", "hammer", "mace", "blade", "edged", "fist", "ignus", "morte", "nordom",
                                       "claw", "bite", "slam"};
  return kNames[static_cast<int>(k)];
}
// The action's name in the player's language. A creature's Mighty Strike is its Brutal Slam: the same action, another name.
inline const char* ActLabel(WeaponAct a, WeaponKind k = WeaponKind::None) {
  if (a == WeaponAct::MightyStrike && k == WeaponKind::Slam) return Tx(T::move_brutal_slam);
  const ActRule* r = RuleOf(a);
  return r ? Tx(r->name) : "";
}

// --- uses ---------------------------------------------------------------------------------------------------------
struct ActUses {
  int max = kActUses;  // of each action (UsesFor); never saved: a party member's is always kActUses
  std::array<uint8_t, kActCount> used{};
  int Left(WeaponAct a) const {
    const int i = static_cast<int>(a) - 1;
    return i < 0 || i >= kActCount ? 0 : std::max(0, max - used[static_cast<size_t>(i)]);
  }
  void Spend(WeaponAct a) {
    if (Left(a) > 0) ++used[static_cast<size_t>(static_cast<int>(a) - 1)];
  }
  // As the savegame keeps it: 2 bits for each action, one GLOBAL variable for each party member.
  int32_t Pack() const {
    uint32_t v = 0;
    for (int i = 0; i < kActCount; ++i) v |= static_cast<uint32_t>(used[static_cast<size_t>(i)] & 3) << (2 * i);
    return static_cast<int32_t>(v);
  }
  static ActUses Unpack(int32_t v) {
    ActUses u;
    for (int i = 0; i < kActCount; ++i)
      u.used[static_cast<size_t>(i)] = static_cast<uint8_t>(std::min<uint32_t>(kActUses, (static_cast<uint32_t>(v) >> (2 * i)) & 3));
    return u;
  }
};
static_assert(kActCount * 2 <= 30, "the uses fit one script variable");
// The variable's name: 32 characters at most, letters and digits only. "" = no script name, nothing is kept.
inline std::string UsesVariable(const std::string& script_name) {
  std::string s;
  for (char c : script_name)
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) s += c;
    else if (c >= 'a' && c <= 'z') s += static_cast<char>(c - 'a' + 'A');
  if (s.empty() || s == "NONE") return "";
  return "PFWA_" + s.substr(0, 24);
}
// A rest passes 8 hours at once ([menu] wait_instead passes 4 at most); an hour is 4500 ticks. A journey passes time too,
// but ends in another area.
constexpr uint32_t kHourTicks = 4500, kRestTicks = 6 * kHourTicks;
inline bool RestedBetween(uint32_t before, uint32_t now, bool same_area) { return same_area && now > before && now - before >= kRestTicks; }

// --- arming ---------------------------------------------------------------------------------------------------------
// Like Trip: before the attack, clicked again to give it up; the last one picked counts, Trip included.
inline bool CanAct(const Economy& e, const Stance& s, WeaponAct a, bool has, int left) {
  return a != WeaponAct::None && !s.prone && (s.act == a || (has && left > 0 && ActionFree(e)));
}
inline bool ToggleAct(const Economy& e, Stance* s, WeaponAct a, bool has, int left) {
  if (!CanAct(e, *s, a, has, left)) return false;
  s->act = s->act == a ? WeaponAct::None : a;
  if (s->act != WeaponAct::None) s->takedown = Takedown::None;
  return true;
}

// --- damage ----------------------------------------------------------------------------------------------------------
inline int Halved(int n) { return n > 0 ? std::max(1, n / 2) : 0; }
constexpr int kChompSides = 3, kFireBlastSides = 4;

// Strength's damage bonus (2nd Edition, STRMOD.2DA and STRMODEX.2DA).
inline int StrengthDamage(int str, int extra) {
  if (str <= 1) return -4;
  if (str == 2) return -2;
  if (str <= 5) return -1;
  if (str <= 15) return 0;
  if (str <= 17) return 1;
  if (str == 18) return extra <= 0 ? 2 : extra <= 75 ? 3 : extra <= 90 ? 4 : extra <= 99 ? 5 : 6;
  static const int kHigh[] = {7, 8, 9, 10, 11, 12, 14};
  return kHigh[std::min(str, 25) - 19];
}
struct Blow {
  int dice = 1, sides = 2, bonus = 0;  // the weapon's dice; its own bonus, strength's and the effects' together
  double Average() const { return std::max(1.0, dice * (sides + 1) / 2.0 + bonus); }
};
// `die(n)` rolls 1..n. A critical hit doubles, as the engine's does.
template <class Die>
int RollBlow(const Blow& b, bool crit, Die die) {
  int n = b.bonus;
  for (int i = 0; i < b.dice; ++i) n += b.sides > 0 ? die(b.sides) : 0;
  return std::max(1, n) * (crit ? 2 : 1);
}
// The action's change to the blow the engine rolled (`rolled`: its number). `again`: the same blow rolled once more.
inline int ActDamage(WeaponAct a, int rolled, int again, int extra) {
  const ActRule* r = RuleOf(a);
  if (!r) return rolled;
  if (r->halves) return Halved(rolled);
  if (a == WeaponAct::MightyStrike) return std::max(rolled, again);
  if (a == WeaponAct::Chomp) return rolled + extra;
  return rolled;
}

// --- whom else it hits ------------------------------------------------------------------------------------------------
struct ActFoe {
  int32_t id = -1;
  int x = 0, y = 0;
  int reach = 0;  // cells from which the attacker's melee weapon gets to it (maneuvers.h ReachCells)
};
constexpr double kCleaveFeet = 7.0;  // from the target: whoever stands beside it
constexpr double kPierceFeet = 1.6;  // from the bolt's line: about half a body

// Where the attacker stands as it swings at the target: here, or, still out of reach, as near as it will walk straight up to it.
inline std::pair<int, int> SwingSpot(int x, int y, const ActFoe& target) {
  constexpr int kSteps = 256;
  for (int i = 0; i < kSteps; ++i) {
    const int sx = x + (target.x - x) * i / kSteps, sy = y + (target.y - y) * i / kSteps;
    if (InReach(sx, sy, target.x, target.y, target.reach)) return {sx, sy};
  }
  return {target.x, target.y};
}
// Cleave from x,y: only whom the weapon reaches from there, the closest to the target first, `most` at the most.
inline std::vector<int32_t> CleaveOthers(int x, int y, const ActFoe& target, std::vector<ActFoe> foes, int most) {
  const auto [sx, sy] = SwingSpot(x, y, target);
  std::vector<std::pair<double, int32_t>> near;
  for (const ActFoe& f : foes) {
    const double ft = FeetBetween(target.x, target.y, f.x, f.y);
    if (f.id != target.id && ft <= kCleaveFeet && InReach(sx, sy, f.x, f.y, f.reach)) near.push_back({ft, f.id});
  }
  std::sort(near.begin(), near.end());
  std::vector<int32_t> out;
  for (const auto& n : near)
    if (static_cast<int>(out.size()) < most) out.push_back(n.second);
  return out;
}
// Piercing Shot: whoever stands in the bolt's way to its target, the first it meets first. The target always counts as one of
// the three it can go through, so `most` is two.
inline std::vector<int32_t> PierceOthers(int from_x, int from_y, const ActFoe& target, const std::vector<ActFoe>& foes, int most) {
  // in feet: a cell is 16 x 12 px
  const double dx = (target.x - from_x) / kPxPerFootX, dy = (target.y - from_y) / kPxPerFootY;
  const double len = std::sqrt(dx * dx + dy * dy);
  if (len <= 0.0) return {};
  std::vector<std::pair<double, int32_t>> way;
  for (const ActFoe& f : foes) {
    if (f.id == target.id) continue;
    const double fx = (f.x - from_x) / kPxPerFootX, fy = (f.y - from_y) / kPxPerFootY;
    const double along = (fx * dx + fy * dy) / len, off = std::fabs(fx * dy - fy * dx) / len;
    if (along > 0.0 && along < len && off <= kPierceFeet) way.push_back({along, f.id});
  }
  std::sort(way.begin(), way.end());
  std::vector<int32_t> out;
  for (const auto& w : way)
    if (static_cast<int>(out.size()) < most) out.push_back(w.second);
  return out;
}

// --- bleeding -----------------------------------------------------------------------------------------------------------
struct Bleeding {
  int damage = 0, rounds = 0;
  int32_t source = -1;
  // A second wound doesn't add up: the worse one counts, from the start.
  void Wound(int dmg, int for_rounds, int32_t from) {
    if (rounds > 0 && damage > dmg) return;
    damage = dmg, rounds = for_rounds, source = from;
  }
  // The victim's turn starts: the hit points it loses now, 0 = it no longer bleeds.
  int TurnStart() {
    if (rounds <= 0) return 0;
    --rounds;
    return damage;
  }
};

// The debuff icons of the lasting effects (hover card, portraits, turn order cards): which action left one on whom, rounds left.
struct ActMarks {
  std::map<int32_t, std::map<WeaponAct, int>> on;
  // True if that changed what shows. 0 rounds = gone. Only one wound at a time (Bleeding): the new one takes the old one's place.
  bool Set(int32_t id, WeaponAct a, int rounds) {
    const ActRule* r = RuleOf(a);
    if (!r || (!r->param1 && !r->bleed)) return false;
    if (rounds <= 0) {
      const auto it = on.find(id);
      if (it == on.end() || !it->second.erase(a)) return false;
      if (it->second.empty()) on.erase(it);
      return true;
    }
    auto& m = on[id];
    if (r->bleed)
      for (const ActRule& o : kActs)
        if (o.bleed && o.act != a) m.erase(o.act);
    int& now = m[a];
    const bool changed = now != rounds;
    now = rounds;
    return changed;
  }
};

// --- what an AI picks ------------------------------------------------------------------------------------------------
struct ActView {
  double hit = 0.5;        // chance of a plain attack, 0..1
  double blow = 5.0;       // a blow's average damage
  int swings = 1;          // attacks this round
  int others = 0;          // more creatures the action would hit
  int target_hp = 10;
  double save_fails = 0.5; // chance that the target fails its save
  bool bleeds = false, weakened = false, sundered = false;  // it already does
  int allies_on_it = 1;    // who else will strike at the target
  int left = kActUses;
};
// What the action adds to a plain attack round, in hit points (a guess good enough to choose by).
inline double ActWorth(WeaponAct a, const ActView& v) {
  const double hp = std::max(1, v.target_hp);
  const double plain = std::min(v.blow, hp);
  const auto better = [&](double p) { return std::clamp(v.hit + p, 0.05, 0.95); };
  const bool lives = hp > v.blow;  // a lasting effect on somebody the blow kills is wasted
  const double sticks = lives ? v.hit * v.save_fails : 0.0;
  switch (a) {
    case WeaponAct::Cleave: case WeaponAct::PiercingShot:
      return v.hit * (std::min(v.blow / 2, hp) + v.others * v.blow / 2 - plain);
    case WeaponAct::Lacerate: return v.bleeds ? 0.0 : sticks * std::min(4.0, hp - v.blow);
    case WeaponAct::Rend: return v.bleeds || !lives ? 0.0 : v.hit * std::min(2.0, hp - v.blow);
    case WeaponAct::MightyStrike: return v.hit * (std::min(v.blow * 1.2, hp) - plain);
    case WeaponAct::Chomp: return v.hit * (std::min(v.blow + 2.0, hp) - plain);
    case WeaponAct::FireBlast: return v.hit * v.save_fails * (std::min(v.blow + 2.5, hp) - plain);
    case WeaponAct::ConcussiveBlow: return v.weakened ? 0.0 : sticks * 2.0;  // 10% of its attacks for two rounds
    case WeaponAct::Flare: return v.weakened ? 0.0 : sticks * 1.5;
    case WeaponAct::SunderArmor: return v.sundered ? 0.0 : sticks * 0.7 * std::max(1, v.allies_on_it);
    case WeaponAct::PreciseStrike: case WeaponAct::SteadyShot: return (better(0.10) - v.hit) * plain;
    case WeaponAct::Flurry: {
      const double each = better(-0.10) * v.blow, all = std::min(hp, each * (v.swings + 1));
      return all - std::min(hp, v.hit * v.blow * v.swings);
    }
    default: return 0.0;
  }
}
constexpr double kActWorthIt = 0.35;  // below this a use is better kept
// The better of the weapon's two actions, None when neither is worth a use now. `keep` 0..99: one turn in four it just hits.
inline WeaponAct ChooseAct(WeaponKind k, const ActUses& uses, const std::array<ActView, 2>& v, int keep) {
  if (keep >= 75) return WeaponAct::None;
  const auto acts = ActsOf(k);
  WeaponAct best = WeaponAct::None;
  double worth = kActWorthIt;
  for (size_t i = 0; i < acts.size(); ++i) {
    if (acts[i] == WeaponAct::None || uses.Left(acts[i]) <= 0) continue;
    const double w = ActWorth(acts[i], v[i]);
    if (w > worth) worth = w, best = acts[i];
  }
  return best;
}
// d20 saves: it fails on what is below the number it needs (1..20).
inline double SaveFails(int needs) { return std::clamp((needs - 1) / 20.0, 0.05, 0.95); }

}  // namespace pstf::tbc
