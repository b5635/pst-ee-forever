// SPDX-License-Identifier: GPL-2.0-or-later
// Character maker (docs/MULTIPLAYER_PLAN.md "Character maker"): the pure rules. Races come from
// data/chargen/races.tsv, abilities are point buy from a base of 9 like the Nameless One's own creation (21 points,
// at most 18 before racial adjustment). No engine access: tests/unit/test_chargen.cpp. The panel is chargen_menu.h, the
// creature file chargen_cre.h, and chargen_module.cpp spawns and joins it.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace pstf::chargen {

enum Ability { kStr, kDex, kCon, kInt, kWis, kCha, kAbilities };
enum class Class { Fighter, Thief, Mage, Priest };
constexpr int kClasses = 4;
constexpr bool Casts(Class c) { return c == Class::Mage || c == Class::Priest; }

// Abilities as Baldur's Gate rolls them: three dice each, again until they come to kRollLeast together and the class's main ability is
// kPrimeLeast; then points can be moved between them, 3 to 18 each. A fighter's 18 strength has 1 to 100 more (18/xx), from the same roll.
constexpr int kBase = 9, kRollLeast = 75, kScoreMin = 3, kScoreMax = 18, kRollMost = kAbilities * kScoreMax, kPrimeLeast = 9, kExtraMost = 100;
constexpr int kFinalMin = 3, kFinalMax = 25;  // after the race

struct Race {
  std::string id, name;
  uint32_t anim = 0;     // 0 = not known yet
  std::string weapons;   // weapon-layer letters, "" = weapon drawn in the body
  bool casts = true;     // has a casting animation
  std::string needs;     // BAM that must be in the game, "" = PST's own body
  std::array<int, kAbilities> adj{};
  int race = 1, general = 1, gender = 1;  // RACE.IDS, GENERAL.IDS, GENDER.IDS
  std::array<uint8_t, 7> colours{};       // CRE 0x2C..0x32
  bool fighter_only = false;
  std::string note;
};

// races.tsv: '#' lines and blank lines skipped; a row with too few columns or a bad number is reported in *bad.
inline std::vector<Race> ParseRaces(const std::string& tsv, std::vector<std::string>* bad = nullptr) {
  std::vector<Race> out;
  std::istringstream in(tsv);
  std::string line;
  int n = 0;
  while (std::getline(in, line)) {
    ++n;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    std::vector<std::string> c;
    for (size_t a = 0;;) {
      const size_t b = line.find('\t', a);
      c.push_back(line.substr(a, b == std::string::npos ? std::string::npos : b - a));
      if (b == std::string::npos) break;
      a = b + 1;
    }
    if (c.size() < 17) {
      if (bad) bad->push_back("line " + std::to_string(n) + ": " + std::to_string(c.size()) + " columns");
      continue;
    }
    Race r;
    r.id = c[0];
    r.name = c[1];
    char* end = nullptr;
    r.anim = static_cast<uint32_t>(std::strtoul(c[2].c_str(), &end, 0));
    bool ok = end && *end == 0;
    r.weapons = c[3] == "-" ? "" : c[3];
    r.casts = c[4] == "yes";
    ok = ok && (r.casts || c[4] == "no");
    r.needs = c[5] == "-" ? "" : c[5];
    for (int i = 0; i < kAbilities; ++i) {
      r.adj[i] = static_cast<int>(std::strtol(c[6 + i].c_str(), &end, 10));
      ok = ok && end && *end == 0 && !c[6 + i].empty();
    }
    int* ids[] = {&r.race, &r.general, &r.gender};
    for (int i = 0; i < 3; ++i) {
      *ids[i] = static_cast<int>(std::strtol(c[12 + i].c_str(), &end, 10));
      ok = ok && end && *end == 0 && *ids[i] > 0 && *ids[i] < 256;
    }
    ok = ok && c[15].size() == 14 && c[15].find_first_not_of("0123456789abcdef") == std::string::npos;
    for (int i = 0; ok && i < 7; ++i) r.colours[i] = static_cast<uint8_t>(std::strtoul(c[15].substr(2 * i, 2).c_str(), nullptr, 16));
    r.fighter_only = c[16] == "fighter";
    ok = ok && (r.fighter_only || c[16] == "any");
    if (c.size() > 17) r.note = c[17];
    if (!ok) {
      if (bad) bad->push_back("line " + std::to_string(n) + ": bad value");
      continue;
    }
    out.push_back(r);
  }
  return out;
}

