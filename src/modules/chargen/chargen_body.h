// SPDX-License-Identifier: GPL-2.0-or-later
// The eight heroes' bodies: fifteen sets of PST animations each, one per armour look and weapon, as the Nameless One has one per
// weapon. Their BAMs (D<move><hero><look><weapon>B) are made on the player's own PC from their own copy of Diablo II: Resurrected
// (D:\d2r-classes) and are version-controlled in data/chargen/heroes; they are not part of a release zip.
// Here: which set goes with what they wear, the RESDATA.INI sections that describe them, and the three armours.
// Pure: tests/unit/test_chargen.cpp.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace pstf::chargen {

// Their races.tsv id, the letter in their file names, and their first set: a RESDATA.INI section, the animation id is 0xF000 + this.
// The game uses sections up to 98, 558 and 2062.
struct Hero {
  const char* id;
  char letter;
  int first;
};
inline constexpr Hero kHeroes[] = {{"amazon", 'A', 0x300}, {"assassin", 'S', 0x310}, {"barbarian", 'B', 0x200}, {"druid", 'D', 0x320},
                                   {"necromancer", 'N', 0x330}, {"paladin", 'P', 0x340}, {"sorceress", 'C', 0x350}, {"warlock", 'W', 0x360}};
constexpr int kHeroCount = static_cast<int>(sizeof(kHeroes) / sizeof(kHeroes[0]));
inline constexpr char kLooks[] = "LCP";                 // leather, chain, plate
inline constexpr char kBodyWeapons[] = "FACDH";         // fists, axe, club, dagger, hammer
constexpr int kBodies = 15;                             // per hero
constexpr int kChestSlot = 8;  // SLOTS.IDS: where armour is worn, in the running game (a CRE file has it at 1)
// The voice line for a body motion that has just begun (CGameSprite sequence 4 = hit, 5 = dies): SNDSLOT.IDS 18 hurt, 19 dying; -1 none.
constexpr int CrySlot(int before, int now) { return before == now ? -1 : now == 4 ? 18 : now == 5 ? 19 : -1; }
// The RESDATA section of an animation id (0xF200 -> 0x200), -1 for one that has none.
inline int BodyOf(int anim) { return anim >= 0xF000 && anim <= 0xFFFF ? anim - 0xF000 : -1; }
// Whose set a section is, an index into kHeroes; -1 for any other body.
constexpr int HeroOf(int section) {
  for (int h = 0; h < kHeroCount; ++h)
    if (section >= kHeroes[h].first && section < kHeroes[h].first + kBodies) return h;
  return -1;
}
inline int HeroNamed(const std::string& id) {
  for (int h = 0; h < kHeroCount; ++h)
    if (id == kHeroes[h].id) return h;
  return -1;
}

// The armours, in kLooks order. Armour class as in the AD&D rules PST uses (lower is better).
struct Armour {
  const char* res;
  const char* key;   // text table: cg.item_<key>, cg.item_<key>_desc
  int ac, weight, price;
  uint32_t barred;   // classes that can't wear it (ITM 0x1E)
};
constexpr uint32_t kNoMage = 0x40000, kNoThief = 0x400000;
inline constexpr Armour kArmours[3] = {{"PFBLEATH", "leather", 8, 15, 5, kNoMage},
                                         {"PFBCHAIN", "chain", 5, 40, 75, kNoMage | kNoThief},
                                         {"PFBPLATE", "plate", 3, 50, 600, kNoMage | kNoThief}};
constexpr uint32_t kArmourText = 0x00F5C000;  // text numbers of ours: name = +2 i, description = +2 i + 1

// The hero's set for what they wear: `armour` = the ITM in the armour slot ("" or not one of ours = leather), `code` = the weapon's
// animation code (ITM 0x22; none, or a weapon there is no picture of = fists).
inline int BodyFor(int hero, const std::string& armour, const std::string& code) {
  int look = 0, weapon = 0;
  for (int i = 0; i < 3; ++i)
    if (armour == kArmours[i].res) look = i;
  static const char* const kCodes[] = {"", "AX", "CL", "DD", "WH"};
  for (int i = 1; i < 5; ++i)
    if (code == kCodes[i]) weapon = i;
  return kHeroes[hero].first + 5 * look + weapon;
}

inline std::string BodyLetters(int section) {
  const Hero& h = kHeroes[HeroOf(section)];
  const int i = section - h.first;
  return std::string(1, h.letter) + kLooks[i / 5] + kBodyWeapons[i % 5];
}

