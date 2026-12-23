// SPDX-License-Identifier: GPL-2.0-or-later
// Character maker: the new character as a CRE V1.0 file (IESDP file_formats/ie_formats/cre_v1.htm), built from nothing;
// no game file is copied. Pure: tests/unit/test_chargen.cpp. A first level character: the class's full hit die, THAC0
// 20, the first column of SAVEWAR/SAVEROG/SAVEWIZ.2DA. Its name is not in the file (a CRE only holds string numbers):
// with -1 there the engine shows the creature's own name text, which the module sets after the spawn.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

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
constexpr size_t kCreHeader = 0x2D4, kCreKnown = 12, kCreInfo = 17 * 16, kCreMem = 12, kCreItem = 20, kCreSlots = 80;
constexpr size_t kCreSize = kCreHeader + kCreKnown + kCreInfo + kCreMem + kCreItem + kCreSlots;  // the same for every build

struct ClassFacts {
  uint8_t ids, hp;                  // CLASS.IDS, full hit die (HPWAR/HPROG/HPWIZ.2DA)
  uint8_t saves[5];                 // death, wands, polymorph, breath, spells
  const char* weapon;               // what it starts with
};
inline const ClassFacts& FactsOf(Class c) {
  static const ClassFacts k[] = {{2, 10, {14, 16, 15, 17, 17}, "AX"},
                                 {4, 6, {13, 14, 12, 16, 15}, "KNIFE"},
                                 {1, 4, {14, 11, 13, 15, 12}, "KNIFE"}};
  return k[static_cast<int>(c)];
}

inline std::vector<uint8_t> BuildCre(const Race& r, const Build& b, const Face& face, const std::string& script_name) {
  std::vector<uint8_t> f(kCreSize, 0);
  auto u8 = [&](size_t at, int v) { f[at] = static_cast<uint8_t>(v); };
  auto u16 = [&](size_t at, uint32_t v) { u8(at, v & 255), u8(at + 1, (v >> 8) & 255); };
  auto u32 = [&](size_t at, uint32_t v) { u16(at, v & 0xFFFF), u16(at + 2, v >> 16); };
  auto text = [&](size_t at, const std::string& s, size_t n) { std::memcpy(&f[at], s.data(), (std::min)(s.size(), n)); };
  const ClassFacts& c = FactsOf(b.cls);
  const bool mage = b.cls == Class::Mage;
  text(0, "CRE V1.0", 8);
  u32(0x08, 0xFFFFFFFF), u32(0x0C, 0xFFFFFFFF);  // names
  u16(0x24, c.hp), u16(0x26, c.hp);
  u32(0x28, r.anim);
  for (int i = 0; i < 7; ++i) u8(0x2C + i, r.colours[i]);
  u8(0x33, 1);  // effects in EFF V2 form
  text(0x34, std::string("AMP") + (std::strcmp(face.code, "NAM1") ? face.code : "NM1"), 8);
  text(0x3C, std::string("WMP") + face.code, 8);
  u16(0x46, 10), u16(0x48, 10);  // armour class
  u8(0x52, 20), u8(0x53, 1);     // THAC0, attacks
  for (int i = 0; i < 5; ++i) u8(0x54 + i, c.saves[i]);
  for (int i = 0; i < 100; ++i) u32(0xA4 + 4 * i, 0xFFFFFFFF);  // no voice lines
  for (int i = 0; i < 3; ++i) u8(0x234 + i, 1);                 // levels
  u8(0x237, r.gender);
  u8(0x238, Final(b, r, kStr)), u8(0x23A, Final(b, r, kInt)), u8(0x23B, Final(b, r, kWis));
  u8(0x23C, Final(b, r, kDex)), u8(0x23D, Final(b, r, kCon)), u8(0x23E, Final(b, r, kCha));
  u8(0x23F, 10), u8(0x240, 5), u8(0x241, 255);  // morale, where it breaks, no racial enemy
  u16(0x242, 60);                               // morale recovery
  u32(0x244, 0x40000000);                       // no kit
  for (size_t at : {0x250, 0x258, 0x260, 0x268}) text(at, "None", 8);  // scripts
  u8(0x270, 128), u8(0x271, r.general), u8(0x272, r.race), u8(0x273, c.ids), u8(0x274, 1), u8(0x275, r.gender);
  u8(0x27B, 0x22);                                     // true neutral
  u32(0x27C, 0xFFFFFFFF);
  text(0x280, script_name, 31);
  // tables behind the header; a mage knows and has memorised Magic Missile
  size_t at = kCreHeader;
  u32(0x2A0, static_cast<uint32_t>(at)), u32(0x2A4, mage ? 1 : 0);
  text(at, "SPWI107", 8), u16(at + 10, 1);
  at += kCreKnown;
  u32(0x2A8, static_cast<uint32_t>(at)), u32(0x2AC, 17);
  int n = 0;
  uint32_t mem = 0;
  for (int kind = 0; kind < 3; ++kind)                                     // priest 7, wizard 9, innate 1
    for (int lv = 0; lv < (kind == 0 ? 7 : kind == 1 ? 9 : 1); ++lv, ++n) {
      const uint32_t slots = mage && kind == 1 && lv == 0 ? 1 : 0;
      const size_t o = at + 16 * n;
      u16(o, lv), u16(o + 2, slots), u16(o + 4, slots), u16(o + 6, kind), u32(o + 8, mem), u32(o + 12, slots);
      mem += slots;
    }
  at += kCreInfo;
  u32(0x2B0, static_cast<uint32_t>(at)), u32(0x2B4, mage ? 1 : 0);
  text(at, "SPWI107", 8), u32(at + 8, 1);
  at += kCreMem;
  u32(0x2BC, static_cast<uint32_t>(at)), u32(0x2C0, 1);
  u32(0x2C4, static_cast<uint32_t>(at)), u32(0x2C8, 0);  // no effects
  text(at, c.weapon, 8), u32(at + 16, 1);                // identified
  at += kCreItem;
  u32(0x2B8, static_cast<uint32_t>(at));
  for (int i = 0; i < 40; ++i) u16(at + 2 * i, i == 9 ? 0 : i < 38 ? 0xFFFF : 0);  // slot 9 = first weapon, selected
  text(0x2CC, "None", 8);  // dialogue
  return f;
}

}  // namespace pstf::chargen
