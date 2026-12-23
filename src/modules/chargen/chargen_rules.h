// SPDX-License-Identifier: GPL-2.0-or-later
// Character maker (docs/MULTIPLAYER_PLAN.md "Character maker"): the pure rules. Races come from
// data/chargen/races.tsv, abilities are point buy from a base of 9 like the Nameless One's own creation (21 points,
// at most 18 before racial adjustment). No engine access: tests/unit/test_chargen.cpp. The panel is chargen_menu.h, the
// creature file chargen_cre.h, and chargen_module.cpp spawns and joins it.
#pragma once
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace pstf::chargen {

enum Ability { kStr, kDex, kCon, kInt, kWis, kCha, kAbilities };
enum class Class { Fighter, Thief, Mage };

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
    if (c.size() < 16) {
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
    if (c.size() > 16) r.note = c[16];
    if (!ok) {
      if (bad) bad->push_back("line " + std::to_string(n) + ": bad value");
      continue;
    }
    out.push_back(r);
  }
  return out;
}

// Points bought per ability (0 = the base 9).
struct Build {
  std::array<int, kAbilities> bought{};
  Class cls = Class::Fighter;
};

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
// One (fighter Str, thief Dex, mage Int).
inline int Prime(Class c) { return c == Class::Fighter ? kStr : c == Class::Thief ? kDex : kInt; }

// "" when the character can be made; otherwise the reason: a key of the text table's "cg" section (core/text_en.inc).
inline std::string Problem(const Build& b, const Race& r) {
  if (PointsLeft(b) < 0) return "too_many";
  for (int a = 0; a < kAbilities; ++a)
    if (b.bought[a] < 0 || kBase + b.bought[a] > kBuyMax) return "too_many";
  if (PointsLeft(b) > 0) return "points_left";
  if (Final(b, r, Prime(b.cls)) < 9) return "prime";
  if (b.cls == Class::Mage && !r.casts) return "no_mage";
  return "";
}

// Faces the player can pick: the game's own companions'. The bottom bar shows WMP<code>.BAM, the record screen
// STP<sheet>.MOS. The engine takes the bar's from the creature file, the sheet's from the body.
struct Face {
  const char* code;
  const char* sheet;
};
inline constexpr Face kFaces[] = {{"NAM1", "NOF"}, {"ANN", "ANN"}, {"FFG", "FFG"}, {"DKK", "DKK"},
                                  {"IGY", "IGY"},  {"VHA", "VHA"}, {"MRT", "MRT"}, {"NDM", "NDM"}};
constexpr int kFaceCount = static_cast<int>(sizeof(kFaces) / sizeof(kFaces[0]));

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
// as one chat line, "... [PFCG:<file>:<script name's hex>:<race>:<class>:<face>:<six bought>:<name>]".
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
  return s + ":" + a.name + "]";
}

// The line comes from another player's PC: false for anything that is not whole and in range (the race and the point buy
// are the caller's to check).
inline bool ReadAnnouncement(const std::string& line, int files, Announcement* out) {
  size_t at = line.find(kAnnounceMark);
  const size_t end = line.rfind(']');
  if (at == std::string::npos || end == std::string::npos || end < at) return false;
  at += sizeof(kAnnounceMark) - 1;
  std::vector<std::string> c;
  while (c.size() < 6) {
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
  if (!number(c[3], 10, 3, &v) || !v) return false;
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
  a.name = CleanName(line.substr(at, end - at));
  if (n != kAbilities || a.name.empty()) return false;
  *out = a;
  return true;
}

// Can the body show the weapon whose item animation code (ITM 0x22) starts with `letter`? A body with the weapon drawn in shows
// its own whatever is equipped (true).
inline bool ShowsWeapon(const Race& r, char letter) {
  return r.weapons.empty() || r.weapons.find(letter) != std::string::npos;
}

}  // namespace pstf::chargen