// Weapon skills: the weapon kinds PST has that a made character can use (WEAPPROF.2DA; the sixth, crossbows, is Nordom's alone,
// and swords go by Dak'kon's). `prof` = its number there and in effect 233, `item` = one to start with.
enum Skill { kFists, kAxes, kDaggers, kHammers, kClubs, kSkills };
struct SkillFacts {
  const char* key;
  int prof;
  const char* item;
};
inline constexpr SkillFacts kSkillFacts[kSkills] = {{"fists", 89, ""}, {"axes", 92, "AX"}, {"daggers", 96, "KNIFE"},
                                                    {"hammers", 97, "HAMMER"}, {"clubs", 115, "CLUB"}};
// Points at kStartLevel (PROFS.2DA: a fighter's 4 at first level and one more at third, the others' first level ones) and the most a
// skill takes then (WEAPPROF.2DA, PROFSMAX.2DA: a fighter 2 at first level and up to 5 after it, so the point of the third level can be the
// third in one skill; AD&D 2nd edition the same: four slots and one more at third level, 2 to specialize, mastery after).
struct SkillRule {
  int points;
  std::array<int, kSkills> most;
};
inline const SkillRule& SkillsOf(Class c) {
  static const SkillRule k[] = {{5, {3, 3, 3, 3, 3}}, {2, {0, 0, 1, 0, 1}}, {1, {0, 0, 1, 0, 0}}, {2, {0, 0, 0, 1, 1}}};
  return k[static_cast<int>(c)];
}

// ALIGNMEN.IDS, in the order the panel lists them: good, neutral, evil, and lawful, neutral, chaotic in each. A thief can't be lawful (ALIGNMNT.2DA).
inline constexpr uint8_t kAlignments[9] = {0x11, 0x21, 0x31, 0x12, 0x22, 0x32, 0x13, 0x23, 0x33};
inline constexpr const char* kAlignmentKeys[9] = {"lg", "ng", "cg", "ln", "nn", "cn", "le", "ne", "ce"};
inline bool AllowsAlignment(Class c, int align) { return align >= 0 && align < 9 && (c != Class::Thief || align % 3 != 0); }

// A new character is made at this level, as Baldur's Gate II makes one at a higher level: the creature file has the level, the class's
// experience for it (XPLEVEL.2DA), its hit points, THAC0 and saves, a thief's skill points and a caster's spells for it, so the
// engine's Level Up has nothing to do until the next level.
constexpr int kStartLevel = 3;

// Thieving skills (THIEFSKL.2DA: 20 points a level, none at the first): a thief made at kStartLevel spends 40, in steps of 5. The CRE
// keeps them at 0x67 (STATS.IDS 26 lockpicking), 0x6A (29 pick pockets), 0x69 (28 traps), 0x68 (27 stealth).
enum ThiefSkill { kLocks, kPockets, kTraps, kStealth, kThiefSkills };
inline constexpr const char* kThiefKeys[kThiefSkills] = {"locks", "pockets", "traps", "stealth"};
inline constexpr size_t kThiefAt[kThiefSkills] = {0x67, 0x6A, 0x69, 0x68};
constexpr int kThiefStep = 5, kThiefPoints = 20 * (kStartLevel - 1);

// Spells a character made at kStartLevel can have: the first and second level ones (MXSPLWIZ.2DA and MXSPLPRS.2DA give a third level
// mage or priest none of the third). PST:EE's own and PST-UB's (tests/unit/spell_table.h); the screens offer the ones that are there.
constexpr int kSpellLevels = 2;
inline constexpr const char* kWizardSpells[] = {"SPWI101", "SPWI102", "SPWI103", "SPWI104", "SPWI105", "SPWI107", "SPWI108", "SPWI111",
                                                "SPWI113", "SPWI114", "SPWI115", "SPWI116", "SPWI117", "SPWI118", "SPWI119", "SPWI120",
                                                "SPWI121", "SPWI201", "SPWI202", "SPWI203", "SPWI204", "SPWI205", "SPWI207", "SPWI209",
                                                "SPWI211", "SPWI212", "SPWI213", "SPWI214", "SPWI215", "SPWI216", "SPWI217", "SPWI218", "SPWI219"};
