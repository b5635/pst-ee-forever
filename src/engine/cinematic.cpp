// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/cinematic.h"

#include <intrin.h>

#include <cstring>

#include "core/log.h"
#include "core/patch.h"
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
int64_t HookRenderUi() {
  const bool frozen = SpellFrozen(), hidden = UiHidden();
  if (frozen && !g_was_frozen) {
    ++g_stats.freezes;
    Log("cinematic: spell freeze %llu: UI %s", static_cast<unsigned long long>(g_stats.freezes),
        hidden ? "hidden by the engine, drawn by us (input stays blocked)" : "not hidden");
  }
  g_was_frozen = frozen;
  if (!cinematic::ShowUi(true, frozen, hidden)) return g_ui_draw();
  ++g_stats.ui_frames;
  W<uint8_t>(sym::kVaUiHidden, 0);
  const int64_t r = g_ui_draw();
  W<uint8_t>(sym::kVaUiHidden, 1);
  return r;
}

using SetZoomFn = void(__fastcall*)(void* inf, float zoom, bool force);
SetZoomFn g_zoom_orig = nullptr;
void __fastcall HookSetZoom(void* inf, float zoom, bool force) {
  const uint64_t ret = reinterpret_cast<uint64_t>(_ReturnAddress());
  const bool spell = cinematic::FromSpellCode(ret, sym::kVaSpellCodeLo, sym::kVaSpellCodeHi);
  if (cinematic::SkipZoom(true, spell, zoom)) {
    if (g_stats.zoom_skipped++ % 120 == 0)
      Log("cinematic: spell zoom %.2f skipped (from %llX; %llu so far)", zoom, static_cast<unsigned long long>(ret),
          static_cast<unsigned long long>(g_stats.zoom_skipped));
    return;
  }
  if (spell) ++g_stats.zoom_passed;
  g_zoom_orig(inf, zoom, force);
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
  const uint64_t ret = reinterpret_cast<uint64_t>(_ReturnAddress());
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

bool InstallNoZoom() {
  if (g_zoom_orig) return true;
  const sym::Symbol* s = Find(sym::kRvaSetZoom);
  if (!s || !AllOk({sym::kRvaSetZoomFrozen})) return false;
  const uint64_t tramp = InlineHook(*s, sizeof sym::kSetZoomBytes, reinterpret_cast<void*>(&HookSetZoom));
  if (!tramp) return false;
  g_zoom_orig = reinterpret_cast<SetZoomFn>(tramp);
  Log("cinematic: no_zoom installed (CInfinity::SetZoom; spell code %llX..%llX)",
      static_cast<unsigned long long>(sym::kVaSpellCodeLo), static_cast<unsigned long long>(sym::kVaSpellCodeHi));
  return true;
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

const CinematicStats& Cinematic() { return g_stats; }

}  // namespace pstf::engine
