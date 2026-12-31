// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/reach.h"

#include <cstdio>

#include "core/patch.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

template <class T>
T R(uint64_t a) {
  return *reinterpret_cast<const T*>(a);
}

std::string ResRefAt(uint64_t a) {
  std::string out;
  for (int i = 0; i < 8; ++i) {
    const char c = R<char>(a + i);
    if (!c) break;
    if (c < 0x20 || c > 0x7E) return "";
    out += c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
  }
  return out;
}
// A CString's text (a heap pointer, not 8-aligned): an action's resref.
std::string CStringAt(uint64_t a) {
  const uint64_t t = R<uint64_t>(a);
  if (t < 0x10000 || t >= 0x00007FFFFFFF0000ull) return "";
  std::string out;
  for (int i = 0; i < 9; ++i) {
    const char c = R<char>(t + i);
    if (!c) return out;
    if (c < 0x20 || c > 0x7E) return "";
    out += c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
  }
  return "";  // longer than a resref
}
// ITMSLOTS.2DA's slots without the ground (lin 513C70 allocates that many); past them is other memory.
constexpr int kItemSlots = 48;
std::string ItemInSlot(uint64_t sprite, int slot) {
  const uint64_t items = R<uint64_t>(sprite + sym::kOffSpriteItems);
  if (slot < 0 || slot >= kItemSlots || !PlausiblePtr(items)) return "";
  const uint64_t item = R<uint64_t>(items + 8ull * slot);
  return PlausiblePtr(item) ? ResRefAt(item + sym::kOffItemRes) : "";
}

}  // namespace

bool ReachAvailable() {
  static const bool ok = [] {
    const uint32_t need[] = {sym::kRvaDropSearch, sym::kRvaCheckLos, sym::kRvaLosTerrain, sym::kRvaUseButtonType,
                             sym::kRvaUseButtonItem, sym::kRvaUseButtonRes, sym::kRvaSwingItems, sym::kRvaSwingSlot,
                             sym::kRvaSwingAbility, sym::kRvaActionSlot, sym::kRvaActionAbility, sym::kRvaActionString,
                             sym::kRvaActionDest};
    size_t found = 0;
    for (const auto& s : sym::kAll)
      for (uint32_t r : need)
        if (s.rva == r) {
          if (!CheckSymbol(s)) return false;
          ++found;
        }
    return found == sizeof(need) / sizeof(need[0]);
  }();
  return ok;
}

bool PathPending(int32_t id) {
  const uint64_t p = ReachAvailable() ? LookupSprite(id) : 0;
  return p && R<uint64_t>(p + sym::kOffSpriteSearch) != 0;
}

void DropSearch(int32_t id) {
  const uint64_t p = ReachAvailable() ? LookupSprite(id) : 0;
  if (p) reinterpret_cast<void(__fastcall*)(uint64_t)>(Va(sym::kRvaDropSearch))(p);
}

bool SeesPoint(int32_t id, int x1, int y1, int x2, int y2, int range) {
  const uint64_t p = ReachAvailable() ? LookupSprite(id) : 0;
  const uint64_t area = p ? R<uint64_t>(p + sym::kOffSpriteArea) : 0;
  if (!PlausiblePtr(area)) return true;
  const int32_t a[2] = {x1, y1}, b[2] = {x2, y2};
  using LosFn = int(__fastcall*)(uint64_t, const int32_t*, const int32_t*, uint64_t, uint8_t, int16_t);
  return reinterpret_cast<LosFn>(Va(sym::kRvaCheckLos))(area, a, b, p + sym::kOffSpriteLosTerrain, 0,
                                                  static_cast<int16_t>(range)) != 0;
}

AimedUse AimedUseOf(int32_t id) {
  AimedUse u;
  const uint64_t p = ReachAvailable() ? LookupSprite(id) : 0;
  if (!p) return u;
  const int type = u.type = R<int16_t>(p + sym::kOffUseButton);
  if (type == 2) {
    u.res = ItemInSlot(p, R<int16_t>(p + sym::kOffUseButton + 2));
    u.ability = R<int16_t>(p + sym::kOffUseButton + 4);
    if (!u.res.empty()) u.kind = AimedUse::Item;
  } else if (type > 0 && type != 5) {  // 1 (Morte's Litany of Curses), 3, 4; 5 = fires from where it stands (FireSpell)
    u.res = ResRefAt(p + sym::kOffUseButton + 6);
    if (!u.res.empty()) u.kind = AimedUse::Spell;
  }
  return u;
}

AimedUse OrderedUseOf(int32_t id) {
  AimedUse u;
  const uint64_t p = ReachAvailable() ? LookupSprite(id) : 0;
  if (!p) return u;
  const uint64_t a = p + sym::kOffSpriteCurAction;
  const uint16_t action = R<uint16_t>(a);
  const int32_t n = R<int32_t>(a + sym::kOffActionId1);
  u.res = CStringAt(a + sym::kOffActionString1);
  if (action == 34 || action == 97) {  // UseItem, UseItemPoint: slot and ability, or the item by name
    if (u.res.empty()) u.res = ItemInSlot(p, n);
    u.ability = R<int32_t>(a + sym::kOffActionId1 + 4);
    if (u.ability < 0 || u.ability > 8) u.ability = 0;
    if (!u.res.empty()) u.kind = AimedUse::Item;
  } else if (action == 31 || action == 95 || action == 191 || action == 192) {  // Spell(Point), Spell(Point)NoDec
    static const char* kSchool[] = {"", "SPPR", "SPWI", "SPIN", "SPCL"};  // CGameAIBase::DecodeSpell
    if (u.res.empty() && n >= 1000 && n < 5000) {
      char b[12];
      std::snprintf(b, sizeof b, "%s%03d", kSchool[n / 1000], n % 1000);
      u.res = b;
    }
    if (!u.res.empty()) u.kind = AimedUse::Spell;
  }
  return u;
}

