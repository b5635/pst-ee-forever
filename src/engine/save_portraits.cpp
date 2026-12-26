// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/save_portraits.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "engine/lua.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

constexpr int kExtra = 3;  // portraits 6 to 8

struct Bitmap {
  alignas(16) uint8_t raw[sym::kSizeResBitmap] = {};
};

using BuildFn = void*(__fastcall*)(void* game, const char** name, const char** dir, char import);
using PushFn = void(__fastcall*)(void* game, void* slot, int index);
using CtorFn = void*(__fastcall*)(void* bitmap);
using LoadFn = int(__fastcall*)(void* res, const char* path, int id, char use_default);
using PushPtrFn = void(__fastcall*)(LuaState*, const void*);
using SetFieldFn = void(__fastcall*)(LuaState*, int, const char*);

BuildFn g_build = nullptr;
PushFn g_push = nullptr;
std::string g_dir;  // folder of the slot built last: the engine builds one and pushes it right away
// kExtra per row. Building a list replaces the Lua table of the one before it, so a row's bitmaps are loaded again in
// place (the loader frees the old file first) and their addresses never change while a list is on screen.
std::vector<std::unique_ptr<Bitmap>> g_bitmaps;

const sym::Symbol* Checked(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return CheckSymbol(s) ? &s : nullptr;
  return nullptr;
}

void* __fastcall BuildSlot(void* game, const char** name, const char** dir, char import) {
  g_dir = dir && *dir ? *dir : "";  // before the call: it destroys its string arguments
  return g_build(game, name, dir, import);
}

void __fastcall PushSlot(void* game, void* slot, int index) {
  g_push(game, slot, index);  // leaves the row's table on top of the Lua stack
  LuaState* L = *reinterpret_cast<LuaState* const volatile*>(sym::kVaGLua);
  if (!L || index < 0 || g_dir.empty()) return;
  static const char* kName[kExtra] = {"portrait6", "portrait7", "portrait8"};
  static const char* kHas[kExtra] = {"hasPortrait6", "hasPortrait7", "hasPortrait8"};
  static const char* kFile[kExtra] = {"/PORTRT6.BMP", "/PORTRT7.BMP", "/PORTRT8.BMP"};
  const auto ctor = reinterpret_cast<CtorFn>(Va(sym::kRvaResBitmapCtor));
  const auto load = reinterpret_cast<LoadFn>(Va(sym::kRvaServiceFromNamedFile));
  const auto push_ptr = reinterpret_cast<PushPtrFn>(Va(sym::kRvaLuaPushLightUserdata));
  const auto set_field = reinterpret_cast<SetFieldFn>(Va(sym::kRvaLuaSetField));
  while (g_bitmaps.size() < (static_cast<size_t>(index) + 1) * kExtra) {
    g_bitmaps.push_back(std::make_unique<Bitmap>());
    ctor(g_bitmaps.back()->raw);
  }
  int shown = 0;
  for (int k = 0; k < kExtra; ++k) {
    uint8_t* b = g_bitmaps[static_cast<size_t>(index) * kExtra + k]->raw;
    const bool has = load(b, (g_dir + kFile[k]).c_str(), -1, 0) != 0;
    push_ptr(L, b);
    set_field(L, -2, kName[k]);
    LuaPushNumber(L, has ? 1 : 0);
    set_field(L, -2, kHas[k]);
    shown += has;
  }
  if (shown) Log("party: save list row %d: %d portraits past the sixth (%s)", index, shown, g_dir.c_str());
}

}  // namespace

bool InstallSavePortraits() {
  if (g_push) return true;
  const sym::Symbol* build[] = {Checked(sym::kRvaLoadBuildSlotCall), Checked(sym::kRvaSaveBuildSlotCall),
#ifdef PSTF_LINUX_GAME  // the load screen's loop is there twice
                                Checked(sym::kRvaLoadBuildSlotCall2)
#endif
  };
  const sym::Symbol* push[] = {Checked(sym::kRvaLoadPushSlotCall), Checked(sym::kRvaSavePushSlotCall),
#ifdef PSTF_LINUX_GAME
                               Checked(sym::kRvaLoadPushSlotCall2)
#endif
  };
  for (const auto* s : build)
    if (!s) return false;
  for (const auto* s : push)
    if (!s) return false;
  if (!Checked(sym::kRvaResBitmapCtor) || !Checked(sym::kRvaServiceFromNamedFile) ||
      !Checked(sym::kRvaLuaPushLightUserdata) || !Checked(sym::kRvaLuaSetField) || !LuaApiAvailable())
    return false;
  for (const auto* s : build) g_build = reinterpret_cast<BuildFn>(RedirectCall(*s, reinterpret_cast<void*>(&BuildSlot)));
  for (const auto* s : push) g_push = reinterpret_cast<PushFn>(RedirectCall(*s, reinterpret_cast<void*>(&PushSlot)));
  return g_build && g_push;
}

}  // namespace pstf::engine