inline constexpr const char* kPriestSpells[] = {"SPPR101", "SPPR102", "SPPR103", "SPPR104", "SPPR105", "SPPR106", "SPPR201", "SPPR202", "SPPR204"};
// 1 or 2 for one of the lists above' spells (SPWI107 -> 1), 0 for anything else.
inline int SpellLevel(const std::string& res) { return res.size() == 7 && (res[4] == '1' || res[4] == '2') ? res[4] - '0' : 0; }
template <size_t N>
inline bool InList(const char* const (&list)[N], const std::string& res) {
  for (const char* x : list)
    if (res == x) return true;
  return false;
}

// Points bought per ability (0 = the base 9), stars per weapon skill, alignment (an index into kAlignments), a thief's skill points,
// a mage's known spells and a caster's memorised ones (one entry per copy).
struct Build {
  std::array<int, kAbilities> bought{};  // what each ability has over kBase (-6..9), before the race
  int extra = 0;                         // the strength roll's 18/xx (0 = none, 100 = 18/00), used only by StrengthExtra
  Class cls = Class::Fighter;
  std::array<int, kSkills> stars{};
  int align = 4;
  int voice = 0;  // kVoices[voice - 1]; 0 = none, only when no voice files are installed (the screens offer no "None")
  std::array<int, kThiefSkills> thief{};
  std::vector<std::string> known, memorised;
};

// data/voicesets: file names and the sound slots of a CRE (0xA4) each of them fills.
constexpr const char* kVoices[] = {"MALE1", "MALE2", "MALE3", "MALE4", "MALE5", "FEMALE1", "FEMALE2", "FEMALE3", "FEMALE4"};
constexpr int kVoiceCount = 9, kSoundSlots = 100;
constexpr int kVoiceSlots[] = {6, 7, 8, 18, 19, 20, 26, 27, 28, 32, 33, 34, 35, 36, 66, 67, 68, 69, 76, 77, 78, 79, 80, 81, 82};
constexpr uint32_t kVoiceText = 0x00F5C100;  // our text numbers: kVoiceText + voice * 100 + slot, the first voice = 0

// The voice set a creature has, from the text number in its first voice slot (kVoiceText + voice * 100 + slot): 1..9, 0 = none or not ours.
inline int VoiceOf(uint32_t first_slot_text) {
  const uint32_t n = first_slot_text - kVoiceText - kVoiceSlots[0];
  return first_slot_text >= kVoiceText + kVoiceSlots[0] && n % kSoundSlots == 0 && n / kSoundSlots < kVoiceCount ? static_cast<int>(n / kSoundSlots) + 1 : 0;
}

// AD&D's numbers (PST's XPLEVEL.2DA has the same), for when the table can't be read: fighter, thief, mage, priest.
inline constexpr uint32_t kStartXpDefault[kClasses] = {4000, 2500, 5000, 3000};
// XPLEVEL.2DA (2DA V1.0: signature, default, the column labels 1, 2, 3.., then a row per class): the experience a class needs for
// `level`. Rows FIGHTER, THIEF, MAGE, PRIEST (or CLERIC). A class the table does not have, or a bad number, keeps the default; *found
// counts the ones read from it.
inline std::array<uint32_t, kClasses> XpForLevel(const std::string& table, int level, int* found = nullptr) {
  std::array<uint32_t, kClasses> out{};
  for (int c = 0; c < kClasses; ++c) out[c] = kStartXpDefault[c];
  if (found) *found = 0;
  if (table.rfind("2DA", 0) != 0) return out;
  std::istringstream in(table);
  std::string line;
  int n = 0, column = -1;
  static const char* const kRows[kClasses][2] = {{"FIGHTER", ""}, {"THIEF", ""}, {"MAGE", ""}, {"PRIEST", "CLERIC"}};
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::istringstream words(line);
    std::vector<std::string> w;
    for (std::string x; words >> x;) w.push_back(x);
    if (++n <= 2 || w.empty()) continue;
    if (column < 0) {  // the column labels
      for (size_t i = 0; i < w.size(); ++i)
        if (w[i] == std::to_string(level)) column = static_cast<int>(i) + 1;  // a row has its name first
      if (column < 0) return out;
      continue;
    }
    std::string name = w[0];
    for (char& ch : name) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    for (int c = 0; c < kClasses; ++c) {
      if (name != kRows[c][0] && name != kRows[c][1]) continue;
      if (static_cast<size_t>(column) >= w.size()) continue;
      char* end = nullptr;
      const unsigned long v = std::strtoul(w[column].c_str(), &end, 10);
      if (!end || *end || w[column].empty() || v > 100000000ul) continue;
      out[c] = static_cast<uint32_t>(v);
      if (found) ++*found;
    }
  }
  return out;
}

