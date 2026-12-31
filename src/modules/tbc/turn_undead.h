// SPDX-License-Identifier: GPL-2.0-or-later
// Turn Undead, a maneuver of the priests made in the character maker (pure, unit-tested; the engine side is turn_undead.inl).
// The engine does the turning: CGameSprite::TryToTurn (lin 4F1750 / win 140435750), once per undead foe in reach, as its own Turn
// Undead mode does every round. Here it is one attempt and takes the turn's action. Its rule, a roll r of 0 to 3 for each one:
//   priest's level >= undead's level + r + 5   destroyed (opcode 13); an evil priest controls it for 60 s (opcode 241)
//   priest's level >= undead's level + r       turned: it runs for one round per priest level
//   else, or immune                            nothing
// Whom: undead foes in the fight (GENERAL.IDS 4) in sight within half the priest's visual range (CGameSprite::CheckModal, lin 4F2620).
// FateOf says what TryToTurn does with the roll it made: a turned one's flight is an action in ticks of its own AI, which stands
// still outside its turns, so we give it the engine's panic for that many of its rounds instead.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "modules/tbc/block_fx.h"  // Glow
#include "modules/tbc/economy.h"
#include "modules/tbc/maneuvers.h"

namespace pstf::tbc {

constexpr uint8_t kClassPriest = 3;       // CLASS.IDS CLERIC
constexpr int kTurnGeneralUndead = 4;     // GENERAL.IDS
constexpr uint32_t kStatePanicBit = 0x4;  // STATE.IDS

// `made`: from the character maker. Fall-from-Grace is a priest too, but not one of ours.
constexpr bool MayTurnUndead(uint8_t cls, bool made) { return made && cls == kClassPriest; }

// ALIGNMEN.IDS: the low half is 1 good, 2 neutral, 3 evil.
constexpr bool EvilAlignment(int alignment) { return alignment >= 0 && (alignment & 0xF) == 3; }

enum class TurnFate : uint8_t { Stands, Turned, Destroyed, Controlled };  // sent to the other PCs (NetMsg::TurnUndead)
constexpr TurnFate FateOf(int priest_level, int undead_level, int r, bool evil) {
  return priest_level >= undead_level + r + 5 ? (evil ? TurnFate::Controlled : TurnFate::Destroyed)
         : priest_level >= undead_level + r   ? TurnFate::Turned
                                              : TurnFate::Stands;
}
constexpr int TurnRollOf(int rand) { return (rand & 0x7FFF) >> 13; }  // TryToTurn's r from what rand() gave it
constexpr bool CanBeTurned(int priest_level, int undead_level) { return priest_level >= undead_level; }  // with the best r

// NetMsg::TurnUndead's byte: what became of it and for how many rounds.
constexpr uint32_t PackTurn(TurnFate f, int rounds) { return static_cast<uint32_t>(f) | static_cast<uint32_t>(std::clamp(rounds, 1, 63)) << 2; }
constexpr TurnFate FateIn(uint32_t arg) { return static_cast<TurnFate>(arg & 3); }
constexpr int RoundsIn(uint32_t arg) { return std::clamp(static_cast<int>(arg >> 2 & 63), 1, 63); }

// The turn's action goes, as for Block; nobody in reach = no attempt, and the action stays.
inline bool CanTurnUndead(const Economy& e, const Stance& s, bool may, int in_reach) {
  return may && ActionFree(e) && !s.prone && in_reach > 0;
}
inline bool ApplyTurnUndead(Economy* e, Stance* s, bool may, int in_reach) {
  if (!CanTurnUndead(*e, *s, may, in_reach)) return false;
  s->Disarm();  // Trip or a weapon action
  e->action_used = true;
  e->act_action = kTurnUndeadAction;
  e->since_act = 0;
  return true;
}

// --- its look: a ring of pale gold light that runs out over the floor from the priest's feet to the edge of the reach, with a
// second, fainter one behind it, and short rays rising round the priest. x,y = the feet, area px.
constexpr double kTurnFxMs = 1300.0;
constexpr uint32_t kTurnGold = 0x9CDCFF;   // R 255 G 220 B 156
constexpr uint32_t kTurnAmber = 0x4CA6EC;  // R 236 G 166 B 76
inline void TurnUndeadFx(uint32_t seed, double ms, double x, double y, double reach_feet, std::vector<Glow>* out) {
  using namespace block_detail;
  const double u = ms / kTurnFxMs;
  if (u <= 0 || u >= 1) return;
  const auto ring = [&](double at, double strength) {
    if (at <= 0 || at >= 1) return;
    const double feet = reach_feet * EaseOut(at), alpha = strength * (1 - at) * Clamp01(at / 0.05);
    constexpr int kSides = 48;
    for (int i = 0; i < kSides; ++i) {
      const double a = 2 * kPi * i / kSides, b = 2 * kPi * (i + 1) / kSides;
      const double x1 = x + feet * kPxPerFootX * std::cos(a), y1 = y + feet * kPxPerFootY * std::sin(a);
      const double x2 = x + feet * kPxPerFootX * std::cos(b), y2 = y + feet * kPxPerFootY * std::sin(b);
      AddJoined(out, x1, y1, x2, y2, kTurnAmber, 0.45 * alpha, 7.0);
      AddJoined(out, x1, y1, x2, y2, kTurnGold, 0.85 * alpha, 1.6);
    }
  };
  ring(u / 0.85, 1.0);
  ring((u - 0.15) / 0.85, 0.5);
  for (int i = 0; i < 10; ++i) {
    const double at = Clamp01((u - 0.25 * Hash01(seed, i, 1)) / 0.6);
    if (at <= 0 || at >= 1) continue;
    const double a = 2 * kPi * (i + 0.5 * Hash01(seed, i, 2)) / 10;
    const double rx = x + 26 * std::cos(a), ry = y + 13 * std::sin(a) - 50 * at;
    const double len = 18 + 16 * Hash01(seed, i, 3), alpha = std::sin(kPi * at);
    Add(out, rx, ry, rx, ry - len, kTurnAmber, 0.4 * alpha, 3.0);
    Add(out, rx, ry, rx, ry - len, kTurnGold, 0.8 * alpha, 0.9);
  }
}

}  // namespace pstf::tbc
