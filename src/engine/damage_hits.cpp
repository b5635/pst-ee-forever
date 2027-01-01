// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/damage_hits.h"

#include <cstring>

#include "core/patch.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {
template <class T>
T R(uint64_t va) {
  return *reinterpret_cast<const volatile T*>(va);
}

bool RowOk(int row) { return row >= 0 && row < kDamageRows; }

uint64_t Array(int which, int row) {
  const uint64_t chitin = R<uint64_t>(sym::kVaBaldurChitin);
  const uint64_t game = chitin ? R<uint64_t>(chitin + sym::kOffChitinGame) : 0;
  if (!PlausiblePtr(game)) return 0;
  const uint32_t off = (which == 1 ? sym::kOffGameDamageAnim1 : sym::kOffGameDamageAnim2) + uint32_t(row * 8);
  return game + off;
}

void Put(uint64_t at, const char* name) {
  char buf[8] = {};
  if (name)
    for (int i = 0; i < 8 && name[i] != '\0'; ++i) buf[i] = name[i];
  std::memcpy(reinterpret_cast<void*>(at), buf, sizeof buf);
}

void Get(uint64_t at, char out[9]) {
  const char* p = reinterpret_cast<const char*>(at);
  for (int i = 0; i < 8; ++i) out[i] = p[i] ? p[i] : '\0';
  out[8] = '\0';
}
}  // namespace

bool DamageHitArtAvailable() {
  static const bool ok = CheckAll({sym::kRvaStartSpriteEffect});
  return ok;
}

bool ReadDamageAnimations(int row, char first[9], char second[9]) {
  if (!RowOk(row) || !first || !second) return false;
  const uint64_t a1 = Array(1, row), a2 = Array(2, row);
  if (!a1 || !a2) return false;
  Get(a1, first);
  Get(a2, second);
  return true;
}

bool WriteDamageAnimations(int row, const char* first, const char* second) {
  if (!RowOk(row) || !first) return false;
  const uint64_t a1 = Array(1, row), a2 = Array(2, row);
  if (!a1 || !a2) return false;
  Put(a1, first);
  Put(a2, second ? second : "");
  return true;
}

bool PlayDamageHitEffect(int32_t id, uint8_t effect, uint8_t intensity, uint8_t duration) {
  if (!DamageHitArtAvailable()) return false;
  const uint64_t sprite = LookupSprite(id);
  if (!sprite) return false;
  using Fn = uint64_t(__fastcall*)(uint64_t, uint8_t, uint8_t, uint8_t);
  reinterpret_cast<Fn>(Va(sym::kRvaStartSpriteEffect))(sprite, effect, intensity, duration);
  return true;
}

}  // namespace pstf::engine
