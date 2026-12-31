// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/area_search.h"

#include <algorithm>
#include "platform/platform.h"

#include <cstdio>
#include <deque>

#include "core/log.h"
#include "core/patch.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

using RangeFn = uint64_t(__fastcall*)(uint64_t area, const int32_t* at, uint64_t type, int16_t r, uint64_t terrain, uint64_t list,
                                      int sight, int all);
using RangeListFn = uint64_t(__fastcall*)(uint64_t area, uint64_t from, const int32_t* at, uint64_t type, int16_t r,
                                          uint64_t terrain, uint64_t list, int sight, int all);
using PolyFn = uint64_t(__fastcall*)(uint64_t area, const int32_t* rect, const int32_t* pts, int16_t n, uint64_t type,
                                     uint64_t terrain, uint64_t list);
RangeFn g_range = nullptr;
RangeListFn g_range_list = nullptr;
PolyFn g_poly = nullptr;
std::deque<AreaSearch> g_seen;

template <class T>
T R(uint64_t a) {
  return *reinterpret_cast<const T*>(a);
}
// Spells and their effects: the projectile code and the lasting effects (Prayer), not the AI's own looks around.
bool Wanted(uint32_t rva) {
  return (rva >= sym::kRvaProjectilesLo && rva < sym::kRvaProjectilesHi) || (rva >= sym::kRvaPersistLo && rva < sym::kRvaPersistHi);
}
// A CTypedPtrList<int*>: head +8; nodes: next +0, object id +0x10.
std::vector<int32_t> Ids(uint64_t list) {
  std::vector<int32_t> out;
  for (uint64_t n = R<uint64_t>(list + 8); PlausiblePtr(n) && out.size() < 64; n = R<uint64_t>(n)) out.push_back(R<int32_t>(n + 0x10));
  return out;
}
void Keep(AreaSearch s, uint64_t type, uint64_t list, size_t before) {
  for (int i = 0; i < 8; ++i) s.type[i] = R<uint8_t>(type + 8 + i);
  s.found = Ids(list);
  if (before < s.found.size()) s.found.erase(s.found.begin(), s.found.begin() + static_cast<std::ptrdiff_t>(before));
  else s.found.clear();
  g_seen.push_back(std::move(s));
  if (g_seen.size() > 128) g_seen.pop_front();
}
uint32_t Rva(void* ret) { return static_cast<uint32_t>(reinterpret_cast<uint64_t>(ret) - sym::kImageBase); }

uint64_t __fastcall RangeDetour(uint64_t area, const int32_t* at, uint64_t type, int16_t r, uint64_t terrain, uint64_t list,
                                int sight, int all) {
  const uint32_t from = Rva(PSTF_RETURN_ADDRESS());
  AreaSearch s;
  s.caller = from, s.x = at[0], s.y = at[1], s.radius = r, s.sight = sight != 0, s.all = all != 0;
  const size_t before = Wanted(from) ? Ids(list).size() : 0;
  const uint64_t v = g_range(area, at, type, r, terrain, list, sight, all);
  if (Wanted(from)) Keep(std::move(s), type, list, before);
  return v;
}
uint64_t __fastcall RangeListDetour(uint64_t area, uint64_t src, const int32_t* at, uint64_t type, int16_t r, uint64_t terrain,
                                    uint64_t list, int sight, int all) {
  const uint32_t from = Rva(PSTF_RETURN_ADDRESS());
  AreaSearch s;
  s.caller = from, s.x = at[0], s.y = at[1], s.radius = r, s.sight = sight != 0, s.all = all != 0;
  const size_t before = Wanted(from) ? Ids(list).size() : 0;
  const uint64_t v = g_range_list(area, src, at, type, r, terrain, list, sight, all);
  if (Wanted(from)) Keep(std::move(s), type, list, before);
  return v;
}
uint64_t __fastcall PolyDetour(uint64_t area, const int32_t* rect, const int32_t* pts, int16_t n, uint64_t type, uint64_t terrain,
                               uint64_t list) {
  const uint32_t from = Rva(PSTF_RETURN_ADDRESS());
  AreaSearch s;
  s.caller = from, s.poly = true;
  for (int i = 0; i < 2 * n && i < 32; ++i) s.pts.push_back(pts[i]);
  if (n > 0) s.x = pts[0], s.y = pts[1];
  const size_t before = Wanted(from) ? Ids(list).size() : 0;
  const uint64_t v = g_poly(area, rect, pts, n, type, terrain, list);
  if (Wanted(from)) Keep(std::move(s), type, list, before);
  return v;
}

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

}  // namespace

