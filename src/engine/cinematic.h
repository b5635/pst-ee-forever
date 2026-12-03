// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter for the spell cinematics (symbols.h "spell cinematics"): the spell freeze's hidden UI, the spells'
// camera zoom and the full-screen flashes. Game thread only.
#pragma once
#include <cstdint>

namespace pstf::engine {

// The world is frozen by a cinematic spell (g_PST +0x670).
bool SpellFrozen();
// The engine's UI hidden byte (uiSetHidden).
bool UiHidden();

// keep_ui: CBaldurEngine::RenderUI draws the menus with the hidden byte cleared while the spell freeze holds it
// (input stays blocked: uiEventMenuStack still reads the byte). False when the site differs.
bool InstallKeepUi();
// no_zoom: CInfinity::SetZoom calls from the PST spell code are skipped. False when the site differs.
bool InstallNoZoom();
// Flash state of the area being drawn: take = a flash frame is due this Render -> its colour, the engine's
// count is set to 0 for the call (it draws the world) and `Restore` puts back count - 1 after it.
bool GlFlashSitesOk();
bool TakeAreaFlash(uint64_t area, uint32_t* bgr);
void RestoreAreaFlash();
// The light a missile throws on the floor: 0 = the engine's gray, 1 = in the missile's colour, 2 = none. False when the sites differ.
bool InstallFloorLight(int mode);
void SetFloorLight(int mode);  // probe
// Tint of the floor light being drawn (0x00BBGGRR, 0xFFFFFF = none): the lighting module's light of it follows.
uint32_t FloorLightTint();

struct CinematicStats {
  uint64_t ui_frames = 0;     // RenderUI calls that drew the menus during a spell freeze
  uint64_t freezes = 0;       // spell freezes seen (frozen edge in RenderUI)
  uint64_t zoom_skipped = 0;  // SetZoom calls from spell code skipped
  uint64_t zoom_passed = 0;   // SetZoom calls from spell code passed (0 resets, or no_zoom off)
  uint64_t flashes = 0;       // flash frames taken over
  uint32_t last_flash = 0;    // its colour 0x00BBGGRR
  uint64_t floor_lights = 0;  // floor lights drawn
  uint64_t floor_hidden = 0;  // left out
  uint64_t floor_tinted = 0;  // of them in their missile's colour
  uint32_t floor_color = 0;   // the last tinted one's colour 0x00BBGGRR
};
const CinematicStats& Cinematic();

}  // namespace pstf::engine
