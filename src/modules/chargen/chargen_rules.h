// SPDX-License-Identifier: GPL-2.0-or-later
// Character maker (docs/MULTIPLAYER_PLAN.md "Character maker"): the pure rules. Races come from
// data/chargen/races.tsv, abilities are point buy from a base of 9 like the Nameless One's own creation (21 points,
// at most 18 before racial adjustment). No engine access: tests/unit/test_chargen.cpp. The panel and the spawn
// (CreateCreature + join, stats through the creature's own fields) are the next steps, not here yet.
#pragma once
#include <array>
#include <cstdint>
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
    if (c.size() < 12) {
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
    if (c.size() > 12) r.note = c[12];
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

// "" when the character can be made; otherwise the reason, for the panel.
inline std::string Problem(const Build& b, const Race& r) {
  if (PointsLeft(b) < 0) return "too many points spent";
  for (int a = 0; a < kAbilities; ++a)
    if (b.bought[a] < 0 || kBase + b.bought[a] > kBuyMax) return "an ability is out of range";
  if (PointsLeft(b) > 0) return "points left to spend";
  if (Final(b, r, Prime(b.cls)) < 9) return "the class's main ability is below 9";
  if (b.cls == Class::Mage && !r.casts) return "this race cannot be a mage: its body has no casting animation";
  return "";
}

// The races whose bodies are in the game: has(resref) = that BAM exists.
template <class Has>
std::vector<Race> Available(const std::vector<Race>& all, Has has) {
  std::vector<Race> out;
  for (const Race& r : all)
    if (r.needs.empty() || has(r.needs)) out.push_back(r);
  return out;
}

// Can the body show the weapon whose item animation code (ITM 0x22) starts with `letter`? A body with the weapon drawn in shows
// its own whatever is equipped (true).
inline bool ShowsWeapon(const Race& r, char letter) {
  return r.weapons.empty() || r.weapons.find(letter) != std::string::npos;
}

}  // namespace pstf::chargen