inline int StarsLeft(const Build& b) {
  int used = 0;
  for (int v : b.stars) used += v;
  return SkillsOf(b.cls).points - used;
}
// Spends what is left, first skill first (a caller that does not choose).
inline void FillStars(Build* b) {
  for (int i = 0; i < kSkills; ++i)
    while (StarsLeft(*b) > 0 && b->stars[i] < SkillsOf(b->cls).most[i]) ++b->stars[i];
}

inline int ThiefLeft(const Build& b) {
  if (b.cls != Class::Thief) return 0;
  int used = 0;
  for (int v : b.thief) used += v;
  return kThiefPoints - used;
}
// Spreads a thief's points evenly, the first skills first (a caller that does not choose).
inline void FillThief(Build* b) {
  for (int i = 0; ThiefLeft(*b) > 0; i = (i + 1) % kThiefSkills) b->thief[i] += kThiefStep;
}

inline int Score(const Build& b, int a) { return kBase + b.bought[a]; }
inline int Total(const Build& b) {
  int n = 0;
  for (int a = 0; a < kAbilities; ++a) n += Score(b, a);
  return n;
}

inline int Final(const Build& b, const Race& r, int a) {
  const int v = Score(b, a) + r.adj[a];
  return v < kFinalMin ? kFinalMin : v > kFinalMax ? kFinalMax : v;
}

// How many spells of level 1 and 2 a mage knows at kStartLevel: picked on the creation screen, as in Baldur's Gate II. A priest knows
// every priest spell of the levels it can cast (the engine gives them so: CGameSprite::AddNewSpellsPriest, lin 5445C0).
inline std::array<int, kSpellLevels> KnownMost(Class c) { return c == Class::Mage ? std::array<int, kSpellLevels>{4, 2} : std::array<int, kSpellLevels>{0, 0}; }
// Wisdom's extra priest spells (MXSPLWIS.2DA, AD&D's): first level at 13, 14 and 19, second level at 15 and 16; more can't be bought.
inline int PriestBonus(int wisdom, int level = 1) {
  if (level == 1) return wisdom < 13 ? 0 : wisdom < 14 ? 1 : wisdom < 19 ? 2 : 3;
  return wisdom < 15 ? 0 : wisdom < 16 ? 1 : 2;
}

// The class's prime ability must be at least 9 after the race: PST's own class change asks the same of the Nameless
// One (fighter Str, thief Dex, mage Int); a priest needs Wis.
inline int Prime(Class c) { return c == Class::Fighter ? kStr : c == Class::Thief ? kDex : c == Class::Mage ? kInt : kWis; }

// CRE 0x239, the xx of 18/xx: a fighter's with exactly 18.
inline int StrengthExtra(const Build& b, const Race& r) { return b.cls == Class::Fighter && Final(b, r, kStr) == 18 ? b.extra : 0; }

