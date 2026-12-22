// SPDX-License-Identifier: GPL-2.0-or-later
// Turn-based HUD: the movement line along the engine's own walk path (pure, unit-tested).
// The path is the int cell list of CGameSprite (+0x4470), walked from index +0x44F0 to count +0x4478
// (CGameSprite::AIUpdateWalk, win 1403B6D20). Dots are laid every `spacing_ft` feet from the
// creature along the path; the ones beyond the movement left are flagged (drawn red: never walked,
// the economy stops the walk there).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "modules/tbc/economy.h"
#include "modules/tbc/tbc_rules.h"  // Pt

namespace pstf::tbc {

struct Grid {
  int actual_x = 320, actual_y = 320;  // CPathSearch::GRID_ACTUALX/Y (.rdata 14062E58C/590)
  int sx = 16, sy = 12;                // GRID_SQUARE_SIZEX/Y (.rdata 14062E588/589)
};

// AIUpdateWalk: x = c % GRID_ACTUALX, y = GRID_ACTUALY - 1 - c / GRID_ACTUALX, centre of the cell.
inline Pt CellCentre(int32_t c, const Grid& g) {
  const int cx = c % g.actual_x, cy = g.actual_y - 1 - c / g.actual_x;
  return {cx * g.sx + g.sx / 2, cy * g.sy + g.sy / 2};
}

// The movement line is for walking: none while the creature casts (its own action is a cast, also the walk
// into range of a touch spell) and none for enemies' and allies' turns.
// UseItem / UseItemSlot(Ability) = 34, UseItemPoint(Slot) = 97 (PST:EE ACTION.IDS): an item's cast, same as a spell.
inline bool IsUseItemAction(uint16_t id) { return id == 34 || id == 97; }

inline bool ShowPathLine(bool party_turn, uint16_t current_action) {
  return party_turn && !IsCastAction(current_action) && !IsUseItemAction(current_action);
}

// The hover move preview (line + distance + "provokes" warning) waits until the creature can act again: none while
// its action runs (Economy::acting), its spell is still being cast (CurrentSpell set: cast_live), a projectile of
// its is in the air or landed less than `kPreviewSettleTicks` ago (the effects arrive just after), or the player
// aims a spell/item (cursor state != 0).
struct PreviewGate {
  bool show_line = false;   // ShowPathLine
  bool party = false;       // the economy's turn is a party member's
  bool locked = false;      // the player gives no orders now (turn_control.h MayOrder)
  bool move_left = false;
  bool acting = false;
  bool cast_live = false;
  bool aiming = false;
  uint32_t since_flying = 1000;  // world ticks
  bool over_ui = false;     // the mouse is on a button, a portrait or the bottom bar: no ground under it
  bool approach = false;    // it points at something to cast at, use or attack: the walk into reach shows (approach.h)
  bool creature = false;    // it points at a creature a click would not walk to (select, talk)
};
constexpr uint32_t kPreviewSettleTicks = 5;  // ~1/3 s at 15 ticks/s
// Why there is no preview ("" = shown): for the log.
inline const char* PreviewBlock(const PreviewGate& g) {
  if (!g.party) return "not the party's turn";
  if (!g.show_line) return "cast order";  // a party turn's line is hidden only for a cast / item use
  if (g.over_ui) return "over the interface";
  if (!g.move_left && !g.approach) return "no movement left";
  if (g.acting) return "acting";
  if (g.cast_live) return "casting";
  if (g.since_flying < kPreviewSettleTicks) return "projectile";
  if (g.locked) return "no orders now";  // after the reasons that say why
  if (g.aiming && !g.approach) return "aiming";
  if (g.creature && !g.approach) return "a creature";
  return "";
}
inline bool ShowMovePreview(const PreviewGate& g) { return *PreviewBlock(g) == '\0'; }

struct Dot {
  Pt p;
  bool reachable;
};

// Dots from `from` through `nodes`, one every `spacing_ft`, at most `max_dots`.
inline std::vector<Dot> PathDots(Pt from, const std::vector<Pt>& nodes, double move_ft, double spacing_ft,
                                 size_t max_dots) {
  std::vector<Dot> out;
  if (spacing_ft <= 0) return out;
  double walked = 0, next = spacing_ft;
  Pt a = from;
  for (const Pt& b : nodes) {
    const double seg = FeetBetween(a.x, a.y, b.x, b.y);
    while (seg > 0 && next <= walked + seg && out.size() < max_dots) {
      const double t = (next - walked) / seg;
      out.push_back({{a.x + static_cast<int>((b.x - a.x) * t), a.y + static_cast<int>((b.y - a.y) * t)},
                     next <= move_ft + 1e-6});
      next += spacing_ft;
    }
    walked += seg;
    a = b;
  }
  return out;
}

// The line as it is drawn: its corners rounded and points every ~6 px, each with the px and the feet walked so far.
struct LinePt {
  float x = 0, y = 0;
  float px = 0;
  double feet = 0;
};
// A corner keeps at most `radius` px of each side (never more than half of it), so the line stays on the walk.
inline std::vector<LinePt> SmoothLine(Pt from, const std::vector<Pt>& nodes, double radius = 22.0, double step = 6.0) {
  struct V {
    double x, y;
  };
  std::vector<V> in{{double(from.x), double(from.y)}}, p;
  for (const Pt& n : nodes)
    if (std::hypot(n.x - in.back().x, n.y - in.back().y) > 0.5) in.push_back({double(n.x), double(n.y)});
  if (in.size() < 2) return {};
  p.push_back(in[0]);
  for (size_t i = 1; i + 1 < in.size(); ++i) {
    const V a = in[i - 1], b = in[i], c = in[i + 1];
    const double la = std::hypot(b.x - a.x, b.y - a.y), lc = std::hypot(c.x - b.x, c.y - b.y);
    const double ra = std::min(radius, la / 2), rc = std::min(radius, lc / 2);
    const V s{b.x + (a.x - b.x) * ra / la, b.y + (a.y - b.y) * ra / la}, e{b.x + (c.x - b.x) * rc / lc, b.y + (c.y - b.y) * rc / lc};
    for (int k = 0; k <= 6; ++k) {  // quadratic curve s -> e with the corner as its handle
      const double t = k / 6.0, u = 1 - t;
      p.push_back({u * u * s.x + 2 * u * t * b.x + t * t * e.x, u * u * s.y + 2 * u * t * b.y + t * t * e.y});
    }
  }
  p.push_back(in.back());
  std::vector<LinePt> out{{float(p[0].x), float(p[0].y), 0.f, 0.0}};
  double px = 0, ft = 0;
  for (size_t i = 1; i < p.size(); ++i) {
    const double dx = p[i].x - p[i - 1].x, dy = p[i].y - p[i - 1].y, len = std::hypot(dx, dy);
    if (len < 0.01) continue;
    const double seg_ft = std::hypot(dx / kPxPerFootX, dy / kPxPerFootY);
    const int n = std::max(1, static_cast<int>(std::ceil(len / step)));
    for (int k = 1; k <= n; ++k) {
      const double t = double(k) / n;
      out.push_back({float(p[i - 1].x + dx * t), float(p[i - 1].y + dy * t), float(px + len * t), ft + seg_ft * t});
    }
    px += len, ft += seg_ft;
  }
  return out;
}

// Path length in feet (from the creature through all nodes).
inline double PathFeet(Pt from, const std::vector<Pt>& nodes) {
  double d = 0;
  for (const Pt& b : nodes) {
    d += FeetBetween(from.x, from.y, b.x, b.y);
    from = b;
  }
  return d;
}

}  // namespace pstf::tbc
