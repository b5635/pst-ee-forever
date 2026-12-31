// SPDX-License-Identifier: GPL-2.0-or-later
// Game resources from disk, the way the engine finds them: `override\NAME.EXT` first, then
// chitin.key -> BIFF V1 (IESDP key_v1 / bif_v1). Used for UI facts the menu cannot ask the engine:
// a BAM's frame size (icons keep their aspect) and a spell's icon, name and hostile flag (status icons).
// The parsers are pure (unit-tested); GameRes reads files and caches.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace pstf {

struct KeyEntry {
  std::string bif;   // relative path, '/' separators
  uint32_t index = 0;  // file index inside the BIF (locator & 0x3FFF)
};
// KEY V1: (UPPERCASE name, type code) -> where.
using KeyIndex = std::map<std::pair<std::string, uint16_t>, KeyEntry>;
bool ParseKey(const std::vector<uint8_t>& key, KeyIndex* out);
// The bytes of file `index` in a BIFF V1 image; empty when absent.
std::vector<uint8_t> BifFile(const std::vector<uint8_t>& bif, uint32_t index);
// A BIFF V1 file's entry table (from its first bytes: header, then the table at its offset): file index -> offset, size.
// Empty on a bad header. `start` = where `bytes` begins in the file.
using BifTable = std::map<uint32_t, std::pair<uint32_t, uint32_t>>;
bool ParseBifTable(const std::vector<uint8_t>& header, const std::vector<uint8_t>& table, BifTable* out);
// Frame 0 of the first cycle of a BAM V1 (or BAMC, inflated): width/height; false on a bad file.
bool BamFirstFrameSize(const std::vector<uint8_t>& bam, int* w, int* h);

struct SpellFacts {
  int32_t name = -1;    // identified name strref (0x08)
  uint32_t flags = 0;   // 0x18 (bit 10 = hostile)
  std::string icon;     // spellbook icon (0x3A), else the first ability's icon
  int range = -1;       // first ability's range in search-map cells (0x0E; 0xFFFF = no limit), -1: no ability
  int target = 0;       // first ability's target type (0x0C: 1 creature, 3 dead one, 4 any point, 5/7 the caster)
  std::vector<std::pair<int, int>> projectiles;  // per ability: minimum caster level (0x10), projectile (0x26)
  // The projectile at a caster level: the last ability it is high enough for (CGameSprite::SpellPST), 0 = none.
  int ProjectileAt(int level) const;
};
bool ParseSpell(const std::vector<uint8_t>& spl, SpellFacts* out);
struct ItemAbility {
  int type = 0;    // 0x00: 1 melee, 2 ranged, 3 magical, 4 launcher
  int target = 0;  // 0x0C, as SpellFacts
  int range = 0;   // 0x0E
  int projectile = 0;    // 0x2A
  int dice = 0, sides = 0, bonus = 0;  // weapon damage: 0x18 d 0x16 + 0x1A
  bool holds = false;    // a hit can take its victim's turns (paralysis, stun, sleep: 109, 175, 185, 45, 39, 40 slows)
  int damage_type = 0;   // 0x1C: 1 piercing, 2 blunt, 3 slashing, 4 missile
  std::string casts;     // the spell it casts (effects 146 at a creature, 148 at a point), "" = none
  int casts_level = 0;   // at this level; 0 = the user's
  bool hostile = false;  // 0x26 bit 10
};
struct ItemFacts {
  int32_t name = -1;    // identified name (0x0C), else unidentified (0x08)
  int32_t name_unidentified = -1;  // 0x08, else the identified one
  int type = 0;         // item type (0x1C, ITEMCAT.IDS: 0x10 daggers, 0x11 maces, 0x15 hammers, 0x19 axes, ..)
  std::string icon;     // inventory icon (0x3A)
  int32_t desc = -1;             // unidentified description (0x50)
  int32_t desc_identified = -1;  // identified description (0x54)
  std::vector<ItemAbility> abilities;
};
bool ParseItem(const std::vector<uint8_t>& itm, ItemFacts* out);

constexpr uint16_t kResBam = 0x3E8, kResItm = 0x3ED, kResSpl = 0x3EE, kResIni = 0x802, kResPro = 0x3FD, kResIds = 0x3F0, kRes2da = 0x3F4, kResPvrz = 0x404, kResMos = 0x3EC, kResAre = 0x3F2;

class GameRes {
 public:
  explicit GameRes(std::wstring game_dir) : dir_(std::move(game_dir)) {}
  std::vector<uint8_t> Read(const std::string& name, uint16_t type);
  // Cached: {w, h} of a BAM's first frame, {0, 0} when it cannot be read.
  std::pair<int, int> BamSize(const std::string& name);
  const SpellFacts* Spell(const std::string& name);  // nullptr when absent
  const ItemFacts* Item(const std::string& name);

 private:
  std::wstring dir_;
  bool key_loaded_ = false;
  KeyIndex key_;
  // Entry tables of the BIFs read from so far: an entry is read alone (gui.bif is 250 MB: reading it whole took a second).
  std::map<std::string, BifTable> bifs_;
  std::map<std::string, std::pair<int, int>> bam_sizes_;
  std::map<std::string, SpellFacts> spells_;
  std::map<std::string, ItemFacts> items_;
  std::map<std::string, bool> missing_;
};

}  // namespace pstf
