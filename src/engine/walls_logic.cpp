// SPDX-License-Identifier: GPL-2.0-or-later
// The pure half of engine/walls.h.
#include <algorithm>
#include <cmath>

#include "engine/walls.h"

namespace pstf::engine {

// lin 3A8A40 / win 1403043A5..: the vertex with the smaller x is l, the other r. A level line covers what is above it; an
// upright one nothing; else the side of the line the feet are on (on it = covered).
bool WallCovers(uint8_t flags, WallPt a, WallPt b, int x, int y) {
  if (flags & kWallOff) return false;
  if (!(flags & kWallBaseline)) return true;
  const WallPt l = a.x <= b.x ? a : b, r = a.x <= b.x ? b : a;
  if (l.y == r.y) return y < l.y;
  if (l.x == r.x) return false;
  return int64_t(y - l.y) * (l.x - r.x) + int64_t(x - l.x) * (r.y - l.y) >= 0;
}

float WallShade(uint8_t flags, WallPt a, WallPt b, int bottom, float x, float y) {
  if (flags & kWallOff) return 0.0f;
  float behind;  // px
  if (flags & kWallBaseline) {
    const WallPt l = a.x <= b.x ? a : b, r = a.x <= b.x ? b : a;
    if (l.x == r.x) return 0.0f;  // as WallCovers
    const float dx = float(r.x - l.x), dy = float(r.y - l.y);
    behind = ((x - float(l.x)) * dy - (y - float(l.y)) * dx) / std::sqrt(dx * dx + dy * dy);
  } else {
    behind = float(bottom) - (y - kWallLightBody);
  }
  return std::max(0.0f, std::min(1.0f, behind / kWallLightFade));
}

float WallHeightAt(uint8_t flags, WallPt a, WallPt b, float x, float y) {
  if (flags & kWallOff) return -1.0f;
  if (!(flags & kWallBaseline)) return kWallHigh;
  if (a.x == b.x) return -1.0f;
  return float(a.y) + float(b.y - a.y) * (x - float(a.x)) / float(b.x - a.x) - y;
}

std::vector<DoorColumn> DoorColumns(const WallPt* v, int n) {
  std::vector<DoorColumn> out;
  if (n < 3) return out;
  std::vector<int> xs;
  for (int i = 0; i < n; ++i) xs.push_back(v[i].x);
  std::sort(xs.begin(), xs.end());
  xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
  for (size_t k = 0; k + 1 < xs.size(); ++k) {
    const int l = xs[k], r = xs[k + 1];
    DoorColumn c{float(l), float(r), 1e9f, 1e9f, -1e9f, -1e9f};
    for (int i = 0; i < n; ++i) {  // the edges that cross the whole column
      const WallPt a = v[i], b = v[(i + 1) % n];
      if (std::min(a.x, b.x) > l || std::max(a.x, b.x) < r) continue;
      auto at = [&](int x) { return float(a.y) + float(b.y - a.y) * float(x - a.x) / float(b.x - a.x); };
      c.t0 = std::min(c.t0, at(l)), c.t1 = std::min(c.t1, at(r));
      c.b0 = std::max(c.b0, at(l)), c.b1 = std::max(c.b1, at(r));
    }
    if (c.b0 >= c.t0 && c.b1 >= c.t1) out.push_back(c);
  }
  return out;
}

std::vector<WallStrip> WallStrips(const WallPt* v, int n) {
  std::vector<WallStrip> out;
  if (n < 3) return out;
  struct Edge {
    double x0, y0, x1, y1;  // y0 < y1
    double At(double y) const { return x0 + (x1 - x0) * (y - y0) / (y1 - y0); }
  };
  std::vector<Edge> edges;
  std::vector<double> ys;
  for (int i = 0; i < n; ++i) {
    WallPt a = v[i], b = v[(i + 1) % n];
    ys.push_back(a.y);
    if (a.y == b.y) continue;
    if (a.y > b.y) std::swap(a, b);
    edges.push_back({double(a.x), double(a.y), double(b.x), double(b.y)});
  }
  for (size_t i = 0; i < edges.size(); ++i)  // an outline that crosses itself: a row at the crossing keeps strips apart
    for (size_t k = i + 1; k < edges.size(); ++k) {
      const Edge &e = edges[i], &f = edges[k];
      const double lo = std::max(e.y0, f.y0), hi = std::min(e.y1, f.y1);
      if (lo >= hi) continue;
      const double d0 = e.At(lo) - f.At(lo), d1 = e.At(hi) - f.At(hi);
      if (d0 * d1 < 0) ys.push_back(lo + (hi - lo) * d0 / (d0 - d1));
    }
  std::sort(ys.begin(), ys.end());
  ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
  for (size_t i = 0; i + 1 < ys.size(); ++i) {
    const double y0 = ys[i], y1 = ys[i + 1], mid = (y0 + y1) * 0.5;
    std::vector<const Edge*> cross;
    for (const Edge& e : edges)
      if (e.y0 < mid && e.y1 > mid) cross.push_back(&e);
    std::sort(cross.begin(), cross.end(), [&](const Edge* a, const Edge* b) { return a->At(mid) < b->At(mid); });
    for (size_t k = 0; k + 1 < cross.size(); k += 2)
      out.push_back({float(y0), float(y1), float(cross[k]->At(y0)), float(cross[k + 1]->At(y0)), float(cross[k]->At(y1)),
                     float(cross[k + 1]->At(y1))});
  }
  return out;
}

bool InStrips(const std::vector<WallStrip>& s, float x, float y) {
  for (const WallStrip& t : s) {
    if (y < t.y0 || y >= t.y1) continue;
    const float f = (y - t.y0) / (t.y1 - t.y0);
    if (x >= t.l0 + (t.l1 - t.l0) * f && x < t.r0 + (t.r1 - t.r0) * f) return true;
  }
  return false;
}

}  // namespace pstf::engine
