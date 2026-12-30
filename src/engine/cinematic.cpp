// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/cinematic.h"

#include "platform/platform.h"

#include <cstring>

#include "core/log.h"
#include "core/patch.h"
#include "core/perf.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"
#include "modules/cinematic/cinematic_logic.h"

namespace pstf::engine {
namespace {

template <class T>
T R(uint64_t va) {
  return *reinterpret_cast<const volatile T*>(va);
}
template <class T>
void W(uint64_t va, T v) {
  *reinterpret_cast<volatile T*>(va) = v;
}

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}
bool AllOk(std::initializer_list<uint32_t> rvas) {
  for (uint32_t r : rvas) {
    const sym::Symbol* s = Find(r);
    if (!s || !CheckSymbol(*s)) return false;
  }
  return true;
}

CinematicStats g_stats;
bool g_was_frozen = false;

using UiDrawFn = int64_t (*)();
UiDrawFn g_ui_draw = nullptr;
bool g_keep_ui = true;  // [cinematic] keep_ui, once the hook is in
int64_t HookRenderUi() {
  const bool frozen = SpellFrozen(), hidden = UiHidden();
  if (frozen && !g_was_frozen) {
    ++g_stats.freezes;
    Log("cinematic: spell freeze %llu: UI %s", static_cast<unsigned long long>(g_stats.freezes),
        hidden ? "hidden by the engine, drawn by us (input stays blocked)" : "not hidden");
  }
  g_was_frozen = frozen;
  perf::Scope timed("(menus drawn)");
  if (!cinematic::ShowUi(g_keep_ui, frozen, hidden)) return g_ui_draw();
  ++g_stats.ui_frames;
  W<uint8_t>(sym::kVaUiHidden, 0);
  const int64_t r = g_ui_draw();
  W<uint8_t>(sym::kVaUiHidden, 1);
  return r;
}

using SetZoomFn = void(__fastcall*)(void* inf, float zoom, bool force);
SetZoomFn g_zoom_orig = nullptr;
bool g_no_zoom = false;
bool g_fit_zoom = true;  // no_zoom or fit_zoom: off = every zoom goes to the engine as it came
uint64_t g_before_inf = 0;
float g_before_zoom = 0;
uint64_t g_back_at = 0;  // the last step of our way back, 0 = not on it
uint64_t g_zoom_at = 0;  // the last zoom a spell asked for
void __fastcall HookSetZoom(void* inf, float zoom, bool force) {
  const uint64_t ret = reinterpret_cast<uint64_t>(PSTF_RETURN_ADDRESS());
  const bool spell = g_fit_zoom && cinematic::FromSpellCode(ret, sym::kVaSpellCodeLo, sym::kVaSpellCodeHi);
  const cinematic::PaintedScene* scene = spell ? cinematic::FindPaintedScene(ret, sym::kImageBase) : nullptr;
  if (cinematic::SkipZoom(g_no_zoom, spell, scene != nullptr, zoom)) {
    if (g_stats.zoom_skipped++ % 120 == 0)
      Log("cinematic: spell zoom %.2f skipped (from %llX; %llu so far)", zoom, static_cast<unsigned long long>(ret),
          static_cast<unsigned long long>(g_stats.zoom_skipped));
    return;
  }
  if (spell) {
    ++g_stats.zoom_passed;
    if (SpellFrozen() && !g_before_inf) {  // the first zoom of this spell: what to come back to
      g_before_inf = reinterpret_cast<uint64_t>(inf);
      g_before_zoom = R<float>(g_before_inf + sym::kOffInfZoom);
      Log("cinematic: %s zooms from %.2f to %.2f", scene ? scene->spell : "a spell", g_before_zoom, zoom);
    }
    g_zoom_at = plat::TickMs();
    zoom = cinematic::FitZoom(scene, zoom, R<float>(sym::kVaMaxZoomIn));
  }
  g_zoom_orig(inf, zoom, force);
}

using RestoreTintFn = uint64_t(__fastcall*)(uint64_t tint);
RestoreTintFn g_restore_tint = nullptr;
bool g_tint_end = true;  // [cinematic] tint_end, once the hook is in
uint64_t __fastcall HookRestoreTint(uint64_t tint) {
  const uint64_t r = g_restore_tint(tint);
  if (!g_tint_end) return r;
  const uint32_t now = R<uint32_t>(tint + sym::kOffTintNow), light = R<uint32_t>(tint + sym::kOffTintLight);
  bool freed = false;
  for (uint32_t c = 0; c < 3; ++c) {
    const uint64_t at = tint + sym::kOffTintStep + 4 * c;
    const int step = R<int32_t>(at), fixed = cinematic::TintStep(step, now >> 8 * c & 0xFF, light >> 8 * c & 0xFF);
    if (fixed == step) continue;
    W<int32_t>(at, fixed);
    freed = true;
  }
  if (freed && g_stats.tints_freed++ < 20)
    Log("cinematic: screen tint %06X could not fade back to %06X (a step of 0): given one", now & 0xFFFFFF, light & 0xFFFFFF);
  return r;
}

// The floor light under a missile: the outer hook finds whose it is, the inner one colours its tint.
using FloorLightFn = uint64_t(__fastcall*)(uint64_t inf, uint64_t rect, uint64_t at, uint64_t ref, uint64_t size, uint32_t intensity,
                                           uint32_t tint, uint32_t flags);
using SetTintFn = uint64_t(__fastcall*)(uint64_t image, uint32_t bgr);
FloorLightFn g_floor_orig = nullptr;
SetTintFn g_floor_set_tint = nullptr;
int g_floor_mode = 0;
const cinematic::FloorLight* g_floor = nullptr;

uint64_t __fastcall HookFloorLight(uint64_t inf, uint64_t rect, uint64_t at, uint64_t ref, uint64_t size, uint32_t intensity,
                                   uint32_t tint, uint32_t flags) {
  const uint64_t ret = reinterpret_cast<uint64_t>(PSTF_RETURN_ADDRESS());
  g_floor = nullptr;
  if (g_floor_mode && ret >= sym::kVaProjRenderLo && ret < sym::kVaProjRenderHi) {
    const uint64_t cell = R<uint64_t>(size - sym::kOffProjSpotSize + sym::kOffProjCell);
    if (PlausiblePtr(cell)) {
      char bam[9] = {};
      for (int i = 0; i < 8; ++i) bam[i] = R<char>(cell + sym::kOffCellResRef + i);
      g_floor = cinematic::FindFloorLight(bam);
      static char last[9] = "";
      if (strncmp(last, bam, 8) != 0) {
        memcpy(last, bam, 9);
        Log("cinematic: floor light of %s: intensity %u, %s", bam, intensity & 0xFF, !g_floor ? "gray (not in the table)" : g_floor_mode == 2 ? "left out" : "in the missile's colour");
      }
    }
  }
  if (g_floor && g_floor_mode == 2) {  // no intensity: the engine skips the spot and goes on to the missile
    g_floor = nullptr;
    ++g_stats.floor_hidden;
    return g_floor_orig(inf, rect, at, ref, size, 0, tint, flags);
  }
  const uint64_t r = g_floor_orig(inf, rect, at, ref, size, intensity, tint, flags);
  g_floor = nullptr;
  return r;
}

uint64_t __fastcall HookFloorTint(uint64_t image, uint32_t bgr) {
  ++g_stats.floor_lights;
  if (g_floor) {
    bgr = cinematic::TintFloorLight(bgr, g_floor);
    ++g_stats.floor_tinted;
    g_stats.floor_color = bgr;
  }
  return g_floor_set_tint(image, bgr);
}

uint64_t g_flash_area = 0;
int16_t g_flash_left = 0;

}  // namespace

