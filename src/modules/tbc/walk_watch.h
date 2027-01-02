// SPDX-License-Identifier: GPL-2.0-or-later
// Turn-based combat: a walker that has a path but does not get anywhere (pure, unit-tested).
// The engine's blocked step (CGameSprite::AIUpdateWalk lin 51FFA0 L811..L947): when the next cell is held by a
// creature it cannot push aside (CGameSprite::ClearBumpPath fails), the walker goes back to its last point and asks
// the path search again from there. In real time the creature in the way moves on; in a turn everyone else stands
// still, so the same path comes back and the walker steps forward and back on the spot ("wiggles") until its
// movement is spent. Measured (save 000000200, 8 members on one foe): the next step's search-map byte is 0x10/0x20
// (one or two standing, unpushable footprints: the 0x70 bits), the walker's terrain[8] is 255 (it may not enter them),
// yet its engine path runs on through them.
// The way out: a path round the creatures as they stand (path_preview.h FindCellPath on the live map, where those
// cells are walls), walked leg by leg with the engine's own MoveToPoint (each leg a straight, free line, so the
// engine's search has nothing to cut through); when the spot cannot be reached, the reachable cell nearest to it.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <queue>
#include <unordered_map>
#include <vector>

#include "modules/tbc/path_preview.h"  // CostFn, kImpassable
#include "modules/tbc/tbc_rules.h"     // Pt

namespace pstf::tbc {

// A walker is stuck when for this many world ticks with a path it never got farther than kWalkFreePx from where
// that span began. A walk steps every other tick (CLAUDE.md engine fact), several px a step: a free walker leaves a
// 24 px box in well under 30 ticks.
constexpr int kWalkStuckTicks = 30;
constexpr int kWalkFreePx = 24;

struct WalkStuck {
  bool now = false;     // reported on this tick (once per stuck span)
  int ticks = 0;        // ticks with a path and no headway
  int wiggle_px = 0;    // px walked back and forth in that span (0: it stands still with a path)
  Pt at{0, 0};          // where the span began
};

class WalkWatch {
 public:
  // Every world tick, the creature whose turn it is: its position and whether it has an engine path.
  WalkStuck Feed(int32_t id, int x, int y, bool has_path) {
    WalkStuck r;
    if (id != id_ || !has_path) {
      Reset(id, x, y);
      return r;
    }
    if (!started_) {
      Reset(id, x, y);
      started_ = true;
    } else {
      wiggle_ += std::abs(x - last_.x) + std::abs(y - last_.y);
    }
    last_ = {x, y};
    if (std::abs(x - anchor_.x) > kWalkFreePx || std::abs(y - anchor_.y) > kWalkFreePx) {
      anchor_ = {x, y};  // headway: a new span starts here
      ticks_ = 0;
      wiggle_ = 0;
      reported_ = false;
      return r;
    }
    ++ticks_;
    r.ticks = ticks_;
    r.wiggle_px = wiggle_;
    r.at = anchor_;
    if (ticks_ >= kWalkStuckTicks && !reported_) {
      reported_ = true;
      r.now = true;
    }
    return r;
  }
  bool Stuck() const { return reported_; }
  int Ticks() const { return ticks_; }