// die(n) = 1..n.
struct Rolled {
  std::array<int, kAbilities> score{};
  int extra = 0;
};
template <class Die>
Rolled RollAbilities(Class c, Die die) {
  Rolled out;
  for (int tries = 0; tries < 10000; ++tries) {
    int total = 0;
    for (int& v : out.score) total += v = die(6) + die(6) + die(6);
    if (total < kRollLeast || out.score[Prime(c)] < kPrimeLeast) continue;
    out.extra = die(kExtraMost);
    return out;
  }
  out.score = {13, 13, 13, 12, 12, 12};  // only with a broken die
  return out;
}

// Spells it memorises at kStartLevel, level 1 and 2 (MXSPLWIZ.2DA / MXSPLPRS.2DA at third level: 2 and 1; a priest's wisdom adds more).
inline std::array<int, kSpellLevels> SlotsOf(const Build& b, const Race& r) {
  if (b.cls == Class::Mage) return {2, 1};
  if (b.cls != Class::Priest) return {0, 0};
  const int wis = Final(b, r, kWis);
  return {2 + PriestBonus(wis, 1), 1 + PriestBonus(wis, 2)};
}
// Spells of `level` in `list`.
inline int CountLevel(const std::vector<std::string>& list, int level) {
  int n = 0;
  for (const auto& x : list) n += SpellLevel(x) == level;
  return n;
}
// The spells a caller that does not choose gets: a mage knows the first ones of each level and memorises the first it knows, a
// priest memorises Cure Light Wounds, Blessing, Curse.. and Aid, Cure Moderate Wounds.
inline void FillSpells(Build* b, const Race& r) {
  const auto most = KnownMost(b->cls), slots = SlotsOf(*b, r);
  b->known.clear(), b->memorised.clear();
  if (b->cls == Class::Mage)
    for (const char* x : kWizardSpells)
      if (CountLevel(b->known, SpellLevel(x)) < most[SpellLevel(x) - 1]) b->known.push_back(x);
  static const char* const kPriestFirst[] = {"SPPR102", "SPPR101", "SPPR103", "SPPR106"};
  static const char* const kPriestSecond[] = {"SPPR202", "SPPR201", "SPPR204"};
  for (int lv = 1; lv <= kSpellLevels; ++lv)
    for (int i = 0; i < slots[lv - 1]; ++i) {
      if (b->cls == Class::Priest) {
        b->memorised.push_back(lv == 1 ? kPriestFirst[i % 4] : kPriestSecond[i % 3]);
        continue;
      }
      std::vector<std::string> mine;
      for (const auto& k : b->known)
        if (SpellLevel(k) == lv) mine.push_back(k);
      if (!mine.empty()) b->memorised.push_back(mine[i % mine.size()]);
    }
}
// "" or the reason the spells can't be (a text key, as Problem's).
inline std::string SpellProblem(const Build& b, const Race& r) {
  const auto most = KnownMost(b.cls), slots = SlotsOf(b, r);
  for (size_t i = 0; i < b.known.size(); ++i) {
    if (b.cls != Class::Mage || !InList(kWizardSpells, b.known[i])) return "too_many";
    for (size_t j = 0; j < i; ++j)
      if (b.known[j] == b.known[i]) return "too_many";
  }
  for (const auto& m : b.memorised) {
    const bool ok = b.cls == Class::Priest ? InList(kPriestSpells, m)
                                           : b.cls == Class::Mage && std::find(b.known.begin(), b.known.end(), m) != b.known.end();
    if (!ok) return "too_many";
  }
  for (int lv = 1; lv <= kSpellLevels; ++lv) {
    if (CountLevel(b.known, lv) > most[lv - 1] || CountLevel(b.memorised, lv) > slots[lv - 1]) return "too_many";
    if (CountLevel(b.known, lv) < most[lv - 1] || CountLevel(b.memorised, lv) < slots[lv - 1]) return "spells_left";
  }
  return "";
}