// The engine reads a set from <animation id>.INI (CGameAnimationTypePlanescapeCharacter::Unmarshal, lin 48F300; F063.INI is one
// a mod brought). A missing one crashes it. Speed, swing sounds and the frame they play on are the Nameless One's
// ([47]..[51]; the engine rounds his walkscale of 5.15 down to 5). No hitsound: that is the
// body's cry of pain, the same for everyone with it; ours comes from the character's own voice set (CrySlot).
inline std::string BodyIniName(int section) {
  static const char kHex[] = "0123456789ABCDEF";
  return std::string("F") + kHex[section >> 8 & 15] + kHex[section >> 4 & 15] + kHex[section & 15] + ".INI";
}
// `own` false: this armour's sprites are not here, so the set moves in the leather ones (with the same weapon). It stays a set of its own:
// the inventory picture and the sound of a blow on it come from its RESDATA section.
inline std::string BodyIni(int section, bool own = true) {
  static const char* const kMoves[][2] = {
      {"attack1", "at1"},     {"attack2", "at2"},        {"diebackward", "dfb"},    {"gethit", "hit"},  {"getup", "gup"},  {"run", "run"},
      {"stance", "stc"},      {"stance2stand", "c2s"},   {"stancefidget1", "cf1"},  {"stand", "std"},   {"stand2stance", "s2c"},
      {"standfidget1", "sf1"}, {"standfidget2", "sf2"},  {"spell1", "sp1"},         {"spell2", "sp2"},  {"talk1", "tk1"},  {"walk", "wlk"}};
  static const char* const kSwings[5][2] = {{"swi_06a", "swi_06b"},
                                            {"swi_02,swi_02a,swi_02b", "swi_02c,swi_02d,swi_02"},
                                            {"swi_02,swi_02a,swi_02b", "swi_02c,swi_02d,swi_02"},
                                            {"swi_01,swi_01a,swi_01b", "swi_01c,swi_01d,swi_01"},
                                            {"swi_08b", "swi_08b1"}};
  const int i = section - kHeroes[HeroOf(section)].first;
  std::string letters = BodyLetters(own ? section : section - i / 5 * 5);
  for (char& c : letters) c = static_cast<char>(c + 32);
  std::string s = "[general]\r\nanimation_type=F000\r\nmove_scale=5\r\nellipse=16\r\ncolor_blood=47\r\ncolor_chunks=255\r\n"
                  "sound_freq=9\r\npersonal_space=3\r\ncast_frame=4\r\n\r\n[monster_planescape]\r\n";
  for (const auto& m : kMoves) s += std::string(m[0]) + "=d" + m[1] + letters + "\r\n";
  s += "runscale=15.0\r\nbestiary=76\r\n";
  if (i % 5) s += "weapon_clown_range=0\r\n";
  s += "\r\n[sounds]\r\n";
  return s + "at1sound=" + kSwings[i % 5][0] + "\r\nat1frame=5\r\nat2sound=" + kSwings[i % 5][1] + "\r\nat2frame=5\r\n";
}

// RESDATA.INI as the game has it, with what the heroes are made of behind (the sound of a blow that hits them: flesh, mail, plate).
inline std::string WithBodies(const std::string& resdata) {
  std::string s = resdata;
  if (!s.empty() && s.back() != '\n') s += "\r\n";
  for (const Hero& h : kHeroes)
    for (int i = 0; i < kBodies; ++i) {
      std::string letters = BodyLetters(h.first + i);
      for (char& c : letters) c = static_cast<char>(c + 32);
      s += "[" + std::to_string(h.first + i) + "]\r\nwalk=dwlk" + letters + "\r\narmor=" + (i / 5 == 0 ? "5" : i / 5 == 1 ? "3" : "2") + "\r\n";
    }
  return s;
}

// PSTCHAR.2DA as the game has it, with "Human" (the Nameless One's own text number) for everyone it does not list: the record
// sheet finds the race there by script name (CPlanescape::GetRaceText, lin 59C1A0), and its default is 0, a blank. "" = no such table.
inline std::string WithHumans(const std::string& table) {
  const size_t one = table.find('\n'), two = one == std::string::npos ? one : table.find('\n', one + 1);
  const size_t row = table.find("\nNAMELESS");
  if (table.rfind("2DA", 0) != 0 || two == std::string::npos || row == std::string::npos) return "";
  const size_t from = table.find_first_of("0123456789", row), to = table.find_first_not_of("0123456789", from);
  if (from == std::string::npos || from > table.find('\n', row + 1)) return "";
  return table.substr(0, one + 1) + table.substr(from, to == std::string::npos ? to : to - from) + "\r\n" + table.substr(two + 1);
}

// An armour as an ITM V1 file (IESDP itm_v1.htm), built from nothing: it sets the armour class while worn.
inline std::vector<uint8_t> BuildArmour(int i) {
  const Armour& a = kArmours[i];
  std::vector<uint8_t> f(0x72 + 0x30, 0);
  auto u16 = [&](size_t at, uint32_t v) { f[at] = static_cast<uint8_t>(v), f[at + 1] = static_cast<uint8_t>(v >> 8); };
  auto u32 = [&](size_t at, uint32_t v) { u16(at, v & 0xFFFF), u16(at + 2, v >> 16); };
  auto text = [&](size_t at, const std::string& s) { std::memcpy(&f[at], s.data(), s.size() < 8 ? s.size() : 8); };
  const uint32_t name = kArmourText + 2 * i;
  text(0, "ITM V1  ");
  std::memcpy(&f[4], "V1  ", 4);
  u32(0x08, name), u32(0x0C, name);
  u32(0x18, 0x2C);         // can be dropped, shown, and sold (as the Dustman Robes)
  u16(0x1C, 2);            // armour
  u32(0x1E, 0x17B00000 | a.barred);   // who can't: as the Dustman Robes, and the classes
  f[0x22] = f[0x23] = ' ';
  u16(0x34, a.price), u16(0x38, 1);
  text(0x3A, a.res);       // icon
  text(0x44, "WMTREZR");   // on the ground
  u32(0x4C, a.weight);
  u32(0x50, name + 1), u32(0x54, name + 1);
  u32(0x64, 0x72), u32(0x6A, 0x72), u16(0x70, 1);
  u16(0x72, 0), f[0x74] = 1;                      // armour class, on the wearer
  u32(0x76, a.ac), u32(0x7A, 16), f[0x7E] = 2;    // base armour class, while equipped
  f[0x84] = 100;
  return f;
}

}  // namespace pstf::chargen
