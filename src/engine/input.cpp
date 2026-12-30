// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/input.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <thread>

#include "core/log.h"
#include "core/patch.h"
#include "engine/motion_filter.h"
#include "engine/symbols.h"
#include "platform/platform.h"

namespace pstf::engine {
namespace {
template <typename T>
T R(uint64_t a) { return *reinterpret_cast<const volatile T*>(a); }

uint64_t VidMode() {
  const uint64_t c = R<uint64_t>(sym::kVaBaldurChitin);
  return c ? R<uint64_t>(c + sym::kOffChitinVidMode) : 0;
}

// SDL_Event (SDL2): a 56-byte union.
struct SdlEvent {
  uint8_t b[56];
  void Set32(int off, uint32_t v) { std::memcpy(b + off, &v, 4); }
  void Set16(int off, uint16_t v) { std::memcpy(b + off, &v, 2); }
};
constexpr uint32_t kKeyDown = 0x300, kKeyUp = 0x301, kMouseMotion = 0x400, kButtonDown = 0x401, kButtonUp = 0x402;

bool Push(SdlEvent& e) {
  using Fn = int(__fastcall*)(SdlEvent*);
  return reinterpret_cast<Fn>(Va(sym::kRvaSdlPushEvent))(&e) == 1;
}

// mouseToScreen as the engine computes it (win 1404A7FE0), from the same fields.
void Forward(uint64_t vm, int wx, int wy, int* sx, int* sy) {
  const int sw = R<uint16_t>(sym::kVaScreenWidth), sh = R<uint16_t>(sym::kVaScreenHeight);
  const int ww = R<int32_t>(vm + sym::kOffVidWinW), wh = R<int32_t>(vm + sym::kOffVidWinH);
  *sx = ww ? sw * (wx - R<int32_t>(vm + sym::kOffVidOffX)) / ww : 0;
  *sy = wh ? sh * (wy + 2 * R<int32_t>(vm + sym::kOffVidBarY) - R<int32_t>(vm + sym::kOffVidOffY)) / wh : 0;
}
}  // namespace

bool InputAvailable() {
  static const int ok = [] {
    int found = 0;
    for (const auto& s : sym::kAll)
      if (s.rva == sym::kRvaSdlPushEvent || s.rva == sym::kRvaMouseToScreen) {
        if (!CheckSymbol(s)) return 0;
        ++found;
      }
    return found == 2 ? 1 : 0;
  }();
  return ok != 0 && VidMode() != 0;
}

void WindowToScreen(int wx, int wy, int* sx, int* sy) {
  const uint64_t vm = VidMode();
  if (!vm) {
    *sx = *sy = -1;
    return;
  }
  Forward(vm, wx, wy, sx, sy);
}

bool ScreenToWindow(int sx, int sy, int* wx, int* wy) {
  const uint64_t vm = VidMode();
  if (!vm) return false;
  const int sw = R<uint16_t>(sym::kVaScreenWidth), sh = R<uint16_t>(sym::kVaScreenHeight);
  const int ww = R<int32_t>(vm + sym::kOffVidWinW), wh = R<int32_t>(vm + sym::kOffVidWinH);
  if (sw <= 0 || sh <= 0 || ww <= 0 || wh <= 0) return false;
  // Inverse with rounding up, then the nearest window point that maps exactly (integer division).
  const int gx = (sx * ww + sw - 1) / sw + R<int32_t>(vm + sym::kOffVidOffX);
  const int gy = (sy * wh + sh - 1) / sh + R<int32_t>(vm + sym::kOffVidOffY) - 2 * R<int32_t>(vm + sym::kOffVidBarY);
  for (int d = 0; d <= 4; ++d)
    for (int dy = -d; dy <= d; ++dy)
      for (int dx = -d; dx <= d; ++dx) {
        int x = 0, y = 0;
        Forward(vm, gx + dx, gy + dy, &x, &y);
        if (x == sx && y == sy) {
          *wx = gx + dx, *wy = gy + dy;
          return true;
        }
      }
  return false;
}

bool PushMouseMotion(int wx, int wy) {
  SdlEvent e{};
  e.Set32(0, kMouseMotion);
  e.Set32(0x14, static_cast<uint32_t>(wx));
  e.Set32(0x18, static_cast<uint32_t>(wy));
  return Push(e);
}

bool PushMouseButton(int button, bool down, int clicks, int wx, int wy) {
  SdlEvent e{};
  e.Set32(0, down ? kButtonDown : kButtonUp);
  e.b[0x10] = static_cast<uint8_t>(button);
  e.b[0x11] = down ? 1 : 0;  // SDL_PRESSED / SDL_RELEASED
  e.b[0x12] = static_cast<uint8_t>(clicks < 1 ? 1 : clicks);
  e.Set32(0x14, static_cast<uint32_t>(wx));
  e.Set32(0x18, static_cast<uint32_t>(wy));
  return Push(e);
}

bool PushKey(int keycode, int scancode, int mod, bool down) {
  SdlEvent e{};
  e.Set32(0, down ? kKeyDown : kKeyUp);
  e.b[0xC] = down ? 1 : 0;  // state
  e.Set32(0x10, static_cast<uint32_t>(scancode));
  e.Set32(0x14, static_cast<uint32_t>(keycode));
  e.Set16(0x18, static_cast<uint16_t>(mod));
  return Push(e);
}

namespace {
MouseWatchFn g_watch[4] = {};
bool g_watching = false;
int __cdecl OnSdlEvent(void*, SdlEvent* e) {
  if (!e) return 1;
  uint32_t type = 0;
  std::memcpy(&type, e->b, 4);
  MouseEvent m;
  if (type == kButtonDown || type == kButtonUp) {
    m.kind = type == kButtonDown ? 1 : 2;
    m.button = e->b[0x10];
  } else if (type == 0x403) {
    int32_t dy = 0;
    std::memcpy(&dy, e->b + 0x14, 4);
    m.kind = 3, m.dy = dy;
  } else {
    return 1;
  }
  for (MouseWatchFn fn : g_watch)
    if (fn) fn(m);
  return 1;
}
}  // namespace

bool WatchMouse(MouseWatchFn fn) {
  MouseWatchFn* free_slot = nullptr;
  for (MouseWatchFn& w : g_watch) {
    if (w == fn) return true;
    if (!w && !free_slot) free_slot = &w;
  }
  if (!free_slot) return false;
  if (g_watching) {
    *free_slot = fn;
    return true;
  }
  const sym::Symbol* add = nullptr;
  for (const auto& s : sym::kAll)
    if (s.rva == sym::kRvaSdlAddEventWatch) add = &s;
  if (!add || !CheckSymbol(*add)) return false;
  *free_slot = fn;
  using AddFn = void*(__fastcall*)(int(__cdecl*)(void*, SdlEvent*), void*);
  g_watching = reinterpret_cast<AddFn>(Va(sym::kRvaSdlAddEventWatch))(&OnSdlEvent, nullptr) != nullptr;
  if (!g_watching) *free_slot = nullptr;
  return g_watching;
}

namespace {
using PollFn = int(__fastcall*)(SdlEventBytes*);
PollFn g_poll = nullptr;
bool g_merge = true;
MotionFilter g_moves;
int __fastcall PollDetour(SdlEventBytes* e) {
  // Switched off in the middle: an event still held goes out first.
  return g_merge || g_moves.Holds() ? g_moves.Next(e, [](SdlEventBytes* x) { return g_poll(x) != 0; }) : g_poll(e);
}
}  // namespace

bool InstallMouseMoves() {
  if (g_poll) return true;
  const uint32_t sites[] = {sym::kRvaPollCall, sym::kRvaPollCall2};
  const sym::Symbol* found[2] = {};
  int n = 0;
  for (const uint32_t rva : sites)
    for (const auto& s : sym::kAll)
      if (s.rva == rva && CheckSymbol(s)) found[n++] = &s;
  if (n != static_cast<int>(sizeof sites / sizeof sites[0])) {
    Log("input: the event loop's SDL_PollEvent differs from the manifest: every mouse move is handled on its own");
    return false;
  }
  g_poll = reinterpret_cast<PollFn>(static_cast<uintptr_t>(sym::kVaSdlPollEvent));
  for (int i = 0; i < n; ++i) RedirectCall(*found[i], reinterpret_cast<void*>(&PollDetour));
  Log("input: mouse moves in a row are handled as one, one a frame");
  return true;
}

MouseMoveStats MouseMoves(int on) {
  if (on >= 0) g_merge = on != 0;
  return {g_poll != nullptr, g_merge, g_moves.merged, g_moves.waited};
}

bool MouseFlood(int hz, int ms, int x0, int y0, int x1, int y1) {
  if (!InputAvailable() || hz < 1 || hz > 8000 || ms < 1 || ms > 20000) return false;
  std::thread([=] {
    const double t0 = plat::NowMs();
    for (int64_t i = 0, last = 0;; ) {
      const double t = plat::NowMs() - t0;
      if (t >= ms) return;
      for (last = static_cast<int64_t>(t * hz / 1000.0); i < last; ++i) {
        const double k = 0.5 - 0.5 * std::cos(double(i) / hz * 6.2831853 * 2.0);  // two sweeps a second
        PushMouseMotion(x0 + static_cast<int>((x1 - x0) * k), y0 + static_cast<int>((y1 - y0) * k));
      }
      std::this_thread::yield();
    }
  }).detach();
  return true;
}

bool MouseUi(int* x, int* y) {
  const uint64_t c = R<uint64_t>(sym::kVaBaldurChitin);
  if (!c) return false;
  *x = R<int32_t>(c + sym::kOffChitinMouse);
  *y = R<int32_t>(c + sym::kOffChitinMouse + 4);
  return true;
}

}  // namespace pstf::engine
