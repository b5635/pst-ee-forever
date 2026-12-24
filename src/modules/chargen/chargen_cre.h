// SPDX-License-Identifier: GPL-2.0-or-later
// Character maker: the new character as a CRE V1.0 file (IESDP file_formats/ie_formats/cre_v1.htm), built from nothing;
// no game file is copied. Pure: tests/unit/test_chargen.cpp. A first level character: the class's full hit die, THAC0
// 20, the first column of SAVEWAR/SAVEROG/SAVEWIZ/SAVEPRS.2DA, with the experience of kStartLevel (the engine's Level Up does the rest). Its name is not in the file (a CRE only holds string numbers):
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
constexpr int kMostKnown = 6, kMostMemorised = 4;
constexpr size_t kCreSize = kCreHeader + kCreKnown * kMostKnown + kCreInfo + kCreMem * kMostMemorised + kCreItem * kCreItems + kCreEffect * kSkills +
                            kCreSlots;  // the same for every build

struct ClassFacts {
  uint8_t ids, hp;                  // CLASS.IDS, full hit die (HPWAR/HPROG/HPWIZ/HPPRS.2DA)
  uint8_t saves[5];                 // death, wands, polymorph, breath, spells
  const char* weapon;               // what it starts with
};
inline const ClassFacts& FactsOf(Class c) {
  static const ClassFacts k[] = {{2, 10, {14, 16, 15, 17, 17}, "AX"},
                                 {4, 6, {13, 14, 12, 16, 15}, "KNIFE"},
                                 {1, 4, {14, 11, 13, 15, 12}, "KNIFE"},
                                 {3, 8, {10, 14, 13, 16, 15}, "CLUB"}};
  return k[static_cast<int>(c)];
}

// What a caster starts with. A mage knows and has memorised Magic Missile. A priest knows every first level priest spell, as Grace
// does and as the engine adds the later levels' (CGameSprite::AddNewSpellsPriest, lin 5445C0), and has memorised one, plus the
// first level spells wisdom adds (MXSPLPRS.2DA, MXSPLWIS.2DA), in the order below.
inline int PriestBonus(int wisdom) { return wisdom < 13 ? 0 : wisdom < 14 ? 1 : wisdom < 19 ? 2 : 3; }  // to 22; more can't be bought
struct StartSpells {
  int kind = -1, slots = 0, with_bonus = 0;  // 0 priest, 1 wizard
  std::vector<const char*> known, memorised;
};
inline StartSpells SpellsOf(const Build& b, const Race& r) {
  if (b.cls == Class::Mage) return {1, 1, 1, {"SPWI107"}, {"SPWI107"}};
  if (b.cls != Class::Priest) return {};
  StartSpells s{0, 1, 1 + PriestBonus(Final(b, r, kWis)), {"SPPR101", "SPPR102", "SPPR103", "SPPR104", "SPPR105", "SPPR106"}, {}};
  static const char* const kFirst[kMostMemorised] = {"SPPR102", "SPPR101", "SPPR102", "SPPR103"};  // Cure Light Wounds, Blessing, Curse
  s.memorised.assign(kFirst, kFirst + s.with_bonus);
  return s;
}

// `xp` = the experience it starts with (kStartLevel's, XpForLevel): the engine's Level Up takes it there.
inline std::vector<uint8_t> BuildCre(const Race& r, const Build& b, const Face& face, const std::string& script_name, uint32_t xp = 0) {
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
  u16(0x24, c.hp), u16(0x26, c.hp);
  const bool hero = HeroOf(BodyOf(static_cast<int>(r.anim))) >= 0;
  u32(0x28, r.anim);
  for (int i = 0; i < 7; ++i) u8(0x2C + i, r.colours[i]);
  u8(0x33, 1);  // effects in EFF V2 form
  text(0x34, std::string("AMP") + (std::strcmp(face.code, "NAM1") ? face.code : "NM1"), 8);
  text(0x3C, std::string("WMP") + face.code, 8);
  u16(0x46, 10), u16(0x48, 10);  // armour class
  u8(0x52, 20), u8(0x53, 1);     // THAC0, attacks
  for (int i = 0; i < 5; ++i) u8(0x54 + i, c.saves[i]);
  for (int i = 0; i < 100; ++i) u32(0xA4 + 4 * i, 0xFFFFFFFF);  // no voice lines
  if (b.voice >= 1 && b.voice <= kVoiceCount)
    for (int slot : kVoiceSlots) u32(0xA4 + 4 * slot, kVoiceText + (b.voice - 1) * kSoundSlots + slot);
  for (int i = 0; i < 3; ++i) u8(0x234 + i, 1);                 // levels
  u8(0x237, r.gender);
  u8(0x238, Final(b, r, kStr)), u8(0x23A, Final(b, r, kInt)), u8(0x23B, Final(b, r, kWis));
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
  for (size_t i = 0; i < spells.known.size(); ++i) text(at + kCreKnown * i, spells.known[i], 8), u16(at + kCreKnown * i + 10, spells.kind);
  at += kCreKnown * kMostKnown;
  u32(0x2A8, static_cast<uint32_t>(at)), u32(0x2AC, 17);
  int n = 0;
  uint32_t mem = 0;
  for (int kind = 0; kind < 3; ++kind)                                     // priest 7, wizard 9, innate 1
    for (int lv = 0; lv < (kind == 0 ? 7 : kind == 1 ? 9 : 1); ++lv, ++n) {
      const bool has = kind == spells.kind && lv == 0;
      const uint32_t count = has ? static_cast<uint32_t>(spells.memorised.size()) : 0;
      const size_t o = at + 16 * n;
      u16(o, lv), u16(o + 2, has ? spells.slots : 0), u16(o + 4, has ? spells.with_bonus : 0), u16(o + 6, kind), u32(o + 8, mem), u32(o + 12, count);
      mem += count;
    }
  at += kCreInfo;
  u32(0x2B0, static_cast<uint32_t>(at)), u32(0x2B4, static_cast<uint32_t>(spells.memorised.size()));
  for (size_t i = 0; i < spells.memorised.size(); ++i) text(at + kCreMem * i, spells.memorised[i], 8), u32(at + kCreMem * i + 8, 1);
  at += kCreMem * kMostMemorised;
  // What it starts with, by slot (1 armour, 9..12 weapons, 21.. bag). The heroes have a weapon of each kind they can use, the
  // best one in hand (fists: nothing), wear the lightest armour their class can and have the others it can in the bag.
  std::array<int, 38> slot;
  slot.fill(-1);
  int items = 0;
  auto give = [&](int where, const char* res) {
    text(at + kCreItem * items, res, 8), u32(at + kCreItem * items + 16, 1);  // identified
    slot[where] = items++;
  };
  if (hero) {
    const uint32_t me = b.cls == Class::Mage ? kNoMage : b.cls == Class::Thief ? kNoThief : 0;
    const auto& most = SkillsOf(b.cls).most;
    if (!(kArmours[0].barred & me)) give(1, kArmours[0].res);
    int best = 0;
    for (int i = 1; i < kSkills; ++i)
      if (b.stars[i] > b.stars[best]) best = i;
    int where = 9;
    if (best) give(where, kSkillFacts[best].item);
    ++where;
    for (int i = 1; i < kSkills; ++i)
      if (i != best && most[i] && where < 13) give(where++, kSkillFacts[i].item);
    for (int i = 1; i < 3; ++i)
      if (!(kArmours[i].barred & me)) give(20 + i, kArmours[i].res);
    if (!best) give(23, kSkillFacts[kClubs].item);
  } else {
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
