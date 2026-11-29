// SPDX-License-Identifier: GPL-2.0-or-later
// Spell cinematics ([cinematic]): pure rules, no engine access (unit test tests/unit/test_cinematic.cpp).
// Presentation only: the freeze, its blocked input, the spell's effects and timing stay the engine's.
#pragma once
#include <algorithm>
#include <cstdint>

namespace pstf::cinematic {

// CGameArea::Render (win 14019E572) draws a flash frame instead of the world while count > 0 and count >= fade,
// one per Render, counting down (symbols.h kOffAreaFlashCount).
inline bool FlashDraws(int16_t count, int16_t fade) { return count > 0 && count >= fade; }

// What the engine's flash frame leaves behind: the count after this frame.
inline int16_t FlashAfter(int16_t count) { return static_cast<int16_t>(count - 1); }

// [cinematic] flash_strength (percent, 100 = the engine's solid frame) -> the overlay's alpha, 0.05..1.
inline float FlashAlpha(int strength_pct) {
  const int p = std::max(5, std::min(100, strength_pct));
  return static_cast<float>(p) / 100.0f;
}

// Softened flashes are drawn over the world as a translucent quad; strength 100 leaves the engine's frame alone.
inline bool FlashSoftened(bool on, int strength_pct) { return on && strength_pct < 100; }

// A SetZoom call made by a PST spell object (its return address in the spell code, symbols.h kVaSpellCodeLo/Hi).
inline bool FromSpellCode(uint64_t ret, uint64_t lo, uint64_t hi) { return ret >= lo && ret < hi; }

// The zoom a spell asks for is skipped (no_zoom); 0 is the engine's "zoom off" reset and always goes through.
inline bool SkipZoom(bool no_zoom, bool from_spell, float zoom) { return no_zoom && from_spell && zoom != 0.0f; }

// keep_ui: the menus are drawn with the hidden byte cleared while the spell freeze hides them.
inline bool ShowUi(bool keep_ui, bool frozen, bool hidden) { return keep_ui && frozen && hidden; }

}  // namespace pstf::cinematic