// "" when the character can be made; otherwise the reason: a key of the text table's "cg" section (core/text_en.inc).
inline std::string Problem(const Build& b, const Race& r) {
  for (int a = 0; a < kAbilities; ++a)
    if (Score(b, a) < kScoreMin || Score(b, a) > kScoreMax) return "too_many";
  if (b.extra < 0 || b.extra > kExtraMost) return "too_many";
  if (Casts(b.cls) && !r.casts) return "no_caster";
  if (b.cls != Class::Fighter && r.fighter_only) return "fighter_only";
  if (!AllowsAlignment(b.cls, b.align)) return "no_lawful";
  if (Total(b) < kRollLeast) return "points_left";  // no roll is worse
  if (Final(b, r, Prime(b.cls)) < kPrimeLeast) return "prime";
  for (int i = 0; i < kSkills; ++i)
    if (b.stars[i] < 0 || b.stars[i] > SkillsOf(b.cls).most[i]) return "too_many";
  if (StarsLeft(b) < 0) return "too_many";
  if (StarsLeft(b) > 0) return "stars_left";
  for (int v : b.thief)
    if (v < 0 || v % kThiefStep || (v && b.cls != Class::Thief)) return "too_many";
  if (ThiefLeft(b) < 0) return "too_many";
  if (ThiefLeft(b) > 0) return "thief_left";
  return SpellProblem(b, r);
}

// Faces: the game's own companions' and the heroes'. The panel gives a hero their own. The bottom bar shows WMP<code>.BAM, the record screen
// STP<sheet>.MOS. The engine takes the bar's from the creature file, the sheet's from the body.
struct Face {
  const char* code;
  const char* sheet;
};
inline constexpr Face kFaces[] = {{"NAM1", "NOF"}, {"ANN", "ANN"}, {"FFG", "FFG"}, {"DKK", "DKK"},
                                  {"IGY", "IGY"},  {"VHA", "VHA"}, {"MRT", "MRT"}, {"NDM", "NDM"},
                                  // the heroes', in kHeroes order (chargen_body.h): each there only with the hero's art
                                  {"AMZ", "ALF"},  {"ASN", "SLF"}, {"BRB", "BLF"}, {"DRU", "DLF"},
                                  {"NEC", "NLF"},  {"PAL", "PLF"}, {"SOR", "CLF"}, {"WRL", "WLF"}};
constexpr int kFaceCount = static_cast<int>(sizeof(kFaces) / sizeof(kFaces[0]));
constexpr int kCompanionFaces = 8;
constexpr int FaceOfHero(int hero) { return kCompanionFaces + hero + 1; }  // from 1, as PSTF_CgCreate counts

// The record screen's picture for a creature whose bar face is `large` (WMPxxx); "" = not one of ours.
inline std::string SheetFor(const std::string& large) {
  for (const Face& f : kFaces)
    if (large == std::string("WMP") + f.code) return std::string("STP") + f.sheet;
  return "";
}

// A name as typed: control characters dropped, spaces at the ends trimmed, cut to what the save file keeps (31 bytes of
// UTF-8, never inside a character). "" = no usable name.
constexpr size_t kNameBytes = 31;
inline std::string CleanName(const std::string& typed) {
  std::string s;
  for (char c : typed)
    if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F) s += c;
  const size_t a = s.find_first_not_of(' ');
  if (a == std::string::npos) return "";
  s = s.substr(a);
  if (s.size() > kNameBytes) {
    size_t n = kNameBytes;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    s.resize(n);
  }
  return s.substr(0, s.find_last_not_of(' ') + 1);
}

// The races whose bodies are in the game: has(resref) = that BAM exists.
template <class Has>
std::vector<Race> Available(const std::vector<Race>& all, Has has) {
  std::vector<Race> out;
  for (const Race& r : all)
    if (r.needs.empty() || has(r.needs)) out.push_back(r);
  return out;
}

// Multiplayer: the engine tells the other players only which creature file to load, so the host first sends what goes in it
// as one chat line, "... [PFCG:<file>:<script name's hex>:<race>:<class>:<face>:<six abilities, the 18/xx>:<alignment 1..9><five stars><voice 0..9>:
// <four thief points>/<known spells>/<memorised spells>:<name>]", a spell as W107 (SPWI107) or P102 (SPPR102), "." between them.
struct Announcement {
  int file = 0, face = 1;
  uint32_t script = 0;
  std::string race, name;
  Build build;
};
constexpr char kAnnounceMark[] = "[PFCG:";

