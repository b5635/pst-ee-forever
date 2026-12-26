// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/ui_point.h"

#include "core/log.h"
#include "core/patch.h"
#include "engine/lua.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

using OverMenuFn = char(__fastcall*)(uint64_t point);
OverMenuFn g_over = nullptr;

// The plain answer first; only when the mouse is on something is it asked again with our see-through items off.
char __fastcall HookOverMenu(uint64_t point) {
  const char r = g_over(point);
  if (!r || !LuaApiAvailable()) return r;
  LuaDoString("pstfThru = true");
  const char again = g_over(point);
  LuaDoString("pstfThru = nil");
  return again;
}

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

// nameToItem[name] of the engine's Lua state: the menu item with that name.
uint8_t* FindItem(const char* name) {
#ifdef PSTF_LINUX_GAME  // the same five Lua calls the Windows function makes
  auto* L = *reinterpret_cast<LuaState* const volatile*>(sym::kVaGLua);
  reinterpret_cast<void (*)(LuaState*, const char*)>(Va(sym::kRvaUiFindItem))(L, "nameToItem");
  LuaPushString(L, name);
  reinterpret_cast<void (*)(LuaState*, int)>(Va(sym::kRvaLuaGetTable))(L, -2);
  auto* item = reinterpret_cast<uint8_t* (*)(LuaState*, int)>(Va(sym::kRvaLuaToUserdata))(L, -1);
  reinterpret_cast<void (*)(LuaState*, int)>(Va(sym::kRvaLuaSetTop))(L, -3);
  return item;
#else
  return reinterpret_cast<uint8_t*(__fastcall*)(const char*)>(Va(sym::kRvaUiFindItem))(name);
#endif
}

}  // namespace

bool InstallClickThrough() {
  if (g_over) return true;
  const sym::Symbol* s = Find(sym::kRvaOverMenu);
  if (s) g_over = reinterpret_cast<OverMenuFn>(InlineHook(*s, sym::kOverMenuCopy, reinterpret_cast<void*>(&HookOverMenu)));
  return g_over != nullptr;
}

bool PointOverUi(int x, int y, bool* plain) {
  static const bool ok = g_over || (Find(sym::kRvaOverMenu) && CheckSymbol(*Find(sym::kRvaOverMenu)));
  if (plain) *plain = false;
  if (!ok) return false;
  const uint64_t pt = static_cast<uint32_t>(x) | static_cast<uint64_t>(static_cast<uint32_t>(y)) << 32;
  const OverMenuFn fn = g_over ? g_over : reinterpret_cast<OverMenuFn>(Va(sym::kRvaOverMenu));
  if (plain) *plain = fn(pt) != 0;
  return (g_over ? HookOverMenu(pt) : fn(pt)) != 0;
}

bool CursorOverUi(bool* plain) {
  static const bool mouse = Find(sym::kRvaChitinMouse) && CheckSymbol(*Find(sym::kRvaChitinMouse));
  if (plain) *plain = false;
  const uint64_t chitin = mouse ? *reinterpret_cast<const uint64_t*>(sym::kVaBaldurChitin) : 0;
  if (!chitin) return false;
  const int32_t* pt = reinterpret_cast<const int32_t*>(chitin + sym::kOffChitinMouse);
  return PointOverUi(pt[0], pt[1], plain);
}

bool MoveUiItemAvailable() {
  static const bool ok = LuaApiAvailable() && Find(sym::kRvaUiFindItem) && CheckSymbol(*Find(sym::kRvaUiFindItem));
  return ok;
}

bool MoveUiItem(const char* name, int x, int y, int w, int h) {
  if (!MoveUiItemAvailable()) return false;
  uint8_t* item = FindItem(name);
  if (!item) return false;
  auto at = [item](uint32_t off) -> int32_t& { return *reinterpret_cast<int32_t*>(item + off); };
  const int dx = x - at(sym::kOffUiItemX), dy = y - at(sym::kOffUiItemY);
  at(sym::kOffUiItemX) = x;
  at(sym::kOffUiItemY) = y;
  at(sym::kOffUiItemW) = w;
  at(sym::kOffUiItemH) = h;
  int32_t* pts = *reinterpret_cast<int32_t**>(item + sym::kOffUiItemPoints);
  const int n = pts ? at(sym::kOffUiItemPointCount) : 0;
  for (int i = 0; i < n; ++i) pts[2 * i] += dx, pts[2 * i + 1] += dy;
  return true;
}

}  // namespace pstf::engine
