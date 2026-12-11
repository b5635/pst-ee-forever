// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: real input for tests. Events go into SDL's own queue (SDL_PushEvent), so the engine reads
// them in CChitin::ProcessEvents exactly as a hand on the mouse/keyboard: the UI, key bindings and the click
// paths (containers, doors, travel regions, the Rest button) all run. Game thread only.
// Evidence: src/engine/symbols.h ("input injection").
#pragma once

namespace pstf::engine {

bool InputAvailable();  // SDL_PushEvent + mouseToScreen bytes match, a CVidMode exists

// Engine screen px (the UI / PSTF_CursorWorld space) -> game window px, so that mouseToScreen gives back
// exactly sx, sy. False without a CVidMode or when no window point maps there.
bool ScreenToWindow(int sx, int sy, int* wx, int* wy);
void WindowToScreen(int wx, int wy, int* sx, int* sy);

// Each pushes one SDL event; false when SDL refused it (queue full, filtered). x, y = window px.
bool PushMouseMotion(int wx, int wy);
bool PushMouseButton(int button, bool down, int clicks, int wx, int wy);
bool PushKey(int keycode, int scancode, int mod, bool down);

// Mouse buttons and the wheel as SDL delivers them (also the ones pushed above): an SDL event watch, called on the
// game thread while SDL pumps its events. kind 1 button down, 2 button up (button 1 = left), 3 wheel (dy + = up).
struct MouseEvent {
  int kind = 0, button = 0, dy = 0;
};
using MouseWatchFn = void (*)(const MouseEvent&);
bool WatchMouse(MouseWatchFn fn);  // once; false when SDL_AddEventWatch differs from the manifest
// The engine's mouse position in UI px (CBaldurChitin +0xFD0, what the menus hit-test). False without one.
bool MouseUi(int* x, int* y);

}  // namespace pstf::engine
