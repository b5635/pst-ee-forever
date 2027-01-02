// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/sprite_vvc.h"

#include <cctype>

#include "core/patch.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {
// CResRef is eight upper-case bytes, zero padded. The engine copies what it needs.
bool RefOf(const char* name, char ref[9]) {
  if (!name || !name[0]) return false;
  for (int i = 0; i < 9; ++i) ref[i] = '\0';
  for (int i = 0; i < 8 && name[i]; ++i) {
    ref[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[i])));
  }
  return true;
}
}  // namespace

bool AddSpriteVVC(int32_t id, const char* res) {
  static const bool ok = CheckAll({sym::kRvaAddVVC});
  char ref[9];
  const uint64_t sprite = LookupSprite(id);
  if (!ok || !sprite || !RefOf(res, ref)) return false;
  using Fn = void(__fastcall*)(uint64_t, const void*);
  reinterpret_cast<Fn>(Va(sym::kRvaAddVVC))(sprite, ref);
  return true;
}

bool RemoveSpriteVVC(int32_t id, const char* res) {
  static const bool ok = CheckAll({sym::kRvaRemoveVVC});
  char ref[9];
  const uint64_t sprite = LookupSprite(id);
  if (!ok || !sprite || !RefOf(res, ref)) return false;
  using Fn = void(__fastcall*)(uint64_t, const void*, uint8_t);
  reinterpret_cast<Fn>(Va(sym::kRvaRemoveVVC))(sprite, ref, 1);  // 1 = VVC resource
  return true;
}

}  // namespace pstf::engine
