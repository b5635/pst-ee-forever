// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/own_text.h"

#include "core/patch.h"
#include "engine/sound.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

OwnTextFn g_text = nullptr;
TlkFetchFn g_fetch = nullptr;

// 0xFFFFFFFF = no text: the engine only empties the result (win 1404A0840, `a2 - 1 <= 0xFFFFFFFD`). The text is its first
// field (CString +0, CSound +8).
char __fastcall FetchDetour(void* tlk, uint32_t number, StrRes* out, int no_prefix) {
  const OwnText own = out ? g_text(number) : OwnText{};
  if (!own.text) return g_fetch(tlk, number, out, no_prefix);
  g_fetch(tlk, 0xFFFFFFFF, out, no_prefix);
  reinterpret_cast<void(__fastcall*)(void*, const char*)>(Va(sym::kRvaCStringAssign))(out, own.text);
  if (own.sound) SetTextSound(out, own.sound);
  return 1;
}

}  // namespace

bool InstallOwnText(OwnTextFn fn) {
  if (g_fetch || !fn) return false;
  const sym::Symbol *fetch = nullptr, *assign = nullptr;
  for (const auto& s : sym::kAll) {
    if (s.rva == sym::kRvaTlkFetch) fetch = &s;
    if (s.rva == sym::kRvaCStringAssign) assign = &s;
  }
  if (!fetch || !assign || !CheckSymbol(*assign)) return false;
  g_text = fn;
  g_fetch = reinterpret_cast<TlkFetchFn>(InlineHook(*fetch, sizeof(sym::kTlkFetchBytes), reinterpret_cast<void*>(&FetchDetour)));
  return g_fetch != nullptr;
}

}  // namespace pstf::engine