inline std::string Announce(const Announcement& a) {
  char hex[16];
  std::snprintf(hex, sizeof hex, "%08X", static_cast<unsigned>(a.script));
  std::string s = kAnnounceMark + std::to_string(a.file) + ":" + hex + ":" + a.race + ":" +
                  std::to_string(static_cast<int>(a.build.cls) + 1) + ":" + std::to_string(a.face) + ":";
  for (int i = 0; i < kAbilities; ++i) s += std::to_string(Score(a.build, i)) + ",";
  s += std::to_string(a.build.extra) + ":" + std::to_string(a.build.align + 1);
  for (int v : a.build.stars) s += std::to_string(v);
  s += std::to_string(a.build.voice) + ":";
  for (int i = 0; i < kThiefSkills; ++i) s += (i ? "," : "") + std::to_string(a.build.thief[i]);
  auto spells = [&](const std::vector<std::string>& v) {
    std::string t;
    for (const auto& x : v) t += (t.empty() ? "" : ".") + std::string(x.compare(0, 4, "SPWI") == 0 ? "W" : "P") + x.substr(4);
    return t;
  };
  return s + "/" + spells(a.build.known) + "/" + spells(a.build.memorised) + ":" + a.name + "]";
}

// The line comes from another player's PC: false for anything that is not whole and in range (the race and the point buy
// are the caller's to check).
inline bool ReadAnnouncement(const std::string& line, int files, Announcement* out) {
  size_t at = line.find(kAnnounceMark);
  const size_t end = line.rfind(']');
  if (at == std::string::npos || end == std::string::npos || end < at) return false;
  at += sizeof(kAnnounceMark) - 1;
  std::vector<std::string> c;
  while (c.size() < 8) {
    const size_t b = line.find(':', at);
    if (b == std::string::npos || b > end) return false;
    c.push_back(line.substr(at, b - at));
    at = b + 1;
  }
  auto number = [](const std::string& t, int base, unsigned long max, unsigned long* v) {
    if (t.empty() || t.size() > 8 || t.find_first_not_of("0123456789ABCDEF") != std::string::npos) return false;
    char* e = nullptr;
    *v = std::strtoul(t.c_str(), &e, base);
    return *e == 0 && *v <= max;
  };
  Announcement a;
  unsigned long v = 0;
  if (!number(c[0], 10, files - 1, &v)) return false;
  a.file = static_cast<int>(v);
  if (!number(c[1], 16, 0xFFFFFFFFul, &v)) return false;
  a.script = static_cast<uint32_t>(v);
  a.race = c[2];
  if (!number(c[3], 10, kClasses, &v) || !v) return false;
  a.build.cls = static_cast<Class>(v - 1);
  if (!number(c[4], 10, kFaceCount, &v) || !v) return false;
  a.face = static_cast<int>(v);
  std::istringstream scores(c[5]);
  std::string t;
  int n = 0;
  while (std::getline(scores, t, ',')) {
    if (n > kAbilities || !number(t, 10, n < kAbilities ? kScoreMax : kExtraMost, &v)) return false;
    (n < kAbilities ? a.build.bought[n] : a.build.extra) = static_cast<int>(v) - (n < kAbilities ? kBase : 0);
    ++n;
  }
  if (c[6].size() != 2 + kSkills || c[6].find_first_not_of("0123456789") != std::string::npos || c[6][0] == '0') return false;
  a.build.align = c[6][0] - '1';
  for (int i = 0; i < kSkills; ++i) a.build.stars[i] = c[6][1 + i] - '0';
  a.build.voice = c[6][1 + kSkills] - '0';
  if (n != kAbilities + 1) return false;
  // the thief's points and the spells
  std::vector<std::string> part;
  for (size_t p = 0;;) {
    const size_t q = c[7].find('/', p);
    part.push_back(c[7].substr(p, q == std::string::npos ? std::string::npos : q - p));
    if (q == std::string::npos) break;
    p = q + 1;
  }
  if (part.size() != 3) return false;
  std::istringstream thief(part[0]);
  n = 0;
  while (std::getline(thief, t, ',')) {
    if (n >= kThiefSkills || !number(t, 10, kThiefPoints, &v)) return false;
    a.build.thief[n++] = static_cast<int>(v);
  }
  if (n != kThiefSkills) return false;
  auto spells = [&](const std::string& list, std::vector<std::string>* out, size_t most) {
    std::istringstream in(list);
    for (std::string x; std::getline(in, x, '.');) {
      if (x.size() != 4 || (x[0] != 'W' && x[0] != 'P') || x.find_first_not_of("0123456789", 1) != std::string::npos) return false;
      out->push_back((x[0] == 'W' ? "SPWI" : "SPPR") + x.substr(1));
      if (out->size() > most) return false;
    }
    return true;
  };
  if (!spells(part[1], &a.build.known, 16) || !spells(part[2], &a.build.memorised, 16)) return false;
  a.name = CleanName(line.substr(at, end - at));
  if (a.name.empty()) return false;
  *out = a;
  return true;
}

