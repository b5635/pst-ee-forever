// SPDX-License-Identifier: GPL-2.0-or-later
// Trigger regions (traps, info points, travel regions) in pure geometry (docs/TBC_COVERAGE_PLAN.md phase 0):
// the point-in-polygon test the TRAP log uses for "a combatant stepped into a trap region", and a point inside a
// region to walk to (PSTF_RegionEnter). Unit-tested in test_tbc.cpp.
#pragma once
#include <cstdint>
#include <vector>

namespace pstf::tbc {

struct RegionPt { int x = 0, y = 0; };

inline const char* RegionKindName(int kind) {
  return kind == 0 ? "trap" : kind == 1 ? "info" : kind == 2 ? "travel" : "region";
}

// Even-odd rule (the same as the engine's polygon pick); a point on the left/top edge counts as inside.
inline bool PointInPoly(const std::vector<RegionPt>& poly, int x, int y) {
  bool in = false;
  const size_t n = poly.size();
  for (size_t i = 0, j = n ? n - 1 : 0; i < n; j = i++) {
    const RegionPt a = poly[i], b = poly[j];
    if ((a.y > y) != (b.y > y)) {
      const double xc = a.x + static_cast<double>(y - a.y) * (b.x - a.x) / static_cast<double>(b.y - a.y);
      if (x < xc) in = !in;
    }
  }
  return in;
}

// A region test: inside the bounding box (r/b exclusive) and, with a polygon, inside it.
inline bool InRegion(const std::vector<RegionPt>& poly, int l, int t, int r, int b, int x, int y) {
  if (x < l || x >= r || y < t || y >= b) return false;
  return poly.size() < 3 || PointInPoly(poly, x, y);
}

// A point inside the region near its middle: the box centre if it is inside, else the inside grid point (8 px
// steps) nearest to it; {-1,-1} when none (a degenerate polygon).
inline RegionPt InsidePoint(const std::vector<RegionPt>& poly, int l, int t, int r, int b) {
  const int cx = (l + r) / 2, cy = (t + b) / 2;
  if (InRegion(poly, l, t, r, b, cx, cy)) return {cx, cy};
  RegionPt best{-1, -1};
  long long bd = -1;
  for (int y = t; y < b; y += 8)
    for (int x = l; x < r; x += 8) {
      if (!InRegion(poly, l, t, r, b, x, y)) continue;
      const long long d = 1LL * (x - cx) * (x - cx) + 1LL * (y - cy) * (y - cy);
      if (bd < 0 || d < bd) bd = d, best = {x, y};
    }
  return best;
}

}  // namespace pstf::tbc
