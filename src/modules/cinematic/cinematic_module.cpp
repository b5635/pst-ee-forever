// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/cinematic/cinematic_module.h"

#include <algorithm>

#include "core/config.h"
#include "core/live_options.h"
#include "core/log.h"
#include "core/tick.h"
#include "engine/cinematic.h"
#include "engine/lua.h"
#include "engine/render.h"
#include "engine/soft_draw.h"
#include "modules/cinematic/cinematic_logic.h"
#include "modules/dev/lua_bridge.h"

namespace pstf::cinematic {
namespace {

bool g_keep_ui = false, g_no_zoom = false, g_soft = false;
int g_strength = 100;
float g_alpha = 1.0f;
bool g_flash_due = false;
bool g_white_on = false;
float g_white = 0;  // a spell's white-out on this frame
void EndWhite(uint64_t) { engine::EndWhiteOut(); }
uint32_t g_flash_bgr = 0;
uint64_t g_drawn = 0, g_draw_fail = 0;

void PreDraw() {
  g_flash_due = g_soft && engine::TakeAreaFlash(engine::WorldPassArea(), &g_flash_bgr);
  g_white = g_white_on ? engine::TakeWhiteOut() : 0.0f;
}

void PostDraw() {
  if (g_white > 0) {  // over-exposed first, then a veil: a veil alone looks like fog
    engine::DrawWorldBrighter(1.0f + 3.0f * g_white * g_alpha);
    engine::DrawWorldTint(0xFFFFFF, g_white * g_alpha * 0.6f);
  }
  if (!g_flash_due) return;
  g_flash_due = false;
  engine::RestoreAreaFlash();
  if (engine::DrawWorldTint(g_flash_bgr, g_alpha)) {
    if (g_drawn++ % 60 == 0)
      Log("cinematic: flash %06X drawn at %d%% over the world (%llu so far)", g_flash_bgr, g_strength,
          static_cast<unsigned long long>(g_drawn));
  } else if (g_draw_fail++ == 0) {
    Log("cinematic: flash %06X not drawn (GL unavailable)", g_flash_bgr);
  }
}

// PSTF_Cinematic() -> keep_ui, no_zoom, strength (0 = off), frozen, hidden, freezes, ui frames, zooms skipped,
// zooms passed, flashes, flashes drawn, last flash colour.
int __cdecl LuaState(engine::LuaState* L) {
  const engine::CinematicStats& s = engine::Cinematic();
  // log when something but the UI frame counter changed (tests call it every frame)
  static uint64_t last_sig = ~0ull;
  const uint64_t sig = s.freezes * 1000003ull + s.zoom_skipped * 10007ull + s.flashes * 101ull + g_drawn * 7ull +
                       (engine::SpellFrozen() ? 3 : 0) + (engine::UiHidden() ? 1 : 0);
  if (sig != last_sig)
  Log("lua: PSTF_Cinematic -> keep_ui %d no_zoom %d strength %d frozen %d hidden %d freezes %llu ui %llu zoom "
      "skipped %llu passed %llu flashes %llu drawn %llu last %06X",
      g_keep_ui, g_no_zoom, g_soft ? g_strength : 0, engine::SpellFrozen(), engine::UiHidden(),
      static_cast<unsigned long long>(s.freezes), static_cast<unsigned long long>(s.ui_frames),
      static_cast<unsigned long long>(s.zoom_skipped), static_cast<unsigned long long>(s.zoom_passed),
      static_cast<unsigned long long>(s.flashes), static_cast<unsigned long long>(g_drawn), s.last_flash);
  last_sig = sig;
  engine::LuaPushNumber(L, g_keep_ui);
  engine::LuaPushNumber(L, g_no_zoom);
  engine::LuaPushNumber(L, g_soft ? g_strength : 0);
  engine::LuaPushNumber(L, engine::SpellFrozen());
  engine::LuaPushNumber(L, engine::UiHidden());
  engine::LuaPushNumber(L, double(s.freezes));
  engine::LuaPushNumber(L, double(s.ui_frames));
  engine::LuaPushNumber(L, double(s.zoom_skipped));
  engine::LuaPushNumber(L, double(s.zoom_passed));
  engine::LuaPushNumber(L, double(s.flashes));
  engine::LuaPushNumber(L, double(g_drawn));
  engine::LuaPushNumber(L, double(s.last_flash));
  return 12;
}

// PSTF_Zoom([z]) -> the view's zoom (bigger = more of the world); z sets it.
int __cdecl LuaZoom(engine::LuaState* L) {
  const float z = engine::ZoomProbe(static_cast<float>(engine::LuaNumberArg(L, 1, 0)));
  Log("lua: PSTF_Zoom -> %.2f", z);
  engine::LuaPushNumber(L, z);
  return 1;
}

// PSTF_FloorLight([0|1|2]) -> floor lights drawn, of them in their missile's colour, the last one's r, g, b, left out.
int __cdecl LuaFloorLight(engine::LuaState* L) {
  const int mode = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (mode >= 0 && mode <= 2) engine::SetFloorLight(mode);
  const engine::CinematicStats& s = engine::Cinematic();
  const uint32_t c = s.floor_color;
  engine::LuaPushNumber(L, double(s.floor_lights));
  engine::LuaPushNumber(L, double(s.floor_tinted));
  engine::LuaPushNumber(L, c & 0xFF);
  engine::LuaPushNumber(L, c >> 8 & 0xFF);
  engine::LuaPushNumber(L, c >> 16 & 0xFF);
  engine::LuaPushNumber(L, double(s.floor_hidden));
  return 6;
}

// The switches. Each puts its hooks in the first time it is on (at the start or from the options panel); after that a flag
// decides. False = its sites differ from the manifest.
bool KeepUi(bool on) {
  if (on && !engine::InstallKeepUi()) return false;
  engine::SetKeepUi(on);
  g_keep_ui = on;
  return true;
}

bool Zoom(bool no_zoom, bool fit) {
  static bool back = false;  // the way back to the player's zoom is in
  if (no_zoom || fit) {
    if (!engine::InstallZoom(no_zoom) || (!back && !engine::InstallWorldPreDraw(&engine::StepZoomBack))) return false;
    if (!back) dev::AddLuaFunction("PSTF_Zoom", &LuaZoom);
    back = true;
  }
  engine::SetZoomRules(no_zoom, no_zoom || fit);
  g_no_zoom = no_zoom;
  return true;
}

bool TintEnd(bool on) {
  if (on && !engine::InstallTintEnd()) return false;
  engine::SetTintEnd(on);
  return true;
}

// soft_flash and flash_strength together: at 100 % the flashes are the engine's.
bool Flashes(bool soft, int strength) {
  g_strength = std::max(5, std::min(100, strength));
  g_alpha = FlashAlpha(g_strength);
  static bool in = false, white = false;
  const bool on = FlashSoftened(soft, g_strength);
  if (on && !in) {
    in = engine::GlFlashSitesOk() && engine::InstallWorldPreDraw(&PreDraw) && engine::InstallWorldPostDraw(&PostDraw);
    if (!in) return false;
    white = engine::WhiteOutSitesOk() && AddTickHandler(&EndWhite, "white-out", nullptr);
    if (!white) Log("cinematic: brightness sites differ: white-outs stay the engine's");
  }
  g_soft = on;
  g_white_on = on && white;
  return true;
}

bool FloorPart(int mode) {
  if (mode != 1 && mode != 2) {
    engine::SetFloorLight(0);
    return true;
  }
  if (!engine::InstallFloorLight(mode)) return false;
  static bool probe = false;
  if (!probe) probe = true, dev::AddLuaFunction("PSTF_FloorLight", &LuaFloorLight);
  return true;
}

void LiveCinematic(std::string_view id, int v) {
  const IniMap ini = ConfigOnDisk();
  const bool on = v != 0;
  bool ok = true;
  if (id == "cinematic.keep_ui") ok = KeepUi(on);
  else if (id == "cinematic.no_zoom") ok = Zoom(on, IniBool(ini, "cinematic.fit_zoom", false));
  else if (id == "cinematic.fit_zoom") ok = Zoom(IniBool(ini, "cinematic.no_zoom", false), on);
  else if (id == "cinematic.tint_end") ok = TintEnd(on);
  else if (id == "cinematic.soft_flash") ok = Flashes(on, IniInt(ini, "cinematic.flash_strength", 40));
  else if (id == "cinematic.flash_strength") ok = Flashes(IniBool(ini, "cinematic.soft_flash", false), v);
  else if (id == "cinematic.floor_light") ok = FloorPart(v);
  Log("cinematic: %.*s = %d from the options panel%s", static_cast<int>(id.size()), id.data(), v, ok ? "" : ": its sites differ, not applied");
  if (!ok) LiveFailed();
}

}  // namespace

void InstallCinematic(const IniMap& ini) {
  if (!KeepUi(IniBool(ini, "cinematic.keep_ui", false))) Log("cinematic: keep_ui sites differ: the UI hides as in vanilla");
  if (!Zoom(IniBool(ini, "cinematic.no_zoom", false), IniBool(ini, "cinematic.fit_zoom", false)))
    Log("cinematic: zoom site differs: spells zoom as in vanilla");
  if (IniBool(ini, "cinematic.tint_end", false))
    Log("cinematic: tint_end %s", TintEnd(true) ? "installed" : "off, its site differs: a spell's screen tint can stay for good as in vanilla");
  if (!Flashes(IniBool(ini, "cinematic.soft_flash", false), IniInt(ini, "cinematic.flash_strength", 40)))
    Log("cinematic: flash sites differ: flashes stay solid");
  if (const int mode = IniInt(ini, "cinematic.floor_light", 0); mode == 1 || mode == 2)
    Log("cinematic: floor_light %d %s", mode, FloorPart(mode) ? "installed" : "off, its sites differ: missiles light the floor gray as in vanilla");
  for (const char* id : {"cinematic.keep_ui", "cinematic.no_zoom", "cinematic.fit_zoom", "cinematic.tint_end", "cinematic.soft_flash",
                         "cinematic.flash_strength", "cinematic.floor_light"})
    RegisterLive(id, &LiveCinematic);
  dev::AddLuaFunction("PSTF_Cinematic", &LuaState);
  Log("cinematic: keep_ui %d no_zoom %d soft_flash %d (strength %d%%)", g_keep_ui, g_no_zoom, g_soft, g_strength);
}

}  // namespace pstf::cinematic
