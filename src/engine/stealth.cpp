// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/stealth.h"

#include "core/log.h"
#include "core/patch.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

template <class T>
T R(uint64_t a) {
  return *reinterpret_cast<const volatile T*>(a);
}

using HideFn = uint16_t(__fastcall*)(uint64_t sprite);
using NearestFn = int64_t(__fastcall*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
using DarkFn = int64_t(__fastcall*)(uint64_t planescape, uint64_t sprite);

NearestFn g_nearest = nullptr;
DarkFn g_dark = nullptr;
bool g_unseen = false;  // our own call of Hide is running

int64_t __fastcall NearestEnemy(uint64_t area, uint64_t id, uint64_t type, uint64_t range, uint64_t terrain, uint64_t a, uint64_t b,
                                uint64_t c, uint64_t d, uint64_t e) {
  return g_unseen ? -1 : g_nearest(area, id, type, range, terrain, a, b, c, d, e);
}
int64_t __fastcall InDark(uint64_t planescape, uint64_t sprite) { return g_unseen ? 1 : g_dark(planescape, sprite); }

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

}  // namespace

bool InstallStealth() {
  if (g_nearest) return true;
  for (uint32_t r : {sym::kRvaHide, sym::kRvaHideNearestCall, sym::kRvaHideDarkCall, sym::kRvaModalRead}) {
    const sym::Symbol* s = Find(r);
    if (!s || !CheckSymbol(*s)) return false;
  }
  const uint64_t n = RedirectCall(*Find(sym::kRvaHideNearestCall), reinterpret_cast<void*>(&NearestEnemy));
  const uint64_t d = RedirectCall(*Find(sym::kRvaHideDarkCall), reinterpret_cast<void*>(&InDark));
  if (d) g_dark = reinterpret_cast<DarkFn>(d);
  if (n) g_nearest = reinterpret_cast<NearestFn>(n);
  if (!n || !d) Log("stealth: a call inside Hide could not be redirected");
  return n && d;
}

int ModalState(int32_t id) {
  const uint64_t p = LookupSprite(id);
  return p ? R<uint8_t>(p + sym::kOffSpriteModal) : -1;
}

namespace {
bool ModalClock() {
  static const int ok = [] {
    for (uint32_t r : {sym::kRvaCheckModal, sym::kRvaModalTick, sym::kRvaModalRound, sym::kRvaModalRead}) {
      const sym::Symbol* s = Find(r);
      if (!s || !CheckSymbol(*s)) return 0;
    }
    return 1;
  }();
  return ok != 0;
}
void Put(uint64_t a, uint32_t v) { *reinterpret_cast<volatile uint32_t*>(a) = v; }
}  // namespace

bool HoldStealthRoll(int32_t id) {
  const uint64_t p = ModalClock() ? LookupSprite(id) : 0;
  if (!p || R<uint8_t>(p + sym::kOffSpriteModal) != kModalStealth) return false;
  Put(p + sym::kOffSpriteModalRound, 0);
  return true;
}

bool RollStealth(int32_t id, uint32_t round_ticks) {
  if (!round_ticks || !HoldStealthRoll(id)) return false;
  const uint64_t p = LookupSprite(id);
  const uint32_t tick = R<uint32_t>(p + sym::kOffSpriteModalTick);
  Put(p + sym::kOffSpriteModalTick, static_cast<uint32_t>(id) % round_ticks);  // a round is over ..
  Put(p + sym::kOffSpriteModalRound, 2);                                       // .. and it's the third
  reinterpret_cast<void(__fastcall*)(uint64_t)>(sym::kImageBase + sym::kRvaCheckModal)(p);
  Put(p + sym::kOffSpriteModalTick, tick);
  Put(p + sym::kOffSpriteModalRound, 0);
  return true;
}

HideResult HideUnseen(int32_t id) {
  const uint64_t p = g_nearest && g_dark ? LookupSprite(id) : 0;
  const uint64_t game = GameObject();
  if (!p || !game) return HideResult::Gone;
  const uint64_t stats = p + (R<int32_t>(p + sym::kOffSpriteStatsSel) ? sym::kOffSpriteStatsA : sym::kOffSpriteStatsB);
  if (R<int32_t>(stats + sym::kOffStatNoStealth)) return HideResult::Barred;
  if (R<uint16_t>(game + sym::kOffGameState)) return HideResult::Busy;
  g_unseen = true;
  reinterpret_cast<HideFn>(sym::kImageBase + sym::kRvaHide)(p);
  g_unseen = false;
  return ModalState(id) == kModalStealth ? HideResult::Hidden : HideResult::Failed;
}

}  // namespace pstf::engine
