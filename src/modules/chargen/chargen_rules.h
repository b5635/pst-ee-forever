// SPDX-License-Identifier: GPL-2.0-or-later
// Character maker (docs/MULTIPLAYER_PLAN.md "Character maker"): the pure rules. Races come from
// data/chargen/races.tsv, abilities are point buy from a base of 9 like the Nameless One's own creation (21 points,
// at most 18 before racial adjustment). No engine access: tests/unit/test_chargen.cpp. The panel is chargen_menu.h, the
// creature file chargen_cre.h, and chargen_module.cpp spawns and joins it.
#pragma once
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

constexpr int kBase = 9, kPool = 21, kBuyMax = 18, kFinalMin = 3, kFinalMax = 25;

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
// Points at first level (PROFS.2DA) and the most a skill takes then (WEAPPROF.2DA, at most PROFSMAX.2DA's first level).
struct SkillRule {
  int points;
  std::array<int, kSkills> most;
};
inline const SkillRule& SkillsOf(Class c) {
  static const SkillRule k[] = {{4, {2, 2, 2, 2, 2}}, {2, {0, 0, 1, 0, 1}}, {1, {0, 0, 1, 0, 0}}, {2, {0, 0, 0, 1, 1}}};
  return k[static_cast<int>(c)];
}

// ALIGNMEN.IDS, in the order the panel lists them. A thief can't be lawful (ALIGNMNT.2DA).
inline constexpr uint8_t kAlignments[9] = {0x11, 0x12, 0x13, 0x21, 0x22, 0x23, 0x31, 0x32, 0x33};
inline constexpr const char* kAlignmentKeys[9] = {"lg", "ln", "le", "ng", "nn", "ne", "cg", "cn", "ce"};
inline bool AllowsAlignment(Class c, int align) { return align >= 0 && align < 9 && (c != Class::Thief || align > 2); }

// Points bought per ability (0 = the base 9), stars per weapon skill, alignment (an index into kAlignments).
struct Build {
  std::array<int, kAbilities> bought{};
  Class cls = Class::Fighter;
  std::array<int, kSkills> stars{};
  int align = 4;
  int voice = 0;  // kVoices[voice - 1]; 0 = none, only when no voice files are installed (the screens offer no "None")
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

// A new character starts at this level: the creature file carries the class's experience for it (XPLEVEL.2DA) and the engine's own
// Level Up on the record screen takes it there, with its own hit point rolls, saves, THAC0, spells and thief skills.
constexpr int kStartLevel = 3;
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

inline int PointsLeft(const Build& b) {
  int used = 0;
  for (int v : b.bought) used += v;
  return kPool - used;
}

// Can one more point go into ability a / come out of it?
inline bool CanRaise(const Build& b, int a) { return PointsLeft(b) > 0 && kBase + b.bought[a] < kBuyMax; }
inline bool CanLower(const Build& b, int a) { return b.bought[a] > 0; }

inline int Final(const Build& b, const Race& r, int a) {
  const int v = kBase + b.bought[a] + r.adj[a];
  return v < kFinalMin ? kFinalMin : v > kFinalMax ? kFinalMax : v;
}

// The class's prime ability must be at least 9 after the race: PST's own class change asks the same of the Nameless
// One (fighter Str, thief Dex, mage Int); a priest needs Wis.
inline int Prime(Class c) { return c == Class::Fighter ? kStr : c == Class::Thief ? kDex : c == Class::Mage ? kInt : kWis; }

// "" when the character can be made; otherwise the reason: a key of the text table's "cg" section (core/text_en.inc).
inline std::string Problem(const Build& b, const Race& r) {
  if (PointsLeft(b) < 0) return "too_many";
  for (int a = 0; a < kAbilities; ++a)
    if (b.bought[a] < 0 || kBase + b.bought[a] > kBuyMax) return "too_many";
  if (Casts(b.cls) && !r.casts) return "no_caster";
  if (b.cls != Class::Fighter && r.fighter_only) return "fighter_only";
  if (!AllowsAlignment(b.cls, b.align)) return "no_lawful";
  if (PointsLeft(b) > 0) return "points_left";
  if (Final(b, r, Prime(b.cls)) < 9) return "prime";
  for (int i = 0; i < kSkills; ++i)
    if (b.stars[i] < 0 || b.stars[i] > SkillsOf(b.cls).most[i]) return "too_many";
  if (StarsLeft(b) < 0) return "too_many";
  if (StarsLeft(b) > 0) return "stars_left";
  return "";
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
// as one chat line, "... [PFCG:<file>:<script name's hex>:<race>:<class>:<face>:<six bought>:<alignment 1..9><five stars><voice 0..9>:<name>]".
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
  for (int i = 0; i < kAbilities; ++i) s += (i ? "," : "") + std::to_string(a.build.bought[i]);
  s += ":" + std::to_string(a.build.align + 1);
  for (int v : a.build.stars) s += std::to_string(v);
  return s + std::to_string(a.build.voice) + ":" + a.name + "]";
}

// The line comes from another player's PC: false for anything that is not whole and in range (the race and the point buy
// are the caller's to check).
inline bool ReadAnnouncement(const std::string& line, int files, Announcement* out) {
  size_t at = line.find(kAnnounceMark);
  const size_t end = line.rfind(']');
  if (at == std::string::npos || end == std::string::npos || end < at) return false;
  at += sizeof(kAnnounceMark) - 1;
  std::vector<std::string> c;
  while (c.size() < 7) {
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
  std::istringstream bought(c[5]);
  std::string t;
  int n = 0;
  while (std::getline(bought, t, ',')) {
    if (n >= kAbilities || !number(t, 10, kPool, &v)) return false;
    a.build.bought[n++] = static_cast<int>(v);
  }
  if (c[6].size() != 2 + kSkills || c[6].find_first_not_of("0123456789") != std::string::npos || c[6][0] == '0') return false;
  a.build.align = c[6][0] - '1';
  for (int i = 0; i < kSkills; ++i) a.build.stars[i] = c[6][1 + i] - '0';
  a.build.voice = c[6][1 + kSkills] - '0';
  a.name = CleanName(line.substr(at, end - at));
  if (n != kAbilities || a.name.empty()) return false;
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
