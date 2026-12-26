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
void SetKeepUi(bool on);  // off = the hook hands every frame to the engine
// CInfinity::SetZoom calls from the PST spell code: skipped with `no_zoom` (not a painted scene's), fitted to the screen, and the
// zoom is the one from before the spell again when its freeze is over (StepZoomBack, once per frame). False when the site differs.
bool InstallZoom(bool no_zoom);
void StepZoomBack();
// A screen tint that can never reach the light again gets a step that can. False when the site differs.
bool InstallTintEnd();
void SetTintEnd(bool on);
void SetZoomRules(bool no_zoom, bool fit);  // fit off = every zoom as the engine asks for it
// Probe: the visible area's zoom (bigger = more of the world; 1 = a world px per screen px); a value sets it (needs InstallZoom).
float ZoomProbe(float set);
// Flash state of the area being drawn: take = a flash frame is due this Render -> its colour, the engine's
// count is set to 0 for the call (it draws the world) and `Restore` puts back count - 1 after it.
bool GlFlashSitesOk();
bool TakeAreaFlash(uint64_t area, uint32_t* bgr);
void RestoreAreaFlash();
// A spell's white-out: how white (cinematic::WhiteOut) the engine would make this frame, its brightness and gamma set to the player's
// own until EndWhiteOut puts the spell's back (before the next AI update, which reads them). 0 = none.
bool WhiteOutSitesOk();
float TakeWhiteOut();
void EndWhiteOut();
// The light a missile throws on the floor: 0 = the engine's gray, 1 = in the missile's colour, 2 = none. False when the sites differ.
bool InstallFloorLight(int mode);
void SetFloorLight(int mode);  // 0 = the engine's gray
// Tint of the floor light being drawn (0x00BBGGRR, 0xFFFFFF = none): the lighting module's light of it follows.
uint32_t FloorLightTint();

struct CinematicStats {
  uint64_t ui_frames = 0;     // RenderUI calls that drew the menus during a spell freeze
  uint64_t freezes = 0;       // spell freezes seen (frozen edge in RenderUI)
  uint64_t zoom_skipped = 0;  // SetZoom calls from spell code skipped
  uint64_t zoom_passed = 0;   // SetZoom calls from spell code passed (0 resets, or no_zoom off)
  uint64_t zoom_back = 0;     // zooms we had to put back after a spell
  uint64_t white_frames = 0;  // frames of a white-out we took over
  uint64_t tints_freed = 0;   // screen tints that would have stayed
  uint64_t flashes = 0;       // flash frames taken over
  uint32_t last_flash = 0;    // its colour 0x00BBGGRR
  uint64_t floor_lights = 0;  // floor lights drawn
  uint64_t floor_hidden = 0;  // left out
  uint64_t floor_tinted = 0;  // of them in their missile's colour
  uint32_t floor_color = 0;   // the last tinted one's colour 0x00BBGGRR
};
const CinematicStats& Cinematic();

}  // namespace pstf::engine