void OrderedPoint(int32_t id, int* x, int* y) {
  *x = *y = -1;
  const uint64_t p = ReachAvailable() ? LookupSprite(id) : 0;
  if (!p) return;
  *x = R<int32_t>(p + sym::kOffSpriteCurAction + sym::kOffActionDest);
  *y = R<int32_t>(p + sym::kOffSpriteCurAction + sym::kOffActionDest + 4);
}

bool SelectedWeapon(int32_t id, std::string* res, int* ability) {
  const uint64_t p = ReachAvailable() ? LookupSprite(id) : 0;
  if (!p) return false;
  *res = ItemInSlot(p, R<uint8_t>(p + sym::kOffSpriteWeaponSlot));
  *ability = R<uint16_t>(p + sym::kOffSpriteWeaponAbility);
  return !res->empty();
}

std::string ItemAt(int32_t id, int slot) {
  const uint64_t p = ReachAvailable() ? LookupSprite(id) : 0;
  return p ? ItemInSlot(p, slot) : "";
}

std::vector<Carried> CarriedItems(int32_t id) {
  std::vector<Carried> out;
  const uint64_t p = ReachAvailable() ? LookupSprite(id) : 0;
  const uint64_t items = p ? R<uint64_t>(p + sym::kOffSpriteItems) : 0;
  if (!PlausiblePtr(items)) return out;
  for (int slot = 0; slot < kItemSlots; ++slot) {
    const uint64_t item = R<uint64_t>(items + 8ull * slot);
    if (!PlausiblePtr(item)) continue;
    Carried c;
    c.slot = slot, c.res = ResRefAt(item + sym::kOffItemRes);
    c.uses = R<uint16_t>(item + sym::kOffItemUses), c.flags = R<uint32_t>(item + sym::kOffItemFlags);
    if (!c.res.empty()) out.push_back(std::move(c));
  }
  return out;
}

Carried ItemFactsAt(uint64_t item) {
  Carried c;
  if (!PlausiblePtr(item)) return c;
  c.res = ResRefAt(item + sym::kOffItemRes);
  c.uses = R<uint16_t>(item + sym::kOffItemUses), c.flags = R<uint32_t>(item + sym::kOffItemFlags);
  return c;
}

Carried OrderedItem(int32_t id) {
  const uint64_t p = ReachAvailable() ? LookupSprite(id) : 0;
  if (!p) return {};
  const uint64_t a = p + sym::kOffSpriteCurAction;
  const std::string name = CStringAt(a + sym::kOffActionString1);
  const int slot = R<int32_t>(a + sym::kOffActionId1);
  for (const Carried& c : CarriedItems(id))
    if (name.empty() ? c.slot == slot : c.res == name) return c;
  return {};
}

bool KeepItem(int32_t id, int slot, const std::string& res, int uses) {
  const uint64_t p = ReachAvailable() ? LookupSprite(id) : 0;
  if (!p || slot < 0 || slot >= kItemSlots || ItemInSlot(p, slot) != res) return false;
  const uint64_t item = R<uint64_t>(R<uint64_t>(p + sym::kOffSpriteItems) + 8ull * slot);
  const uint32_t flags = R<uint32_t>(item + sym::kOffItemFlags);
  if (R<uint16_t>(item + sym::kOffItemUses) != uses || flags > 15) return false;
  *reinterpret_cast<uint32_t*>(item + sym::kOffItemFlags) = flags | sym::kItemUndroppable;
  return true;
}

uint32_t VoiceRef(int32_t id, int slot) {
  const uint64_t p = ReachAvailable() && slot >= 0 && slot < 100 ? LookupSprite(id) : 0;
  return p ? *reinterpret_cast<const uint32_t*>(p + sym::kOffSpriteVoices + 4 * slot) : 0;
}

bool SetVoiceRef(int32_t id, int slot, uint32_t text) {
  const uint64_t p = ReachAvailable() && slot >= 0 && slot < 100 ? LookupSprite(id) : 0;
  if (!p) return false;
  *reinterpret_cast<uint32_t*>(p + sym::kOffSpriteVoices + 4 * slot) = text;
  return true;
}

bool ReloadVoice(int32_t id) {
  static const bool ok = [] {
    for (const auto& s : sym::kAll)
      if (s.rva == sym::kRvaFetchCommon) return CheckSymbol(s);
    return false;
  }();
  const uint64_t p = ok && ReachAvailable() ? LookupSprite(id) : 0;
  if (!p) return false;
  reinterpret_cast<uint64_t(__fastcall*)(uint64_t)>(sym::kImageBase + sym::kRvaFetchCommon)(p);
  return true;
}

}  // namespace pstf::engine
