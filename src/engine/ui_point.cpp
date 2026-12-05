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

}  // namespace pstf::engine
