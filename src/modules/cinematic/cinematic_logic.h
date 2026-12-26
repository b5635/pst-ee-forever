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

// Scenes painted for the zoomed view (640 px wide): without the zoom they are a box in the middle of the screen, with cut edges
// and a white square for the lightning. Windows code range of each spell's AIUpdate.
struct PaintedScene {
  const char* spell;
  uint64_t lo, hi;  // from the start of the game's image
  bool wide = false;  // a picture 640 px wide that must fill the screen
};
inline constexpr PaintedScene kPaintedScenes[] = {
#ifdef PSTF_LINUX_GAME
    {"Mechanus Cannon", 0x2D56B0, 0x2D5F93}, {"Abyssal Fury", 0x2E2800, 0x2E449B}, {"Celestial Host", 0x302B20, 0x30621E},
    {"Deathbolt", 0x309E20, 0x30B4C5},       {"Stygian Ice Storm", 0x301C30, 0x302559, true},
#else
    {"Mechanus Cannon", 0x261040, 0x261700}, {"Abyssal Fury", 0x265960, 0x267150}, {"Celestial Host", 0x268EA0, 0x26C750},
    {"Deathbolt", 0x26EA20, 0x270A90},       {"Stygian Ice Storm", 0x277C70, 0x2783F0, true},
#endif
};
inline const PaintedScene* FindPaintedScene(uint64_t ret, uint64_t image = 0x140000000ull) {
  for (const PaintedScene& s : kPaintedScenes)
    if (FromSpellCode(ret, image + s.lo, image + s.hi)) return &s;
  return nullptr;
}

// The zoom a spell asks for is skipped (no_zoom), but never a painted scene's; 0 is the engine's "zoom off" reset and always goes
// through.
inline bool SkipZoom(bool no_zoom, bool from_spell, bool painted, float zoom) {
  return no_zoom && from_spell && !painted && zoom != 0.0f;
}
// Stygian Ice Storm asks for 0.5 whatever the screen; its sheet of ice is 640 px wide, so on a wide one black strips stay at the
// sides. `max_in` = the zoom that shows 640 px.
inline float FitZoom(const PaintedScene* s, float zoom, float max_in) {
  return s && s->wide && zoom == 0.5f && max_in > 0 ? std::min(zoom, max_in) : zoom;
}

// One drawn frame of the way back to the player's zoom: half a zoom unit a second, so no jump; ends exactly there.
inline float ZoomBackStep(float now, float before, float seconds) {
  const float d = 0.5f * std::max(0.0f, std::min(0.1f, seconds));
  return now < before ? std::min(before, now + d) : std::max(before, now - d);
}

// A white-out (Rune of Torment, Meteor Storm Bombardment ...): the engine multiplies every pixel by 1 + 32 * brightness / 255 after
// the gamma. How white that is, 0..1: 0 = the player's own setting (`own`), near 1 = 9 x and a high gamma.
inline float WhiteOut(int brightness, float gamma, int own, float own_gamma) {
  const float gain = (1.0f + 32.0f * float(brightness) / 255.0f) / (1.0f + 32.0f * float(own) / 255.0f);
  const float curve = own_gamma > 0 ? gamma / own_gamma : 1.0f;
  return gain <= 1.0f && curve <= 1.0f ? 0.0f : 1.0f - 1.0f / (std::max(1.0f, gain) * std::max(1.0f, curve));
}

// A step of the tint's way back (CScreenRangeFlashTint::RestoreTint) that is 0 although the channel is not there yet: the tint
// never ends. 4 per tick is what the spells use.
inline int TintStep(int step, int now, int light) { return step != 0 || now == light ? step : now < light ? 4 : -4; }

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
