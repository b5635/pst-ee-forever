// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/key_scroll.h"

#include "platform/platform.h"

#include <algorithm>
#include <cstring>

#include "core/log.h"
#include "core/patch.h"
#include "engine/combat.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"
#include "modules/smooth/key_scroll.h"

namespace pstf::engine {
namespace {

template <class T>
T R(uint64_t va) {
  return *reinterpret_cast<const volatile T*>(va);
}
template <class T>
void W(uint64_t va, T v) {
  *reinterpret_cast<volatile T*>(va) = v;
}

using AdjustFn = uint64_t(__fastcall*)(void*, uint8_t);
using SpeedFn = uint32_t(__fastcall*)(uint64_t);
struct Rect { int32_t l, t, r, b; };
using FitFn = void(__fastcall*)(uint64_t, int32_t*, int32_t*, Rect);  // by value: a pointer to it on Windows, two registers on Linux

AdjustFn g_orig = nullptr;
SpeedFn g_speed = nullptr;
FitFn g_fit = nullptr;
bool g_on = true;
bool g_edge = false;  // edge (mouse) scrolling follows the same rule
smooth::KeyScroller g_ks;
double g_last_ms = 0.0;
int g_last_dir = 0;
KeyScrollStats g_stats;

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

const sym::Symbol* FindData(uint32_t rva) {
  for (const auto& s : sym::kData)
    if (s.rva == rva) return &s;
  return nullptr;
}

uint64_t Game() {
  const uint64_t c = R<uint64_t>(sym::kVaBaldurChitin);
  if (!PlausiblePtr(c)) return 0;
  const uint64_t g = R<uint64_t>(c + sym::kOffChitinGame);
  return PlausiblePtr(g) ? g : 0;
}

uint64_t ViewArea() {
  const uint64_t g = Game();
  if (!g) return 0;
  const uint64_t a = R<uint64_t>(g + sym::kOffGameAreas + 8ull * R<uint8_t>(g + sym::kOffGameVisibleIdx));
  return PlausiblePtr(a) ? a : 0;
}

// The engine skips key scrolling while the scroll lock is on (ENGINE_MODE 3 = PST:EE).
bool ScrollLocked() {
  if (R<int32_t>(sym::kVaEngineMode) != 3) return false;
  const uint64_t c = R<uint64_t>(sym::kVaBaldurChitin);
  const uint64_t w = PlausiblePtr(c) ? R<uint64_t>(c + sym::kOffChitinWorldScreen) : 0;
  return PlausiblePtr(w) && R<int32_t>(w + sym::kOffWorldScrollLock) != -1;
}

// --- held keys ---------------------------------------------------------------------------------------
using KeyFn = uint64_t(__fastcall*)(void*, int32_t);
KeyFn g_key_down = nullptr, g_key_up = nullptr;
smooth::KeyHeld g_held;
bool g_keys_on = false;

// Which scroll key (0 up .. 3 left) a keycode is bound to; -1 none. with_mod: the binding's modifier must be the
// one held now (the engine's own match); a release ignores it (the modifier may be let go first).
int ScrollKeyOf(uint64_t game, uint64_t screen, int32_t code, bool with_mod) {
  for (int k = 0; k < 4; ++k) {
    const uint32_t i = sym::kKeymapScrollUp + k;
    if (R<int32_t>(game + sym::kOffGameKeymapKey + 4ull * i) != code) continue;
    if (with_mod && R<int32_t>(game + sym::kOffGameKeymapMod + 4ull * i) != R<int32_t>(screen + sym::kOffScreenKeyMod))
      continue;
    return k;
  }
  return -1;
}

void PutHeldDir(uint64_t area, const char* why) {
  const int32_t before = R<int32_t>(area + sym::kOffAreaKeyScroll);
  const int32_t dir = ScrollLocked() ? 0 : g_held.Dir();
  if (dir == before) return;
  W<int32_t>(area + sym::kOffAreaKeyScroll, dir);
  Log("key scroll: held keys give direction %d, the engine had %d (%s)", dir, before, why);
}

// After the engine's own handling: each scroll key the engine took (its direction changed) or pressed while
// another is held counts as held; the direction is then the held keys' (it differs from the engine's only
// where the engine dropped a press: opposite keys, three keys, a roll from up to down with left held).
// A press the engine ignored with nothing held (text typed in a chat box) is left alone.
uint64_t __fastcall KeyDownDetour(void* self, int32_t n) {
  const uint64_t area = ViewArea(), game = Game();
  const auto screen = reinterpret_cast<uint64_t>(self);
  const int32_t before = area ? R<int32_t>(area + sym::kOffAreaKeyScroll) : 0;
  const uint64_t ret = g_key_down(self, n);
  if (!g_keys_on || !area || !game || area != ViewArea()) return ret;
  const bool took = R<int32_t>(area + sym::kOffAreaKeyScroll) != before || g_held.Any();
  bool any = false;
  for (int32_t j = 0; j < n && j < 64; ++j) {
    const int k = ScrollKeyOf(game, screen, R<int32_t>(screen + sym::kOffScreenKeys + 4ull * j), true);
    if (k < 0 || !took) continue;
    g_held.Press(k);
    any = true;
  }
  if (any) PutHeldDir(area, "press");
  return ret;
}

uint64_t __fastcall KeyUpDetour(void* self, int32_t n) {
  const uint64_t area = ViewArea(), game = Game();
  const auto screen = reinterpret_cast<uint64_t>(self);
  bool any = false;
  if (g_keys_on && game)
    for (int32_t j = 0; j < n && j < 64; ++j) {
      const int k = ScrollKeyOf(game, screen, R<int32_t>(screen + sym::kOffScreenKeys + 4ull * j), false);
      if (k < 0) continue;
      g_held.Release(k);
      any = true;
    }
  const uint64_t ret = g_key_up(self, n);
  if (any && area && area == ViewArea()) PutHeldDir(area, "release");
  return ret;
}

uint64_t __fastcall AdjustDetour(void* self, uint8_t dir) {
  const double now = plat::NowMs();
  // Frame time; capped so a hitch (or a stretch with no call: a scroll destination was running) never jumps.
  double ms = g_last_ms > 0.0 ? now - g_last_ms : 0.0;
  ms = std::clamp(ms, 0.0, 100.0);
  g_last_ms = now;

  const auto inf = reinterpret_cast<uint64_t>(self);
  const uint64_t area = inf - sym::kOffAreaInfinity;
  const int32_t key = R<int32_t>(area + sym::kOffAreaKeyScroll);
  const bool by_key = key == dir, by_edge = g_edge && key == 0 && R<int32_t>(area + sym::kOffAreaEdgeScroll) == dir;
  if (dir < 1 || dir > 8 || !(by_key || by_edge) || ScrollLocked() || CinematicCamera()) {
    g_ks.Reset();
    g_last_dir = 0;
    return g_orig(self, dir);
  }
  const int32_t x0 = R<int32_t>(inf + sym::kOffInfViewX), y0 = R<int32_t>(inf + sym::kOffInfViewY);
  uint64_t ret = 0;
  if (!g_on) {
    g_ks.Reset();
    ret = g_orig(self, dir);
  } else {
    const uint64_t g = Game();
    // Runs the engine's own bookkeeping (its frame-time stamp) without moving anything.
    ret = g_orig(self, 0);
    const double speed = smooth::KeyScrollSpeed(g ? g_speed(g) : 0u, R<uint8_t>(inf + sym::kOffInfScrollSlow),
                                                R<float>(sym::kVaMaxZoomOut), R<float>(inf + sym::kOffInfZoom));
    int32_t want_x = 0, want_y = 0;
    g_ks.Step(x0, y0, dir, speed, ms, &want_x, &want_y);
    int32_t x = want_x, y = want_y;
    Rect rect;
    std::memcpy(&rect, reinterpret_cast<const void*>(inf + sym::kOffInfViewRect), sizeof rect);
    g_fit(inf, &x, &y, rect);
    g_ks.Settle(want_x, want_y, x, y);
    // What the engine writes after a key step.
    W<int64_t>(inf + sym::kOffInfScrollDest, -1);
    W<int32_t>(inf + sym::kOffInfFineX, x * 10000);
    W<int32_t>(inf + sym::kOffInfFineY, y * 10000);
    W<int32_t>(inf + sym::kOffInfViewX, x);
    W<int32_t>(inf + sym::kOffInfViewY, y);
    W<int32_t>(inf + sym::kOffInfMoved, 1);
    if (dir != g_last_dir)
      Log("key scroll: %s direction %d at %.0f px/s (engine speed %u, zoom %.2f)", by_key ? "key" : "edge", dir, speed * 20.0,
          g ? g_speed(g) : 0u, double(R<float>(inf + sym::kOffInfZoom)));
  }
  g_last_dir = dir;
  ++g_stats.frames;
  g_stats.ms += ms;
  g_stats.dx += R<int32_t>(inf + sym::kOffInfViewX) - x0;
  g_stats.dy += R<int32_t>(inf + sym::kOffInfViewY) - y0;
  return ret;
}

}  // namespace

bool InstallKeyScroll(bool edge) {
  g_edge = edge;
  if (g_orig) return true;
  const sym::Symbol* adj = Find(sym::kRvaAdjustView);
  const sym::Symbol* spd = Find(sym::kRvaGetScrollSpeed);
  const sym::Symbol* fit = Find(sym::kRvaFitView);
  if (!adj || !spd || !fit || !CheckSymbol(*adj) || !CheckSymbol(*spd) || !CheckSymbol(*fit)) {
    Log("key scroll: bytes differ from this Torment.exe; keyboard scrolling stays the engine's");
    return false;
  }
  g_speed = reinterpret_cast<SpeedFn>(sym::kImageBase + spd->rva);
  g_fit = reinterpret_cast<FitFn>(sym::kImageBase + fit->rva);
  const uint64_t tramp = InlineHook(*adj, sizeof(sym::kAdjustViewBytes), reinterpret_cast<void*>(&AdjustDetour));
  if (!tramp) {
    Log("key scroll: AdjustViewPosition not hooked; keyboard scrolling stays the engine's");
    return false;
  }
  g_orig = reinterpret_cast<AdjustFn>(tramp);
  Log("key scroll: installed (one speed in all eight directions, edge scrolling %s)", edge ? "too" : "the engine's");

  // Held scroll keys: optional; without them the direction stays the engine's.
  const sym::Symbol* down = FindData(sym::kRvaSlotWorldKeyDown);
  const sym::Symbol* up = FindData(sym::kRvaSlotWorldKeyUp);
  if (!down || !up || !CheckSymbol(*down) || !CheckSymbol(*up)) {
    Log("key scroll: key handler slots differ; the direction stays the engine's");
    return true;
  }
  g_key_down = reinterpret_cast<KeyFn>(ReplacePointer(*down, reinterpret_cast<void*>(&KeyDownDetour)));
  g_key_up = reinterpret_cast<KeyFn>(ReplacePointer(*up, reinterpret_cast<void*>(&KeyUpDetour)));
  g_keys_on = g_key_down && g_key_up;
  Log("key scroll: held keys %s", g_keys_on ? "tracked (every held scroll key counts)" : "NOT tracked (slot patch failed)");
  return true;
}

void SetKeyScrollOn(bool on) {
  g_on = on;
  g_keys_on = on && g_key_down && g_key_up;
  g_held.Clear();
}

KeyScrollStats KeyScrollState(bool reset) {
  KeyScrollStats s = g_stats;
  s.on = g_on;
  if (const uint64_t a = ViewArea()) {
    s.key = R<int32_t>(a + sym::kOffAreaKeyScroll);
    s.view_x = R<int32_t>(a + sym::kOffAreaInfinity + sym::kOffInfViewX);
    s.view_y = R<int32_t>(a + sym::kOffAreaInfinity + sym::kOffInfViewY);
  }
  if (reset) g_stats = KeyScrollStats{};
  return s;
}

}  // namespace pstf::engine
