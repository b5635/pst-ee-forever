// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/story_travel.h"

#include <iterator>

#include "core/log.h"
#include "core/patch.h"
#include "engine/party.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"
#include "modules/mp/story_rules.h"

namespace pstf::engine {
namespace {

struct CStr { const char* p; };  // the engine's CString

using WhereFn = int16_t(__fastcall*)(uint64_t self, uint64_t sprite, int count, CStr* here, uint64_t exit, CStr* area, CStr* entry,
                                     CStr* name, CStr* to, CStr* to_entry, int* party, int* save);
using SendFn = uint8_t(__fastcall*)(uint64_t msg, int sprite, int trigger, CStr* area);
using TravelFn = void(__fastcall*)(uint64_t game, int sprite, int trigger, CStr* area);
using TextFn = CStr*(__fastcall*)(CStr* dst, const char* src);
using EntryFn = uint8_t(__fastcall*)(uint64_t area, CStr* entry, int32_t* point, int16_t* facing);

WhereFn g_where = nullptr;
SendFn g_send = nullptr;
TravelFn g_travel = nullptr;
TextFn g_area = nullptr, g_entry = nullptr;
EntryFn g_find = nullptr;
StoryTravelStats g_stats;
mp::Dest g_out;               // what the exit really leads to, from the last question
bool g_out_set = false;
const mp::Dest* g_in = nullptr;  // while LeaveAreaNameMultiplayer runs
std::vector<std::pair<std::string, int>> g_vars;

template <typename T>
T At(uint64_t a) { return *reinterpret_cast<const T*>(a); }
template <typename Fn>
Fn Call(uint32_t rva) { return reinterpret_cast<Fn>(Va(rva)); }
uint64_t Chitin() { return At<uint64_t>(sym::kVaChitin); }
bool Connected() { return Chitin() && At<uint8_t>(Chitin() + sym::kOffChitinConnected) == 1; }
bool Hosting() { return Connected() && At<uint8_t>(Chitin() + sym::kOffChitinHosting) == 1; }
uint64_t Messages() { return At<uint64_t>(sym::kVaBaldurChitin) + sym::kOffChitinBaldurMessage; }

int Variable(const char* name) {
  CStr s{};
  Call<TextFn>(sym::kRvaCStringCtor)(&s, name);
  const int v = Call<int(__fastcall*)(uint64_t, CStr*, int)>(sym::kRvaVariableGet)(GameObject() + sym::kOffGameVariables, &s, 0);
#ifndef _WIN32
  Call<void (*)(CStr*)>(sym::kRvaCStringDtor)(&s);  // a CString by value: on Windows the function called destroys it, here the caller
#endif
  return v;
}

int16_t __fastcall Where(uint64_t self, uint64_t sprite, int count, CStr* here, uint64_t exit, CStr* area, CStr* entry, CStr* name,
                         CStr* to, CStr* to_entry, int* party, int* save) {
  g_out_set = false;
  if (!g_stats.on || !Connected()) return g_where(self, sprite, count, here, exit, area, entry, name, to, to_entry, party, save);
  const std::string own_area = to->p, own_entry = to_entry->p;
  int before[std::size(mp::kStoryVars)];
  for (size_t i = 0; i < std::size(mp::kStoryVars); ++i) before[i] = Variable(mp::kStoryVars[i]);
  const int16_t r = g_where(self, sprite, count, here, exit, area, entry, name, to, to_entry, party, save);
  for (size_t i = 0; i < std::size(mp::kStoryVars); ++i)
    if (const int v = Variable(mp::kStoryVars[i]); v != before[i]) g_vars.push_back({mp::kStoryVars[i], v});
  if (own_area != to->p || own_entry != to_entry->p) {
    g_out = mp::Dest{to->p, to_entry->p};
    if (g_out.entry == mp::kMazePoint) g_out.point = true, g_out.x = Variable("Maze_Exit_Xpos"), g_out.y = Variable("Maze_Exit_Ypos");
    g_out_set = true;
  }
  return r;
}

uint8_t __fastcall Send(uint64_t msg, int sprite, int trigger, CStr* area) {
  if (g_out_set && g_out.area == area->p) {
    const std::string s = mp::PackDest(g_out);
    Call<TextFn>(sym::kRvaCStringAssign)(area, s.c_str());
    ++g_stats.sent;
    if (g_stats.last != s) Log("mp: story: this exit leads to %s", s.c_str());
    g_stats.last = s;
  }
  return g_send(msg, sprite, trigger, area);
}

void __fastcall Travel(uint64_t game, int sprite, int trigger, CStr* area) {
  mp::Dest d;
  if (g_stats.on && mp::ParseDest(area->p, &d)) {
    ++g_stats.arrived;
    Log("mp: story: travel to %s, entry %s%s", d.area.c_str(), d.entry.c_str(),
        d.point ? (" at " + std::to_string(d.x) + "," + std::to_string(d.y)).c_str() : "");
    g_in = &d;
  }
  g_travel(game, sprite, trigger, area);
  g_in = nullptr;
}

CStr* __fastcall ReadArea(CStr* dst, const char* src) { return g_area(dst, g_in ? g_in->area.c_str() : src); }
CStr* __fastcall ReadEntry(CStr* dst, const char* src) { return g_entry(dst, g_in ? g_in->entry.c_str() : src); }
uint8_t __fastcall FindEntry(uint64_t area, CStr* entry, int32_t* point, int16_t* facing) {
  if (!g_in || !g_in->point) return g_find(area, entry, point, facing);
  point[0] = g_in->x, point[1] = g_in->y, *facing = 0;
  return 1;
}

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

int Place(int32_t player) {  // a player's place in the session's list, -1: not here
  for (int i = 0; i < 6; ++i)
    if (player > 0 && Call<int(__fastcall*)(uint64_t, int)>(sym::kRvaNetPlayerId)(Chitin() + sym::kOffChitinNetwork, i) == player) return i;
  return -1;
}

}  // namespace

bool InstallStoryTravel() {
  struct Site { uint32_t rva; void* fn; uint64_t* orig; };
  uint64_t travel[3] = {};
  const Site sites[] = {
      {sym::kRvaStoryWhere, reinterpret_cast<void*>(&Where), reinterpret_cast<uint64_t*>(&g_where)},
      {sym::kRvaStorySend, reinterpret_cast<void*>(&Send), reinterpret_cast<uint64_t*>(&g_send)},
      {sym::kRvaStoryTravelHeard, reinterpret_cast<void*>(&Travel), &travel[0]},
      {sym::kRvaStoryTravelAsked, reinterpret_cast<void*>(&Travel), &travel[1]},
      {sym::kRvaStoryTravelHost, reinterpret_cast<void*>(&Travel), &travel[2]},
      {sym::kRvaStoryReadArea, reinterpret_cast<void*>(&ReadArea), reinterpret_cast<uint64_t*>(&g_area)},
      {sym::kRvaStoryReadEntry, reinterpret_cast<void*>(&ReadEntry), reinterpret_cast<uint64_t*>(&g_entry)},
      {sym::kRvaStoryFindEntry, reinterpret_cast<void*>(&FindEntry), reinterpret_cast<uint64_t*>(&g_find)},
  };
  for (const uint32_t rva : {sym::kRvaVariableGet, sym::kRvaNetPlayerId, sym::kRvaGiveSlot, sym::kRvaTakeControl, sym::kRvaCutsceneRun})
    if (const sym::Symbol* s = Find(rva); !s || !CheckSymbol(*s)) return false;
  for (const auto& s : sites)
    if (const sym::Symbol* m = Find(s.rva); !m || !CheckSymbol(*m)) return false;
  // Every one of the detours passes through while g_in / g_out are unset, so the order does not matter.
  g_travel = reinterpret_cast<TravelFn>(Va(sym::kRvaLeaveAreaMultiplayer));
  for (const auto& s : sites)
    if (!(*s.orig = RedirectCall(*Find(s.rva), s.fn))) return false;
  g_stats.in = true;
  return true;
}

void StoryTravelOn(bool on) { g_stats.on = on; }
const StoryTravelStats& StoryTravel() { return g_stats; }
std::vector<std::pair<std::string, int>> TakeStoryVars() {
  std::vector<std::pair<std::string, int>> v;
  v.swap(g_vars);
  return v;
}

int32_t PartySlotId(int slot) {
  const uint64_t g = GameObject();
  return !g || slot < 0 || slot >= Party().max ? -1 : At<int32_t>(g + Party().fixed_off + 4 * slot);
}

void SetCutscene(bool on) {
  if (!g_stats.in || !GameObject()) return;
  alignas(8) uint8_t message[0x18] = {};
  message[0x10] = on;
  Call<void(__fastcall*)(uint8_t*, int, int)>(sym::kRvaCutsceneRun)(message, 0, 0);
}

void TakeControl(int32_t id) {
  if (g_stats.in && Hosting() && LookupObject(id)) Call<int(__fastcall*)(uint64_t, int)>(sym::kRvaTakeControl)(Messages(), id);
}

bool PlayerHere(int32_t player) { return g_stats.in && Hosting() && Place(player) >= 0; }

bool GiveSlot(int slot, int32_t player) {
  const int place = g_stats.in && Hosting() ? Place(player) : -1;
  if (place < 0 || !GameObject()) return false;
  // CScreenMultiPlayer::OnPlayerSelection in a running game (lin 406290): tell everybody, and hand the creature over.
  Call<void(__fastcall*)(uint64_t, int, int, uint8_t, uint8_t)>(sym::kRvaGiveSlot)(GameObject() + sym::kOffGameMpSettings, slot, place, 1, 1);
  return true;
}

}  // namespace pstf::engine
