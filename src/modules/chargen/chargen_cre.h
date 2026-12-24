// SPDX-License-Identifier: GPL-2.0-or-later
// Character maker: the new character as a CRE V1.0 file (IESDP file_formats/ie_formats/cre_v1.htm), built from nothing;
// no game file is copied. Pure: tests/unit/test_chargen.cpp. A character of kStartLevel, made there as Baldur's Gate II makes one:
// the class's full hit die for the first level and an average roll for each later one, THAC0 and saves of that level (THAC0.2DA,
// SAVEWAR/SAVEROG/SAVEWIZ/SAVEPRS.2DA, AD&D's numbers), the experience of the level, a thief's skill points and a caster's spells;
// the engine's Level Up only comes at the next level. Its name is not in the file (a CRE only holds string numbers):
// with -1 there the engine shows the creature's own name text, which the module sets after the spawn.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "modules/chargen/chargen_body.h"
#include "modules/chargen/chargen_rules.h"

namespace pstf::chargen {

// The resources CreateCreature loads, PFCGN00.CRE to PFCGNFF.CRE. The engine lists its files at the start and keeps a
// creature file it has read, so each character of a session needs a file name of its own that was there at the start.
constexpr int kCreFiles = 256;
inline std::string CreName(int n) {
  const char* hex = "0123456789ABCDEF";
  return std::string("PFCGN") + hex[(n >> 4) & 15] + hex[n & 15];
}
inline constexpr char kScriptPrefix[] = "PFCG_";   // script names of our characters start so
constexpr size_t kCreHeader = 0x2D4, kCreKnown = 12, kCreInfo = 17 * 16, kCreMem = 12, kCreItem = 20, kCreItems = 7,
                 kCreEffect = 264, kCreSlots = 80;
constexpr int kMostKnown = 16, kMostMemorised = 12;
constexpr size_t kCreSize = kCreHeader + kCreKnown * kMostKnown + kCreInfo + kCreMem * kMostMemorised + kCreItem * kCreItems + kCreEffect * kSkills +
                            kCreSlots;  // the same for every build

struct ClassFacts {
  uint8_t ids, hp, roll;            // CLASS.IDS, full hit die (HPWAR/HPROG/HPWIZ/HPPRS.2DA), its average roll (rounded up)
  uint8_t thac0;                    // at kStartLevel
  uint8_t saves[5];                 // at kStartLevel: death, wands, polymorph, breath, spells
  const char* weapon;               // what it starts with ([dev] starting_gear)
};
inline const ClassFacts& FactsOf(Class c) {
  static const ClassFacts k[] = {{2, 10, 6, 18, {13, 15, 14, 16, 16}, "AX"},
                                 {4, 6, 4, 19, {13, 14, 12, 16, 15}, "KNIFE"},
                                 {1, 4, 3, 20, {14, 11, 13, 15, 12}, "KNIFE"},
                                 {3, 8, 5, 20, {10, 14, 13, 16, 15}, "CLUB"}};
  return k[static_cast<int>(c)];
}
// Hit points at kStartLevel, before constitution (the engine adds that).
inline int StartHp(Class c) { return FactsOf(c).hp + (kStartLevel - 1) * FactsOf(c).roll; }

// What a caster starts with: a mage the spells picked to know and to memorise; a priest knows every priest spell of the first two
// levels and memorises the ones picked.
struct StartSpells {
  int kind = -1;  // 0 priest, 1 wizard
  std::array<int, kSpellLevels> base{}, slots{};  // the class's slots; with wisdom's (CRE: memorisable, memorisable after effects)
  std::vector<std::string> known, memorised;      // memorised: first level ones first
};
inline StartSpells SpellsOf(const Build& b, const Race& r) {
  if (!Casts(b.cls)) return {};
  StartSpells s;
  s.kind = b.cls == Class::Mage ? 1 : 0;
  s.slots = SlotsOf(b, r);
  s.base = {2, 1};
  if (b.cls == Class::Mage) s.known = b.known;
  else s.known.assign(std::begin(kPriestSpells), std::end(kPriestSpells));
  for (int lv = 1; lv <= kSpellLevels; ++lv)
    for (const auto& m : b.memorised)
      if (SpellLevel(m) == lv) s.memorised.push_back(m);
  if (s.known.size() > static_cast<size_t>(kMostKnown)) s.known.resize(kMostKnown);
  if (s.memorised.size() > static_cast<size_t>(kMostMemorised)) s.memorised.resize(kMostMemorised);
  return s;
}

// `xp` = the experience it starts with (kStartLevel's, XpForLevel). `gear` = one of each weapon its class can use.
inline std::vector<uint8_t> BuildCre(const Race& r, const Build& b, const Face& face, const std::string& script_name, uint32_t xp = 0, bool gear = false) {
  std::vector<uint8_t> f(kCreSize, 0);
  auto u8 = [&](size_t at, int v) { f[at] = static_cast<uint8_t>(v); };
  auto u16 = [&](size_t at, uint32_t v) { u8(at, v & 255), u8(at + 1, (v >> 8) & 255); };
  auto u32 = [&](size_t at, uint32_t v) { u16(at, v & 0xFFFF), u16(at + 2, v >> 16); };
  auto text = [&](size_t at, const std::string& s, size_t n) { std::memcpy(&f[at], s.data(), (std::min)(s.size(), n)); };
  const ClassFacts& c = FactsOf(b.cls);
  const StartSpells spells = SpellsOf(b, r);
  text(0, "CRE V1.0", 8);
  u32(0x08, 0xFFFFFFFF), u32(0x0C, 0xFFFFFFFF);  // names
  u32(0x18, xp);
  u16(0x24, StartHp(b.cls)), u16(0x26, StartHp(b.cls));
  const bool hero = HeroOf(BodyOf(static_cast<int>(r.anim))) >= 0;
  u32(0x28, r.anim);
  for (int i = 0; i < 7; ++i) u8(0x2C + i, r.colours[i]);
  u8(0x33, 1);  // effects in EFF V2 form
  text(0x34, std::string("AMP") + (std::strcmp(face.code, "NAM1") ? face.code : "NM1"), 8);
  text(0x3C, std::string("WMP") + face.code, 8);
  u16(0x46, 10), u16(0x48, 10);  // armour class
  u8(0x52, c.thac0), u8(0x53, 1);  // THAC0, attacks
  for (int i = 0; i < 5; ++i) u8(0x54 + i, c.saves[i]);
  for (int i = 0; i < kThiefSkills; ++i) u8(kThiefAt[i], b.cls == Class::Thief ? b.thief[i] : 0);
  for (int i = 0; i < 100; ++i) u32(0xA4 + 4 * i, 0xFFFFFFFF);  // no voice lines
  if (b.voice >= 1 && b.voice <= kVoiceCount)
    for (int slot : kVoiceSlots) u32(0xA4 + 4 * slot, kVoiceText + (b.voice - 1) * kSoundSlots + slot);
  u8(0x234, kStartLevel), u8(0x235, 1), u8(0x236, 1);          // levels: the class's, the other two unused
  u8(0x237, r.gender);
  u8(0x238, Final(b, r, kStr)), u8(0x239, StrengthExtra(b, r)), u8(0x23A, Final(b, r, kInt)), u8(0x23B, Final(b, r, kWis));
  u8(0x23C, Final(b, r, kDex)), u8(0x23D, Final(b, r, kCon)), u8(0x23E, Final(b, r, kCha));
  u8(0x23F, 10), u8(0x240, 5), u8(0x241, 255);  // morale, where it breaks, no racial enemy
  u16(0x242, 60);                               // morale recovery
  u32(0x244, 0x40000000);                       // no kit
  for (size_t at : {0x250, 0x258, 0x260, 0x268}) text(at, "None", 8);  // scripts
  u8(0x270, 128), u8(0x271, r.general), u8(0x272, r.race), u8(0x273, c.ids), u8(0x274, 1), u8(0x275, r.gender);
  u8(0x27B, kAlignments[b.align]);
  u32(0x27C, 0xFFFFFFFF);
  text(0x280, script_name, 31);
  // tables behind the header
  size_t at = kCreHeader;
  u32(0x2A0, static_cast<uint32_t>(at)), u32(0x2A4, static_cast<uint32_t>(spells.known.size()));
  for (size_t i = 0; i < spells.known.size(); ++i)
    text(at + kCreKnown * i, spells.known[i], 8), u16(at + kCreKnown * i + 8, SpellLevel(spells.known[i]) - 1), u16(at + kCreKnown * i + 10, spells.kind);
  at += kCreKnown * kMostKnown;
  u32(0x2A8, static_cast<uint32_t>(at)), u32(0x2AC, 17);
  int n = 0;
  uint32_t mem = 0;
  for (int kind = 0; kind < 3; ++kind)                                     // priest 7, wizard 9, innate 1
    for (int lv = 0; lv < (kind == 0 ? 7 : kind == 1 ? 9 : 1); ++lv, ++n) {
      const bool has = kind == spells.kind && lv < kSpellLevels;
      const uint32_t count = has ? static_cast<uint32_t>(CountLevel(spells.memorised, lv + 1)) : 0;
      const size_t o = at + 16 * n;
      u16(o, lv), u16(o + 2, has ? spells.base[lv] : 0), u16(o + 4, has ? spells.slots[lv] : 0), u16(o + 6, kind), u32(o + 8, mem), u32(o + 12, count);
      mem += count;
    }
  at += kCreInfo;
  u32(0x2B0, static_cast<uint32_t>(at)), u32(0x2B4, static_cast<uint32_t>(spells.memorised.size()));
  for (size_t i = 0; i < spells.memorised.size(); ++i) text(at + kCreMem * i, spells.memorised[i], 8), u32(at + kCreMem * i + 8, 1);
  at += kCreMem * kMostMemorised;
  // It starts with nothing. `gear` ([dev] starting_gear, for testing): weapons by slot (9..12 in hand, 21.. bag). The heroes get
  // one of each kind they can use, the best one in hand (fists: nothing).
  std::array<int, 38> slot;
  slot.fill(-1);
  int items = 0;
  auto give = [&](int where, const char* res) {
    text(at + kCreItem * items, res, 8), u32(at + kCreItem * items + 16, 1);  // identified
    slot[where] = items++;
  };
  if (gear && hero) {
    const auto& most = SkillsOf(b.cls).most;
    int best = 0;
    for (int i = 1; i < kSkills; ++i)
      if (b.stars[i] > b.stars[best]) best = i;
    int where = 9;
    if (best) give(where, kSkillFacts[best].item);
    ++where;
    for (int i = 1; i < kSkills; ++i)
      if (i != best && most[i] && where < 13) give(where++, kSkillFacts[i].item);
    if (!best) give(23, kSkillFacts[kClubs].item);
  } else if (gear) {
    give(9, c.weapon);
  }
  u32(0x2BC, static_cast<uint32_t>(at)), u32(0x2C0, items);
  at += kCreItem * kCreItems;
  // weapon skills: effect 233, for good, as the companions' own files have them
  u32(0x2C4, static_cast<uint32_t>(at));
  int effects = 0;
  for (int i = 0; i < kSkills; ++i) {
    if (!b.stars[i]) continue;
    const size_t o = at + kCreEffect * effects++;
    u32(o + 0x08, 233), u32(o + 0x0C, 1), u32(o + 0x14, b.stars[i]), u32(o + 0x18, kSkillFacts[i].prof);
    u16(o + 0x1C, 9), u16(o + 0x24, 100);
  }
  u32(0x2C8, effects);
  at += kCreEffect * kSkills;
  u32(0x2B8, static_cast<uint32_t>(at));
  for (int i = 0; i < 40; ++i) u16(at + 2 * i, i < 38 ? static_cast<uint16_t>(slot[i]) : 0);  // the first weapon slot is selected
  text(0x2CC, "None", 8);  // dialogue
  return f;
}

}  // namespace pstf::chargen