// Multiplayer: a change made on the Customize screen (the record screen's button for our characters) goes to the other players the
// same way, "[PFCU:<script name's hex>:<race id, "" = as it is>:<voice 0..9, 0 = as it is>]".
struct Customization {
  uint32_t script = 0;
  std::string race;
  int voice = 0;
};
constexpr char kCustomMark[] = "[PFCU:";

// A guest asks the host for a change the same way, with kCustomAskMark: the host makes it and sends it on with kCustomMark.
constexpr char kCustomAskMark[] = "[PFCV:";

inline std::string AnnounceCustom(const Customization& c, const char* mark = kCustomMark) {
  char hex[16];
  std::snprintf(hex, sizeof hex, "%08X", static_cast<unsigned>(c.script));
  return mark + std::string(hex) + ":" + c.race + ":" + std::to_string(c.voice) + "]";
}

// From another player's PC: false for anything that is not whole and in range (the race is the caller's to check).
inline bool ReadCustom(const std::string& line, Customization* out, const char* mark = kCustomMark) {
  size_t at = line.find(mark);
  const size_t end = line.rfind(']');
  if (at == std::string::npos || end == std::string::npos || end < at) return false;
  at += std::char_traits<char>::length(mark);
  const std::string body = line.substr(at, end - at);
  const size_t a = body.find(':'), b = a == std::string::npos ? a : body.find(':', a + 1);
  if (b == std::string::npos || body.find(':', b + 1) != std::string::npos) return false;
  const std::string hex = body.substr(0, a), race = body.substr(a + 1, b - a - 1), voice = body.substr(b + 1);
  if (hex.size() != 8 || hex.find_first_not_of("0123456789ABCDEF") != std::string::npos) return false;
  if (voice.size() != 1 || voice[0] < '0' || voice[0] > '0' + kVoiceCount) return false;
  if (race.size() > 32 || race.find_first_not_of("abcdefghijklmnopqrstuvwxyz_0123456789") != std::string::npos) return false;
  Customization c;
  c.script = static_cast<uint32_t>(std::strtoul(hex.c_str(), nullptr, 16));
  c.race = race;
  c.voice = voice[0] - '0';
  *out = c;
  return true;
}

// Multiplayer: a guest's new character. Only the host's game can make a creature, so a guest asks for it in a chat line with every choice
// in it, "[PFCQ:0:00000000:<race>:..." (Announce's form; the host picks the file and the script name), and the host makes it and
// announces it as its own.
constexpr char kAskMark[] = "[PFCQ:";
inline std::string Ask(Announcement a) {
  a.file = 0, a.script = 0;
  return kAskMark + Announce(a).substr(sizeof(kAnnounceMark) - 1);
}
inline bool ReadAsk(const std::string& line, Announcement* out) {
  const size_t at = line.find(kAskMark);
  if (at == std::string::npos) return false;
  return ReadAnnouncement(kAnnounceMark + line.substr(at + sizeof(kAskMark) - 1), 1, out);
}

// Can the body show the weapon whose item animation code (ITM 0x22) starts with `letter`? A body with the weapon drawn in shows
// its own whatever is equipped (true).
inline bool ShowsWeapon(const Race& r, char letter) {
  return r.weapons.empty() || r.weapons.find(letter) != std::string::npos;
}

}  // namespace pstf::chargen