bool SpellFrozen() {
  const uint64_t pst = R<uint64_t>(sym::kVaPlanescape);
  return pst && R<int32_t>(pst + sym::kOffPstFrozen) != 0;
}

bool UiHidden() { return R<uint8_t>(sym::kVaUiHidden) != 0; }

void SetKeepUi(bool on) { g_keep_ui = on; }

bool InstallKeepUi() {
  if (g_ui_draw) return true;
  if (!AllOk({sym::kRvaUiDrawHidden, sym::kRvaUiHiddenStore, sym::kRvaFreezeHideCall, sym::kRvaSetZoomFrozen}))
    return false;
  const sym::Symbol* s = Find(sym::kRvaRenderUiJmp);
  if (!s) return false;
  const uint64_t t = RedirectJump(*s, reinterpret_cast<void*>(&HookRenderUi));
  if (t != sym::kVaUiDrawMenu) {
    Log("cinematic: RenderUI jump not redirected (target %llX)", static_cast<unsigned long long>(t));
    return false;
  }
  g_ui_draw = reinterpret_cast<UiDrawFn>(t);
  Log("cinematic: keep_ui installed (CBaldurEngine::RenderUI)");
  return true;
}

bool InstallZoom(bool no_zoom) {
  g_no_zoom = no_zoom;
  if (g_zoom_orig) return true;
  const sym::Symbol* s = Find(sym::kRvaSetZoom);
  if (!s || !AllOk({sym::kRvaSetZoomFrozen})) return false;
  const uint64_t tramp = InlineHook(*s, sizeof sym::kSetZoomBytes, reinterpret_cast<void*>(&HookSetZoom));
  if (!tramp) return false;
  g_zoom_orig = reinterpret_cast<SetZoomFn>(tramp);
  Log("cinematic: zoom hook installed (CInfinity::SetZoom; spell code %llX..%llX)",
      static_cast<unsigned long long>(sym::kVaSpellCodeLo), static_cast<unsigned long long>(sym::kVaSpellCodeHi));
  return true;
}

