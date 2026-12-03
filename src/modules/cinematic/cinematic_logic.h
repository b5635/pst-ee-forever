// SPDX-License-Identifier: GPL-2.0-or-later
// Spell cinematics ([cinematic]): pure rules, no engine access (unit test tests/unit/test_cinematic.cpp).
// Presentation only: the freeze, its blocked input, the spell's effects and timing stay the engine's.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>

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

// The light a missile throws on the floor (GRNDGLOW): the engine only has a brightness for it, so it is gray under every
// spell. Percent of red, green, blue per missile BAM, from its own art; it is added squared, so these are paler than they look.
// The six BAMs whose projectile has the light (PRO flag 0x40, CProjectilePSTMissile, CBallLightningSphere).
struct FloorLight {
  const char* bam;
  uint8_t r, g, b;
};
inline constexpr FloorLight kFloorLights[] = {
    {"SPMAGMIS", 100, 72, 100},  // Magic Missile
    {"S045FMSL", 55, 74, 100},   // Force Missiles
    {"FRBLGREN", 75, 95, 40},    // Elemental Strike
    {"S034BALL", 90, 78, 100},   // Ball Lightning
    {"FRBLYLLO", 100, 80, 35},   // Tongues of Flame
    {"FRBLBLUE", 45, 65, 100},   // Reign of Anger
};
inline const FloorLight* FindFloorLight(const char* bam) {
  for (const FloorLight& f : kFloorLights)
    if (std::strncmp(f.bam, bam, 8) == 0) return &f;
  return nullptr;
}
// The engine's colour `bgr` (0x00BBGGRR) as a light of `f`'s colour; no `f` = unchanged. Only its brightness counts: the engine
// adds half of what the floor's tint lacks per channel, so on a red-lit floor its light is cyan.
inline uint32_t TintFloorLight(uint32_t bgr, const FloorLight* f) {
  if (!f) return bgr;
  const uint32_t v = ((bgr & 0xFF) + (bgr >> 8 & 0xFF) + (bgr >> 16 & 0xFF)) / 3;
  return v * f->r / 100 | (v * f->g / 100) << 8 | (v * f->b / 100) << 16;
}

}  // namespace pstf::cinematic
