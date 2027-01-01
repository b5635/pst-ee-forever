// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/object_ids.h"

#include <algorithm>
#include <cstdio>
#include <unordered_map>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "engine/object_ids_logic.h"
#include "engine/symbols.h"
#include "platform/abi.h"

namespace pstf::engine {

namespace {

// Add(array, int* id, object): lin 3636D0 / win 1402D0290.
using AddFn = uint64_t(__fastcall*)(uint64_t array, int32_t* id, uint64_t object, uint64_t wait);
AddFn g_add = nullptr;
ObjectAddedFn g_listener = nullptr;
ObjectNumbers g_numbers;
bool g_on = true;
int g_place = -1;
uint64_t g_made = 0, g_reused = 0;
std::unordered_map<uint64_t, uint32_t> g_makers;  // return address -> objects

int16_t& Counter() { return *reinterpret_cast<int16_t*>(sym::kVaObjectNextNumber); }
int16_t& Top() { return *reinterpret_cast<int16_t*>(sym::kVaObjectTop); }
int16_t& FreeHead() { return *reinterpret_cast<int16_t*>(sym::kVaObjectFreeHead); }
int16_t& Number(int i) { return *reinterpret_cast<int16_t*>(sym::kVaObjectArray + 16ull * static_cast<uint64_t>(i)); }

std::string Makers() {
  std::vector<std::pair<uint32_t, uint64_t>> v;
  for (const auto& m : g_makers) v.push_back({m.second, m.first});
  std::sort(v.rbegin(), v.rend());
  std::string s;
  char b[48];
  for (size_t i = 0; i < v.size() && i < 5; ++i) {
    std::snprintf(b, sizeof b, "%s%llX:%u", i ? "," : "", static_cast<unsigned long long>(v[i].second - sym::kImageBase), v[i].first);
    s += b;
  }
  return s;
}

uint64_t __fastcall AddDetour(uint64_t array, int32_t* id, uint64_t object, uint64_t wait) {
  ++g_made;
  ++g_makers[reinterpret_cast<uint64_t>(PSTF_RETURN_ADDRESS())];
  if (g_on) {
    const int rounds = g_numbers.Rounds();
    Counter() = g_numbers.Before(Counter());
    if (g_numbers.Rounds() != rounds)
      Log("engine: all %d object numbers used: they start again (round %d; made by %s)", kObjectNumbers, g_numbers.Rounds(), Makers().c_str());
    if (FreeHead() == kNoPlace && Top() >= kReusePlacesFrom) {
      const int i = FreePlace(g_place, Top(), [](int k) { return Number(k); });
      if (i >= 0) {
        // Add takes the head and makes the place's number (-1) the next head.
        g_place = i;
        FreeHead() = static_cast<int16_t>(i);
        ++g_reused;
      }
    }
  }
  const uint64_t result = g_add(array, id, object, wait);
  if (g_on) Counter() = g_numbers.After();
  if (g_listener && id) g_listener(*id, object);
  return result;
}

}  // namespace

bool InstallObjectIds() {
  if (g_add) return true;
  for (const auto& s : sym::kAll)
    if (s.rva == sym::kRvaFarAddObject) g_add = reinterpret_cast<AddFn>(InlineHook(s, 7, reinterpret_cast<void*>(&AddDetour)));
  Log("engine: object numbers %s", g_add ? "start again when all are used" : "run out after 32767 objects, as the game has it (the bytes differ)");
  return g_add != nullptr;
}
bool ObjectIdsHooked() { return g_add != nullptr; }
void SetObjectAddedListener(ObjectAddedFn fn) { g_listener = fn; }

std::string ObjectIdsProbe(int on, int number, int top) {
  if (on >= 0) g_on = on != 0;
  if (g_add && number > Counter() && number <= kObjectNumbers) Counter() = static_cast<int16_t>(number);
  if (g_add && top > Top() && top < kObjectNumbers) {
    for (int i = Top() + 1; i <= top; ++i) Number(i) = kNoPlace;
    Top() = static_cast<int16_t>(top);
  }
  char b[200];
  std::snprintf(b, sizeof b, "on=%d in=%d counter=%d next=%d top=%d made=%llu rounds=%d reused=%llu makers=", g_on, g_add != nullptr, Counter(), g_numbers.Next(),
                Top(), static_cast<unsigned long long>(g_made), g_numbers.Rounds(), static_cast<unsigned long long>(g_reused));
  return b + Makers();
}

}  // namespace pstf::engine
