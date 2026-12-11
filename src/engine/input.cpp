// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/input.h"

#include <cstdint>
#include <cstring>

#include "core/patch.h"
#include "engine/symbols.h"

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
MouseWatchFn g_watch = nullptr;
int __cdecl OnSdlEvent(void*, SdlEvent* e) {
  if (!g_watch || !e) return 1;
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
  g_watch(m);
  return 1;
}
}  // namespace

bool WatchMouse(MouseWatchFn fn) {
  if (g_watch) {
    g_watch = fn;
    return true;
  }
  const sym::Symbol* add = nullptr;
  for (const auto& s : sym::kAll)
    if (s.rva == sym::kRvaSdlAddEventWatch) add = &s;
  if (!add || !CheckSymbol(*add)) return false;
  g_watch = fn;
  using AddFn = void*(__fastcall*)(int(__cdecl*)(void*, SdlEvent*), void*);
  return reinterpret_cast<AddFn>(Va(sym::kRvaSdlAddEventWatch))(&OnSdlEvent, nullptr) != nullptr;
}

bool MouseUi(int* x, int* y) {
  const uint64_t c = R<uint64_t>(sym::kVaBaldurChitin);
  if (!c) return false;
  *x = R<int32_t>(c + sym::kOffChitinMouse);
  *y = R<int32_t>(c + sym::kOffChitinMouse + 4);
  return true;
}

}  // namespace pstf::engine
