// SPDX-License-Identifier: GPL-2.0-or-later
// How far a creature walks before it can do what it was told (cast, use an item, attack), and whether that is too far
// (pure, unit-tested). The range rules are the engine's; the caller brings the path and the line of sight.
//   spell   CGameSprite::CheckCastingRange (lin 4B5750, win 1403FFD80): round distance in search cells (16 x 12 px)
//           <= range + 2, 0xFFFF = no limit; then CGameArea::CheckLOS (SpellPST lin 4CDDC0, SpellPointPST)
//   item    CGameSprite::UseItem (lin 4D5180 L448-491, win 140436690 L194-206): round distance <= range + the half
//           personal spaces, and line of sight at a creature; 0xFFFF = no check at all
//   attack  CGameSprite::Attack (lin 4ED490 L290-353, win 1403FD990 L238-294): maneuvers.h ReachCells; melee counts
//           squares (the larger cell delta), a ranged weapon the round distance; then line of sight
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "modules/tbc/economy.h"
#include "modules/tbc/maneuvers.h"
#include "modules/tbc/tbc_rules.h"  // Pt

namespace pstf::tbc {

constexpr int kNoRangeLimit = 0xFFFF;

struct Reach {
  int cells = 0;
  bool limit = true;    // false: any distance
  bool squares = false; // melee: the larger of the two cell deltas, else the round distance
  bool sight = true;    // it needs a line of sight too
};

inline Reach SpellReach(int range) { return {range + 2, range != kNoRangeLimit, false, true}; }
// ps_b 0: at a point, a door or a container (only the user's own half space counts).
inline Reach ItemReach(int range, int ps_a, int ps_b) {
  const int half = ps_b > 0 ? ((ps_a - 1) >> 1) + ((ps_b - 1) >> 1) - 1 : (ps_a - 1) >> 1;
  return {range + static_cast<uint8_t>(half), range != kNoRangeLimit, false, ps_b > 0 && range != kNoRangeLimit};
}
// engaged: the engine's attack-round flag gives one more cell (RANGE_FUDGE).
inline Reach AttackReach(int range, bool ranged, int ps_a, int ps_b, bool engaged) {
  return {ReachCells(range, ps_a, ps_b) + (engaged ? kRangeFudge : 0), true, !ranged, true};
}

inline bool WithinReach(const Reach& r, Pt a, Pt b) {
  if (!r.limit) return true;
  if (r.squares) return InReach(a.x, a.y, b.x, b.y, r.cells);
  const int dx = a.x / 16 - b.x / 16, dy = a.y / 12 - b.y / 12;
  return dx * dx + dy * dy <= r.cells * r.cells;
}

struct Approach {
  std::vector<Pt> pts;   // after the start, the last one = where it stops; empty: it need not (or cannot) walk
  double feet = 0;       // to walk
  bool reached = false;  // from the end of pts (or the start) it can do it
};
// Along the walk `nodes` from `from`: the first spot (every 4 px) where `can` holds. Never: the whole walk, not reached.
template <class Can>
Approach WalkIntoReach(Pt from, const std::vector<Pt>& nodes, Can can) {
  Approach a;
  if (can(from)) {
    a.reached = true;
    return a;
  }
  Pt at = from;
  for (const Pt& n : nodes) {
    const double len = std::hypot(double(n.x - at.x), double(n.y - at.y));
    const int steps = std::max(1, static_cast<int>(len / 4.0));
    for (int i = 1; i <= steps; ++i) {
      const Pt p{at.x + (n.x - at.x) * i / steps, at.y + (n.y - at.y) * i / steps};
      if (!can(p)) continue;
      a.feet += FeetBetween(at.x, at.y, p.x, p.y);
      a.pts.push_back(p);
      a.reached = true;
      return a;
    }
    a.feet += FeetBetween(at.x, at.y, n.x, n.y);
    a.pts.push_back(n);
    at = n;
  }
  return a;
}

// Too far for this turn: it cannot get into reach at all, or not with the feet it has left. Half a foot to spare: the
// walk is measured a tick's step at a time (up to half a foot), and one that ends short would waste the feet.
inline bool TooFar(const Approach& a, double feet_left) {
  if (!a.reached) return true;
  return a.feet > 0 && a.feet + 0.5 > feet_left;
}

}  // namespace pstf::tbc
