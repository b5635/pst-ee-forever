// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: keyboard camera scrolling (symbols.h "Keyboard scrolling", rules smooth/key_scroll.h).
// CInfinity::AdjustViewPosition is hooked; while the area's key-scroll direction is the one it was called
// with, the view moves at one speed in all eight directions with the sub-pixel rest kept; the same for
// edge (mouse) scrolling when asked. Everything else stays the engine's. Presentation only: the view position is not saved.
// Game thread only.
#pragma once
#include <cstdint>

namespace pstf::engine {

// False when a manifest byte differs (then nothing is patched). edge: the mouse at the screen edge scrolls by the same
// rule.
bool InstallKeyScroll(bool edge);

// Probe: our rule on/off at run time (off = the engine's own step; the counters still run).
void SetKeyScrollOn(bool on);

struct KeyScrollStats {
  bool on = false;
  int key = 0;             // the visible area's key-scroll direction now (0 none)
  int frames = 0;          // frames that scrolled by key or edge since the last reset
  double ms = 0;           // time those frames covered
  int dx = 0, dy = 0;      // view distance moved by them, px (signed)
  int view_x = 0, view_y = 0;
};
KeyScrollStats KeyScrollState(bool reset);

}  // namespace pstf::engine
