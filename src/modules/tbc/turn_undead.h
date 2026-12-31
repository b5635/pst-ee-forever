// SPDX-License-Identifier: GPL-2.0-or-later
// Turn Undead, a maneuver of the priests made in the character maker (pure, unit-tested; the engine side is turn_undead.inl).
// The rules are 2nd Edition's, by the table Baldur's Gate prints in its manual: one d20 for the whole attempt against the number for
// the priest's level and each undead's level (T = turned and D = destroyed without a roll, D* = up to 2d4 more of them), 2d6 undead
// at most, the weakest first. The attempt is the turn's action, whatever comes of it; there is no other limit.
//   Turned     the engine's own panic (opcode 24) for kTurnedRounds rounds: it runs on its own turns.
//   Destroyed  the engine's own death (opcode 13), the priest being the killer.
//   Controlled an evil priest's instead of Destroyed: the engine's own control (opcode 241) for kControlSeconds, as its
//              CGameSprite::TryToTurn does it (lin 4F1750 / win 140435750: alignment 0x13, 0x23, 0x33). It fights for the party.
// Whom: undead foes in the fight (GENERAL.IDS 4) within kTurnFeet and in sight that are not running already.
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
constexpr double kTurnFeet = 30.0;
constexpr uint32_t kTurnedRounds = 6;     // as long as Horror (30 s)
constexpr uint32_t kControlSeconds = 60;  // TryToTurn's own: 12 rounds
constexpr int kTurnDice = 2, kTurnSides = 6, kTurnMoreDice = 2, kTurnMoreSides = 4;

// `made`: from the character maker. Fall-from-Grace is a priest too, but not one of ours.
constexpr bool MayTurnUndead(uint8_t cls, bool made) { return made && cls == kClassPriest; }

// The table's column by the priest's level (1 to 9, 10-11, 12-13, 14+), its row by the undead's level. The rows Zombie (1) and
// Ghast (5) have no level of their own in it.
constexpr int TurnColumn(int priest_level) {
  return priest_level < 1 ? 0 : priest_level <= 9 ? priest_level - 1 : priest_level <= 11 ? 9 : priest_level <= 13 ? 10 : 11;
}
constexpr int TurnRow(int undead_level) {
  return undead_level <= 1 ? 0 : undead_level == 2 ? 2 : undead_level <= 4 ? 3 : undead_level == 5 ? 4 : undead_level <= 11 ? undead_level : 11;
}
constexpr int kTurnNever = 99, kTurnSure = 0, kTurnDestroys = -1, kTurnDestroysMore = -2;
// The lowest d20 that turns it, or one of the four above. Each row of the table is the one before it, one column later.
constexpr int TurnNeeds(int priest_level, int undead_level) {
  constexpr int k[] = {20, 19, 16, 13, 10, 7, 4, kTurnSure, kTurnSure, kTurnDestroys, kTurnDestroys};
  const int i = TurnColumn(priest_level) - TurnRow(undead_level) + 4;
  return i < 0 ? kTurnNever : i > 10 ? kTurnDestroysMore : k[i];
}

// ALIGNMEN.IDS: the low half is 1 good, 2 neutral, 3 evil.
constexpr bool EvilAlignment(int alignment) { return alignment >= 0 && (alignment & 0xF) == 3; }

enum class TurnFate : uint8_t { Stands, Turned, Destroyed, Controlled };  // sent to the other PCs (NetMsg::TurnUndead)
struct UndeadSeen {
  int32_t id = -1;
  int level = 1;
  double feet = 0;
};
struct UndeadTurned {
  int32_t id = -1;
  int level = 1, needs = kTurnNever;
  TurnFate fate = TurnFate::Stands;
};
// Everybody in reach and what becomes of them, the weakest first, the nearer of two alike. `evil` = the priest is.
// `many` = the 2d6, `more` = the 2d4.
inline std::vector<UndeadTurned> TurnThem(int priest_level, std::vector<UndeadSeen> seen, int d20, int many, int more, bool evil = false) {
  std::stable_sort(seen.begin(), seen.end(), [](const UndeadSeen& a, const UndeadSeen& b) {
    return a.level != b.level ? a.level < b.level : a.feet < b.feet;
  });
  std::vector<UndeadTurned> out;
  for (const UndeadSeen& u : seen) {
    UndeadTurned t{u.id, u.level, TurnNeeds(priest_level, u.level), TurnFate::Stands};
    const bool works = t.needs <= 0 || (t.needs != kTurnNever && d20 >= t.needs);
    if (works) {
      int& left = t.needs == kTurnDestroysMore && more > 0 ? more : many;
      if (left > 0) --left, t.fate = t.needs >= 0 ? TurnFate::Turned : evil ? TurnFate::Controlled : TurnFate::Destroyed;
    }
    out.push_back(t);
  }
  return out;
}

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
inline void TurnUndeadFx(uint32_t seed, double ms, double x, double y, std::vector<Glow>* out) {
  using namespace block_detail;
  const double u = ms / kTurnFxMs;
  if (u <= 0 || u >= 1) return;
  const auto ring = [&](double at, double strength) {
    if (at <= 0 || at >= 1) return;
    const double feet = kTurnFeet * EaseOut(at), alpha = strength * (1 - at) * Clamp01(at / 0.05);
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
