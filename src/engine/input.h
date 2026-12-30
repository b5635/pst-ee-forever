// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: real input for tests. Events go into SDL's own queue (SDL_PushEvent), so the engine reads
// them in CChitin::ProcessEvents exactly as a hand on the mouse/keyboard: the UI, key bindings and the click
// paths (containers, doors, travel regions, the Rest button) all run. Game thread only.
// Evidence: src/engine/symbols.h ("input injection").
#pragma once
#include <cstdint>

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
// Not before the game runs: SDL_AddEventWatch faults until SDL is initialized.
bool WatchMouse(MouseWatchFn fn);  // once per listener (4 at most); false when SDL_AddEventWatch differs from the manifest
// The engine's mouse position in UI px (CBaldurChitin +0xFD0, what the menus hit-test). False without one.
bool MouseUi(int* x, int* y);

// Mouse moves merged (motion_filter.h): the engine's SDL_PollEvent calls go through it. Once; false when they differ.
bool InstallMouseMoves();
struct MouseMoveStats {
  bool installed = false, on = false;
  uint64_t merged = 0, waited = 0;  // moves folded into a newer one, moves left for the next frame
};
MouseMoveStats MouseMoves(int on = -1);  // 0 = as the engine does it (A/B), 1 = merged, -1 = look
// Test: a mouse that reports `hz` moves a second for `ms`, from a thread, to and fro between two window points.
bool MouseFlood(int hz, int ms, int x0, int y0, int x1, int y1);

}  // namespace pstf::engine