void SetZoomRules(bool no_zoom, bool fit) { g_no_zoom = no_zoom, g_fit_zoom = fit; }

void SetTintEnd(bool on) { g_tint_end = on; }

bool InstallTintEnd() {
  if (g_restore_tint) return true;
  const sym::Symbol* s = Find(sym::kRvaRestoreTint);
  if (s) g_restore_tint = reinterpret_cast<RestoreTintFn>(InlineHook(*s, sym::kRestoreTintCopy, reinterpret_cast<void*>(&HookRestoreTint)));
  return g_restore_tint != nullptr;
}

namespace {
uint64_t VisibleInfinity() {
  const uint64_t g = GameObject();
  if (!g) return 0;
  const uint64_t a = R<uint64_t>(g + sym::kOffGameAreas + 8ull * R<uint8_t>(g + sym::kOffGameVisibleIdx));
  return PlausiblePtr(a) ? a + sym::kOffAreaInfinity : 0;
}
}  // namespace

void StepZoomBack() {
  // Mechanus Cannon lets the world go on and zooms out after that: wait until the spell asks for no more zooms.
  if (!g_before_inf || SpellFrozen() || plat::TickMs() - g_zoom_at < 400) return;
  const uint64_t inf = g_before_inf, t = plat::TickMs();
  const float now = R<float>(inf + sym::kOffInfZoom);
  if (inf != VisibleInfinity()) {  // another area: its zoom is its own
    g_before_inf = g_back_at = 0;
    return;
  }
  if (now == g_before_zoom) {
    Log("cinematic: spell over, zoom %.2f as before%s", now, g_back_at ? " again" : "");
    g_before_inf = g_back_at = 0;
    return;
  }
  if (!g_back_at) {  // Mechanus Cannon stops on its way back
    ++g_stats.zoom_back;
    Log("cinematic: spell over, zoom %.2f: going back to %.2f", now, g_before_zoom);
    g_back_at = t;
    return;
  }
  g_zoom_orig(reinterpret_cast<void*>(inf), cinematic::ZoomBackStep(now, g_before_zoom, float(t - g_back_at) / 1000.0f), true);
  g_back_at = t;
}

float ZoomProbe(float set) {
  const uint64_t inf = VisibleInfinity();
  if (!inf) return 0;
  if (set > 0 && g_zoom_orig) g_zoom_orig(reinterpret_cast<void*>(inf), set, false);
  return R<float>(inf + sym::kOffInfZoom);
}

