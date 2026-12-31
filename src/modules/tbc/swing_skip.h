// SPDX-License-Identifier: GPL-2.0-or-later
// Attacks without the wait ([tbc] quick_attacks). The engine times a swing by a table: ticks into the attack round across,
// weapon speed (with a random part) down, a code in each cell. In real time that is what a slow weapon costs. In a
// fight by turns the initiative said who goes first, so the ticks before a swing are only waiting, and a slow swing could
// come after the round's ticks and be lost. The round's position moves on to the next swing's first cell; the wind-up, the
// hit and the number of attacks stay the engine's. Pure: unit test_swing_skip.cpp.
#pragma once

namespace pstf::tbc {

// Codes of the tables RNDBASE1..5.BMP (CGameSprite::Swing, lin 4EAC10 L471): 10..14 attack 1..5 begins, and only this cell
// arms the hit (a swing entered later plays and never rolls); 7 winds up, 9 hits, 8 follows through, 0 stands, 6 a cosmetic
// swing that never hits, 15 the round is over.
inline bool StartsSwing(int code) { return code >= 10 && code <= 14; }
// The position stands inside a swing: its first cell is behind it. With no attack animation showing that swing was cut off (a turn
// ended in it) and would play on without its hit.
inline bool MidSwing(int code, int next) { return !StartsSwing(code) && (next == 7 || next == 9); }

constexpr int kSwingUnseen = -100;  // the position at the turn's start, not looked at yet
// Is the attack animation that shows now a swing of this turn? Else it is what is left of one its last turn ended in: it plays
// out without a hit, and an armed swing (Trip, the weapon actions) must not take it for its own. `from` = where the round stood as
// the turn began: a swing's first cell must have come since then.
template <class CodeFn>
bool SwingBegan(int from, int pos, CodeFn code) {
  for (int p = pos < from ? 0 : from + 1; p <= pos; ++p)
    if (p >= 0 && StartsSwing(code(p))) return true;
  return false;
}

constexpr int kNewAttackRound = -2;  // the engine's own mark: CGameSprite::Attack starts a new round, speed rolled again

// For a creature that shows no attack animation. `pos` = ticks into the round now; the engine adds 1, then reads that cell. Returns the position to write: `pos` = leave it.
// `code(p)` = the table's cell for the creature's attacks and speed, `length` = ticks in a round.
template <class CodeFn>
int SkipToSwing(int pos, int length, CodeFn code) {
  if (pos < 0 || pos >= length) return pos;
  if (StartsSwing(code(pos)) || (pos + 1 < length && StartsSwing(code(pos + 1)))) return pos;  // just begun, or next
  for (int p = pos + 2; p < length; ++p)
    if (StartsSwing(code(p))) return p - 1;
  for (int p = 0; p <= pos && p < length; ++p)
    if (StartsSwing(code(p))) return kNewAttackRound;  // this round's swings are behind it
  return pos;  // no swing in the whole table row (no attacks): never a new round every tick
}

}  // namespace pstf::tbc
