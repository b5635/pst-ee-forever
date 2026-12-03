// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Which of CGameEffect::CheckSave's roll arguments a save bit reads (pure; unit-tested in test_save_banner.cpp).
// CheckSave(effect, sprite, u8& death, u8& wands, u8& poly, u8& breath, u8& spell, u8& resist): the six references
// are the sprite's roll bytes +0x49A0.. in that order. Evidence (lin 1FBED0 / win 1401EC460):
//   save bit 0x04 (death) tests a3 against m_nSaveVSDeath, stats +0x14   lin L318, win L250-265
//   save bit 0x08 (wands) tests a4 against stats +0x16                   lin L341, win L280-294
//   save bit 0x10 (poly)  tests a5 against stats +0x18                   lin L361, win L301-316
//   save bit 0x02 (breath) a6, save bit 0x01 (spell) a7, magic resistance a8
// A save that is made leaves 0x80 on its own byte and clears it on the other four.
#include <cstdint>

namespace pstf::engine {

constexpr int kSaveRolls = 5;                                    // save bits 0 spell, 1 breath, 2 death, 3 wands, 4 polymorph
constexpr int kSaveRollArg[kSaveRolls] = {4, 3, 0, 1, 2};        // index into {death, wands, poly, breath, spell}

struct SaveRollRead {
  int bit = -1;  // which save (-1: the effect asks for none)
  int arg = -1;  // CheckSave argument it read, counted as the engine does (3 = death .. 7 = spell)
  int roll = 0;  // the d20
};

// `before` / `after`: the five bytes in argument order around one CheckSave call; `flags`: effect save bits 0..4.
// The byte that got its 0x80 mark is the save that was made; with none, the lowest bit asked for names the failure.
inline SaveRollRead ReadSaveRoll(uint32_t flags, const uint8_t before[kSaveRolls], const uint8_t after[kSaveRolls]) {
  SaveRollRead r;
  for (int i = 0; i < kSaveRolls && r.bit < 0; ++i) {
    const int a = kSaveRollArg[i];
    if ((after[a] & 0x80) && !(before[a] & 0x80)) r.bit = i;
  }
  for (int i = 0; i < kSaveRolls && r.bit < 0; ++i)
    if (flags & (1u << i)) r.bit = i;
  if (r.bit < 0) return r;
  r.arg = kSaveRollArg[r.bit] + 3;
  r.roll = after[kSaveRollArg[r.bit]] & 0x7F;
  return r;
}

}  // namespace pstf::engine