int CreatureGeneral(int32_t id) {
  const uint64_t p = LookupSprite(id);
  return p ? *reinterpret_cast<const uint8_t*>(p + sym::kOffSpriteGeneral) : -1;
}

// The Nameless One's is worked out from his deeds instead (CGameSprite::GetAlignment lin 5139C0 / win 1403C4FE0).
int CreatureAlignment(int32_t id) {
  const uint64_t p = LookupSprite(id);
  return p ? *reinterpret_cast<const uint8_t*>(p + sym::kOffSpriteAlignment) : -1;
}

int CreatureRace(int32_t id) {
  const uint64_t p = LookupSprite(id);
  return p ? *reinterpret_cast<const uint8_t*>(p + sym::kOffSpriteRace) : -1;
}

int CreatureFaction(int32_t id) {
  const uint64_t p = LookupSprite(id);
  return p ? *reinterpret_cast<const uint8_t*>(p + sym::kOffSpriteFaction) : -1;
}

int CreatureFacing(int32_t id) {
  const uint64_t p = LookupSprite(id);
  return p ? *reinterpret_cast<const int16_t*>(p + sym::kOffSpriteFacing) & 15 : -1;
}

int WizardCasterLevel(int32_t id) {
  const uint64_t p = LookupSprite(id);
  static const bool ok = [] {
    const sym::Symbol* s = Find(sym::kRvaWizardLevel);
    return s && CheckSymbol(*s);
  }();
  if (!p || !ok) return 1;
  const uint64_t stats = p + (*reinterpret_cast<const int32_t*>(p + sym::kOffSpriteStatsSel) ? sym::kOffSpriteStatsA : sym::kOffSpriteStatsB);
  using LevelFn = uint8_t(__fastcall*)(uint64_t, uint8_t);
  return std::max<int>(1, reinterpret_cast<LevelFn>(Va(sym::kRvaWizardLevel))(stats, *reinterpret_cast<const uint8_t*>(p + sym::kOffSpriteClass)));
}

bool InstallAreaSearchProbe() {
  if (g_range) return true;
  const sym::Symbol *a = Find(sym::kRvaAllInRange), *b = Find(sym::kRvaAllInRangeList), *c = Find(sym::kRvaAllInPoly);
  if (!a || !b || !c || !CheckSymbol(*a) || !CheckSymbol(*b) || !CheckSymbol(*c)) return false;
  g_range = reinterpret_cast<RangeFn>(InlineHook(*a, sym::kAllInRangeCopy, reinterpret_cast<void*>(&RangeDetour)));
  g_range_list = reinterpret_cast<RangeListFn>(InlineHook(*b, sym::kAllInRangeListCopy, reinterpret_cast<void*>(&RangeListDetour)));
  g_poly = reinterpret_cast<PolyFn>(InlineHook(*c, sym::kAllInPolyCopy, reinterpret_cast<void*>(&PolyDetour)));
  return g_range && g_range_list && g_poly;
}

std::vector<AreaSearch> TakeAreaSearches() {
  std::vector<AreaSearch> out(g_seen.begin(), g_seen.end());
  g_seen.clear();
  return out;
}

std::string DescribeAreaSearch(const AreaSearch& s) {
  char b[160];
  std::string out;
  if (s.poly) {
    out = "poly";
    for (size_t i = 0; i + 1 < s.pts.size(); i += 2) out += " " + std::to_string(s.pts[i]) + "," + std::to_string(s.pts[i + 1]);
  } else {
    std::snprintf(b, sizeof b, "circle %d,%d r %d", s.x, s.y, s.radius);
    out = b;
  }
  std::snprintf(b, sizeof b, " by %X filter %02X%02X%02X%02X%02X%02X%02X%02X%s%s found", s.caller, s.type[0], s.type[1], s.type[2],
                s.type[3], s.type[4], s.type[5], s.type[6], s.type[7], s.sight ? " sight" : "", s.all ? " all" : "");
  out += b;
  for (int32_t id : s.found) std::snprintf(b, sizeof b, " %X", static_cast<unsigned>(id)), out += b;
  return out;
}

}  // namespace pstf::engine