 private:
  void Reset(int32_t id, int x, int y) {
    id_ = id;
    anchor_ = last_ = {x, y};
    ticks_ = 0;
    wiggle_ = 0;
    reported_ = false;
    started_ = false;
  }
  int32_t id_ = -1;
  Pt anchor_{0, 0}, last_{0, 0};
  int ticks_ = 0, wiggle_ = 0;
  bool reported_ = false, started_ = false;
};

// Octile distance in cells (10 straight, 14 diagonal).
inline int CellDist(Pt a, Pt b) {
  const int dx = std::abs(a.x - b.x), dy = std::abs(a.y - b.y);
  return 10 * std::max(dx, dy) + 4 * std::min(dx, dy);
}

// The cell nearest to `goal` (octile) that the walker can reach from `start` (cells of cost < kImpassable,
// 8 neighbours, breadth first over at most `max_expand` cells; ties go to the one found first, the fewest steps
// away). `start` when nothing reachable is nearer. `taken` (optional): cells it may cross but not end on (SpotTaken).
using CellFn = std::function<bool(int, int)>;
inline Pt NearestReachable(Pt start, Pt goal, const CostFn& cost, int max_expand, int grid_w = 320, int grid_h = 320,
                           const CellFn& taken = nullptr, bool strict = false) {
  auto in = [&](int x, int y) { return x >= 0 && y >= 0 && x < grid_w && y < grid_h; };
  std::unordered_map<int, bool> seen;
  std::queue<Pt> open;
  open.push(start);
  seen[start.y * grid_w + start.x] = true;
  Pt best = start;
  int best_d = CellDist(start, goal), expanded = 0;
  while (!open.empty() && expanded < max_expand) {
    const Pt c = open.front();
    open.pop();
    ++expanded;
    const int d = CellDist(c, goal);
    if (d < best_d && !(taken && taken(c.x, c.y))) {
      best_d = d, best = c;
      if (d == 0) break;
    }
    for (int dy = -1; dy <= 1; ++dy)
      for (int dx = -1; dx <= 1; ++dx) {
        if (!dx && !dy) continue;
        const Pt n{c.x + dx, c.y + dy};
        if (!in(n.x, n.y) || seen[n.y * grid_w + n.x]) continue;
        if (strict && !(c.x == start.x && c.y == start.y) && CornerCut(c, dx, dy, cost)) continue;
        seen[n.y * grid_w + n.x] = true;
        if (cost(n.x, n.y) >= kImpassable) continue;
        open.push(n);
      }
  }
  return best;
}

// Swarm mates walk at the same time (swarm.h): where each will stop, and how big it is. A walker may pass over such a
// spot (its owner is not there yet) but must not choose to stop so close that the two footprints overlap.
struct Spot {
  Pt cell;
  int personal_space = 1;
};
inline bool SpotTaken(const std::vector<Spot>& spots, Pt c, int personal_space) {
  for (const Spot& s : spots) {
    const int apart = (s.personal_space - 1) / 2 + (personal_space - 1) / 2;
    if (std::max(std::abs(c.x - s.cell.x), std::abs(c.y - s.cell.y)) <= apart) return true;
  }
  return false;
}

// A creature standing on one of these covers the cell (its footprint in the search map: CSearchBitmap::AddObject).
inline bool Covered(const std::vector<Spot>& standing, Pt c) {
  for (const Spot& s : standing) {
    const int dx = std::abs(c.x - s.cell.x), dy = std::abs(c.y - s.cell.y), half = (s.personal_space - 1) / 2;
    if (dx <= half && dy <= half && dx + dy <= s.personal_space / 2 + 1) return true;
  }
  return false;
}

// The engine walks a pixel line from where the creature stands (AIUpdateWalk: fixed-point steps, the cell of each new
// point is tested), not a line between cell centres: a creature on a cell edge (x = 2160 = 135 * 16) steps through a
// cell the centre line misses (measured: Vhailor's step into cell 134,158). So lines are sampled in pixels, every 2 px;
// `cost` takes cells (sx x sy px). The cell the line starts in is not tested (the walker stands there).
inline bool PixelLineFree(Pt a, Pt b, const CostFn& cost, int sx, int sy) {
  const int dx = b.x - a.x, dy = b.y - a.y;
  const int n = std::max(1, std::max(std::abs(dx), std::abs(dy)) / 2);
  const Pt c0{a.x / sx, a.y / sy};
  Pt last = c0;
  for (int i = 1; i <= n; ++i) {
    const Pt p{a.x + dx * i / n, a.y + dy * i / n};
    const Pt c{p.x / sx, p.y / sy};
    if ((c.x == last.x && c.y == last.y) || (c.x == c0.x && c.y == c0.y)) continue;
    last = c;
    if (cost(c.x, c.y) >= kImpassable) return false;
  }
  return true;
}

// Along a walk from `from` through `pts` (world px): the first point (px) whose cell `blocked` says no to. {-1,-1}: none.
// `stop` (optional): stop looking once it says so (an attack stops in reach of its target).
template <class Blocked, class Stop>
Pt FirstBlocked(Pt from, const std::vector<Pt>& pts, int sx, int sy, const Blocked& blocked, const Stop& stop) {
  const Pt c0{from.x / sx, from.y / sy};
  Pt a = from;
  for (const Pt& b : pts) {
    const int dx = b.x - a.x, dy = b.y - a.y;
    const int n = std::max(1, std::max(std::abs(dx), std::abs(dy)) / 2);
    for (int i = 1; i <= n; ++i) {
      const Pt p{a.x + dx * i / n, a.y + dy * i / n};
      const Pt c{p.x / sx, p.y / sy};
      if (stop(c)) return {-1, -1};
      if (c.x == c0.x && c.y == c0.y) continue;
      if (blocked(c.x, c.y)) return p;
    }
    a = b;
  }
  return {-1, -1};
}

// The last cell (px of its centre) along a walk from `from` through `pts` before the first `blocked` one, where the
// walker may stop (`taken` no): how far the straight way goes. {-1,-1}: not one cell.
template <class Blocked, class Taken>
Pt LastFree(Pt from, const std::vector<Pt>& pts, int sx, int sy, const Blocked& blocked, const Taken& taken) {
  const Pt c0{from.x / sx, from.y / sy};
  Pt best{-1, -1};
  FirstBlocked(from, pts, sx, sy,
               [&](int x, int y) {
                 if (blocked(x, y)) return true;
                 if (!(x == c0.x && y == c0.y) && !taken(x, y)) best = {x * sx + sx / 2, y * sy + sy / 2};
                 return false;
               },
               [](Pt) { return false; });
  return best;
}

// An AI whose way round the crowd is longer than its feet left does not set off on it when the straight way still brings
// it nearer: it walks up to the crowd (running round a block for a whole turn looked like flight). Already at the crowd
// (under kNearCrowdFt to go) it goes round if that takes at most two turns, else it waits there.
enum class CrowdWalk : uint8_t { Round, Up, Wait };
constexpr double kNearCrowdFt = 3.0;
constexpr CrowdWalk CrowdWalkFor(double round_ft, double left_ft, double max_ft, double up_ft) {
  if (round_ft <= left_ft) return CrowdWalk::Round;
  if (up_ft >= kNearCrowdFt) return CrowdWalk::Up;
  return round_ft <= left_ft + max_ft ? CrowdWalk::Round : CrowdWalk::Wait;
}

// Legs (world px) from `from` along a full cell path (FindCellPath(..., smooth = false), cells[0] = the walker's cell)
// to `to`: from each leg's start the farthest cell centre the pixel line reaches freely; when not even the next cell
// is (a corner the cell path cuts diagonally), the next cell anyway. The last leg ends on `to` when its line is free.
inline std::vector<Pt> WalkLegs(Pt from, const std::vector<Pt>& cells, Pt to, const CostFn& cost, int sx, int sy) {
  std::vector<Pt> legs;
  if (cells.size() < 2) return legs;
  auto centre = [&](size_t k) { return Pt{cells[k].x * sx + sx / 2, cells[k].y * sy + sy / 2}; };
  Pt at = from;
  size_t i = 0;
  while (i + 1 < cells.size()) {
    size_t j = cells.size() - 1;
    while (j > i + 1 && !PixelLineFree(at, centre(j), cost, sx, sy)) --j;
    at = centre(j);
    legs.push_back(at);
    i = j;
  }
  const Pt prev = legs.size() > 1 ? legs[legs.size() - 2] : from;
  if (PixelLineFree(prev, to, cost, sx, sy)) legs.back() = to;
  return legs;
}

// Walks a walker round the creatures in its way to `dest`, one engine MoveToPoint per leg. Each leg is planned when
// the last one ends, from where the walker really stands (a walk stops up to kArrivePx off its point, and from there
// the old plan's line can clip a footprint). Pure: the caller plans and orders, the driver says when.
enum class DetourKind : uint8_t { None, NeedLeg, Arrived, Abort };
struct DetourStep {
  DetourKind kind = DetourKind::None;
};

// Legs of one cell are for getting past the creature at `block`: over once a leg led away from it (from `was` to `now`).
constexpr bool PastBlock(Pt was, Pt now, Pt block) {
  const auto d2 = [&](Pt p) {
    const int64_t dx = (p.x - block.x) * 3, dy = (p.y - block.y) * 4;  // a cell is 16 x 12 px
    return dx * dx + dy * dy;
  };
  return d2(now) > d2(was);
}

class Detour {
 public:
  static constexpr int kArrivePx = 24;       // at a point within this (the engine stops a walk on its cell)
  static constexpr int kPathWaitTicks = 15;  // an order gets this long to show a path (the search takes a few ticks)
  static constexpr int kMaxLegs = 16;        // legs per detour (a crowd needs a few; more means it goes nowhere)
  static constexpr int kMaxCells = 64;       // and this many of one cell (they are short: 16 of them end a walk half way)
  static constexpr int kTriesPerLeg = 2;     // a leg that ends short of its point twice: given up