bool InstallFloorLight(int mode) {
  g_floor_mode = mode;
  if (g_floor_orig) return true;
  if (!AllOk({sym::kRvaFloorLight, sym::kRvaFloorLightTint})) return false;
  g_floor_set_tint =
      reinterpret_cast<SetTintFn>(RedirectCall(*Find(sym::kRvaFloorLightTint), reinterpret_cast<void*>(&HookFloorTint)));
  if (!g_floor_set_tint) return false;
  g_floor_orig = reinterpret_cast<FloorLightFn>(
      InlineHook(*Find(sym::kRvaFloorLight), sym::kFloorLightCopy, reinterpret_cast<void*>(&HookFloorLight)));
  return g_floor_orig != nullptr;
}

void SetFloorLight(int mode) { g_floor_mode = mode; }

uint32_t FloorLightTint() { return cinematic::TintFloorLight(0xFFFFFF, g_floor); }

bool GlFlashSitesOk() { return AllOk({sym::kRvaAreaFlashRead}); }

bool TakeAreaFlash(uint64_t area, uint32_t* bgr) {
  g_flash_area = 0;
  if (!area) return false;
  const int16_t count = R<int16_t>(area + sym::kOffAreaFlashCount);
  const int16_t fade = R<int16_t>(area + sym::kOffAreaFlashFade);
  if (!cinematic::FlashDraws(count, fade)) return false;
  *bgr = R<uint32_t>(area + sym::kOffAreaFlashColor) & 0xFFFFFF;
  g_flash_area = area;
  g_flash_left = cinematic::FlashAfter(count);
  W<int16_t>(area + sym::kOffAreaFlashCount, 0);  // the engine draws the world this frame
  ++g_stats.flashes;
  g_stats.last_flash = *bgr;
  return true;
}

void RestoreAreaFlash() {
  if (!g_flash_area) return;
  W<int16_t>(g_flash_area + sym::kOffAreaFlashCount, g_flash_left);
  g_flash_area = 0;
}

bool WhiteOutSitesOk() {
  return AllOk({sym::kRvaFlushBrightness, sym::kRvaFlushGamma, sym::kRvaOptGammaRead, sym::kRvaOptBrightRead});
}

namespace {
uint64_t g_white_vid = 0;
uint8_t g_white_b = 0;
float g_white_g = 1;
}  // namespace

float TakeWhiteOut() {
  EndWhiteOut();
  const uint64_t chitin = R<uint64_t>(sym::kVaBaldurChitin), game = GameObject();
  const uint64_t vid = chitin ? R<uint64_t>(chitin + sym::kOffChitinVidMode) : 0;
  if (!PlausiblePtr(vid) || !game) return 0;
  const uint8_t b = R<uint8_t>(vid + sym::kOffVidBrightness), own = R<uint8_t>(game + sym::kOffGameOptBrightness);
  const float g = R<float>(vid + sym::kOffVidGamma), own_g = float(R<int32_t>(game + sym::kOffGameOptGamma)) / 100.0f;
  const float white = own_g > 0 ? cinematic::WhiteOut(b, g, own, own_g) : 0.0f;
  if (white < 0.004f) return 0;
  g_white_vid = vid;
  g_white_b = b;
  g_white_g = g;
  W<uint8_t>(vid + sym::kOffVidBrightness, own);
  W<float>(vid + sym::kOffVidGamma, own_g);
  if (g_stats.white_frames++ % 120 == 0)
    Log("cinematic: white-out: brightness %u (own %u), gamma %.2f (own %.2f): %.0f%% white drawn over the world instead", b, own, g, own_g, white * 100);
  return white;
}

void EndWhiteOut() {
  if (!g_white_vid) return;
  W<uint8_t>(g_white_vid + sym::kOffVidBrightness, g_white_b);
  W<float>(g_white_vid + sym::kOffVidGamma, g_white_g);
  g_white_vid = 0;
}

const CinematicStats& Cinematic() { return g_stats; }

}  // namespace pstf::engine
