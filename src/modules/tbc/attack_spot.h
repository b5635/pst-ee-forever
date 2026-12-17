// SPDX-License-Identifier: GPL-2.0-or-later
// Where an attacker should stand (pure, unit-tested): the spot it can hit its target from that is the least walk away.
// The idea (look at every cell in reach, score it by the walk there and by the others round the target, keep a spot that
// is still good) is from BG Pathfinding Redux by Zach Hopkins (https://github.com/zach-hopkins/bg-pathfinding-redux, MIT;
// notice in third_party/bg-pathfinding-redux/LICENSE). Written anew for turns: there bodies are soft and time runs; here a
// creature that stands is a wall, feet are counted and walking out of a foe's reach costs a swing.
//
// Cranium rats alone may walk over each other ([tbc] rat_pass): CutAtFeet ends such a walk on a cell no other rat holds.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <queue>
#include <unordered_map>
#include <vector>

#include "modules/tbc/economy.h"       // FeetBetween
#include "modules/tbc/path_preview.h"  // CostFn, kImpassable, CornerCut
#include "modules/tbc/walk_watch.h"    // CellFn, Spot

namespace pstf::tbc {

// What a spot costs on top of its walk, in tenths of a cell.
constexpr int kGapCost = 15;    // a gap beside an ally that nobody fits into: the ring round the target holds one less
constexpr int kLeaveCost = 80;  // a step out of a foe's reach (an attack of opportunity)

// Two bodies stand `min` cells apart at least (the larger cell delta); from 2 * min on a third one fits between them.
// In between, the room is lost.
inline int GapCost(const std::vector<Spot>& allies, Pt c, int personal_space) {
  int cost = 0;
  for (const Spot& a : allies) {
    const int min = std::max((a.personal_space - 1) / 2, (personal_space - 1) / 2) + 1;
    const int d = std::max(std::abs(c.x - a.cell.x), std::abs(c.y - a.cell.y));
    if (d > min && d < 2 * min) cost += kGapCost;
  }
  return cost;
}

struct SpotQuery {
  Pt start;
  CostFn cost;            // cell cost, kImpassable = wall or a body
  int min_cost = 1;       // the cheapest ground
  int width = 320, height = 320;
  int max_expand = 20000;
  CellFn can;             // it can hit the target from this cell (reach and line of sight)
  CellFn taken;           // it may cross this cell but not stop there (optional)
  std::function<int(Pt)> extra;       // GapCost (optional)
  std::function<int(Pt, Pt)> leaves;  // foes whose reach that step leaves (optional)
};
struct AttackSpot {
  bool ok = false;
  Pt cell{-1, -1};
  std::vector<Pt> cells;  // the way there, start first
  int expanded = 0;
};

// Cheapest first from the start; done when nothing farther can still beat the best spot (extras are never negative).
inline AttackSpot ChooseAttackSpot(const SpotQuery& q) {
  AttackSpot out;
  struct Node {
    int g, k;
  };
  const auto later = [](const Node& a, const Node& b) { return a.g > b.g || (a.g == b.g && a.k > b.k); };
  std::priority_queue<Node, std::vector<Node>, decltype(later)> open(later);
  std::unordered_map<int, int> g, parent;
  const auto in = [&](int x, int y) { return x >= 0 && y >= 0 && x < q.width && y < q.height; };
  if (!in(q.start.x, q.start.y)) return out;
  const int unit = std::max(1, q.min_cost), sk = q.start.y * q.width + q.start.x;
  g[sk] = 0, parent[sk] = -1;
  open.push({0, sk});
  int best = 0, best_k = -1;
  while (!open.empty() && out.expanded < q.max_expand) {
    const Node n = open.top();
    open.pop();
    if (n.g != g[n.k]) continue;
    if (best_k >= 0 && n.g >= best) break;
    ++out.expanded;
    const Pt c{n.k % q.width, n.k / q.width};
    if (n.k != sk && !(q.taken && q.taken(c.x, c.y)) && q.can(c.x, c.y)) {
      const int v = n.g + (q.extra ? q.extra(c) * unit : 0);
      if (best_k < 0 || v < best) best = v, best_k = n.k;
    }
    for (int dy = -1; dy <= 1; ++dy)
      for (int dx = -1; dx <= 1; ++dx) {
        const Pt t{c.x + dx, c.y + dy};
        if ((!dx && !dy) || !in(t.x, t.y)) continue;
        const int step = q.cost(t.x, t.y);
        if (step >= kImpassable || (n.k != sk && CornerCut(c, dx, dy, q.cost))) continue;
        const int ng = n.g + step * (dx && dy ? 14 : 10) + (q.leaves ? q.leaves(c, t) * kLeaveCost * unit : 0);
        const int k = t.y * q.width + t.x;
        const auto it = g.find(k);
        if (it != g.end() && it->second <= ng) continue;
        g[k] = ng, parent[k] = n.k;
        open.push({ng, k});
      }
  }
  if (best_k < 0) return out;
  out.ok = true;
  out.cell = {best_k % q.width, best_k / q.width};
  for (int k = best_k; k != -1; k = parent[k]) out.cells.push_back({k % q.width, k / q.width});
  std::reverse(out.cells.begin(), out.cells.end());
  return out;
}

// A walk over other rats must not run out of feet on top of one: the way cut after the last cell within `feet` that
// `free` says it may stand on. Whole when the feet last to its end; only the start when there is no such cell.
inline std::vector<Pt> CutAtFeet(const std::vector<Pt>& cells, double feet, const CellFn& free, int sx, int sy) {
  double walked = 0;
  size_t last = 0;
  for (size_t i = 1; i < cells.size(); ++i) {
    walked += FeetBetween(cells[i - 1].x * sx, cells[i - 1].y * sy, cells[i].x * sx, cells[i].y * sy);
    if (walked > feet) break;
    if (free(cells[i].x, cells[i].y)) last = i;
  }
  if (cells.empty()) return {};
  return {cells.begin(), cells.begin() + static_cast<std::ptrdiff_t>(last) + 1};
}

}  // namespace pstf::tbc