  void Start(int32_t id, Pt dest) {
    id_ = id;
    dest_ = dest;
    legs_ = cells_ = 0;
    tries_ = 0;
  }
  // The caller ordered a walk to `to` (a leg); `same` = the same leg again (it ended short); `cell` = a leg of one cell.
  void Ordered(Pt to, bool same = false, bool cell = false) {
    leg_ = to;
    ++legs_;
    cells_ += cell;
    tries_ = same ? tries_ + 1 : 1;
    since_ = 0;
    walked_ = false;
  }
  // The spot it was going to was taken meanwhile (a swarm mate stopped there): another one, the legs count on.
  void Retarget(Pt dest) { dest_ = dest; }
  bool Active(int32_t id) const { return id_ != -1 && id == id_; }
  bool Any() const { return id_ != -1; }
  void Cancel() { id_ = -1; }
  int Legs() const { return legs_; }
  int Tries() const { return tries_; }
  Pt Dest() const { return dest_; }
  Pt LegEnd() const { return leg_; }

  // Every world tick while it is the walker's turn. `exact`: within kArrivePx of the end is not there yet while a leg is
  // left or its last one has not begun (an attacker whose spot is the first one in reach would stop a cell short of it).
  DetourStep Tick(int32_t id, Pt pos, bool has_path, bool exact = false) {
    if (id_ == -1) return {};
    if (id != id_) {
      Cancel();  // another creature's turn: a detour never carries over
      return {};
    }
    ++since_;
    if (has_path) {
      walked_ = true;
      return {};
    }
    const bool last = leg_.x == dest_.x && leg_.y == dest_.y && (walked_ || since_ >= kPathWaitTicks);
    if (Near(pos, dest_) && (!exact || last || (std::abs(pos.x - dest_.x) <= 4 && std::abs(pos.y - dest_.y) <= 4))) {
      id_ = -1;
      return {DetourKind::Arrived};
    }
    if (!walked_ && since_ < kPathWaitTicks) return {};  // its search is still running
    // The leg is over (or never started): the next one, from here; given up after too many.
    if (legs_ - cells_ >= kMaxLegs || cells_ >= kMaxCells || (tries_ >= kTriesPerLeg && !Near(pos, leg_))) {
      id_ = -1;
      return {DetourKind::Abort};
    }
    return {DetourKind::NeedLeg};
  }
  static bool Near(Pt a, Pt b) { return std::abs(a.x - b.x) <= kArrivePx && std::abs(a.y - b.y) <= kArrivePx; }

 private:
  int32_t id_ = -1;
  Pt dest_{0, 0}, leg_{0, 0};
  int legs_ = 0, cells_ = 0, tries_ = 0, since_ = 0;
  bool walked_ = false;
};

}  // namespace pstf::tbc
