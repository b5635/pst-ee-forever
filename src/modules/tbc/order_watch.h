// SPDX-License-Identifier: GPL-2.0-or-later
// Turn-based combat: does the creature do what the player clicked (pure, unit-tested)? The click is kept with what the
// movement line showed for it; from then on every world tick is compared with it: whom it attacks, what kind of order runs,
// how far it gets from the line, how much it walks, and whether anything comes of it at all. Only for the log (combat.log
// CLICK / WALKED / ODD, odd_orders.log): nothing here changes the game.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

#include "modules/tbc/economy.h"
#include "modules/tbc/tbc_rules.h"  // Pt

namespace pstf::tbc {

enum class OrderKind : uint8_t { None, Move, Attack, Use };  // Use = a spell or an item
inline const char* OrderKindName(OrderKind k) {
  switch (k) {
    case OrderKind::Move: return "walk";
    case OrderKind::Attack: return "attack";
    case OrderKind::Use: return "use";
    default: return "nothing";
  }
}
inline OrderKind OrderKindOf(uint16_t action) {
  if (IsAttackAction(action)) return OrderKind::Attack;
  if (IsCastAction(action) || IsUseItemAction(action)) return OrderKind::Use;
  if (IsMoveAction(action)) return OrderKind::Move;
  return OrderKind::None;
}

struct ClickedOrder {
  OrderKind kind = OrderKind::None;
  int32_t target = -1;     // the creature clicked, -1 = the ground
  Pt at{0, 0};             // where
  Pt from{0, 0};           // where the walker stood
  std::vector<Pt> line;    // the points the movement line showed after `from`; empty = none (in reach, or no line)
  bool shown = false;      // something was shown for it: `feet`, `line` and `far` count
  double feet = 0;
  bool far = false;        // it said "Too far!"
};

// Feet from p to the line from -> line[0] -> .. -> at (the engine's own path to a creature ends at its feet, past the
// spot where the walker stops).
inline double FeetOffLine(const ClickedOrder& o, Pt p) {
  const auto X = [](Pt q) { return q.x / kPxPerFootX; };
  const auto Y = [](Pt q) { return q.y / kPxPerFootY; };
  std::vector<Pt> pts{o.from};
  pts.insert(pts.end(), o.line.begin(), o.line.end());
  pts.push_back(o.at);
  double best = 1e9;
  for (size_t i = 0; i + 1 < pts.size(); ++i) {
    const double ax = X(pts[i]), ay = Y(pts[i]), dx = X(pts[i + 1]) - ax, dy = Y(pts[i + 1]) - ay;
    const double len2 = dx * dx + dy * dy;
    const double t = len2 > 0 ? std::clamp(((X(p) - ax) * dx + (Y(p) - ay) * dy) / len2, 0.0, 1.0) : 0.0;
    best = std::min(best, std::hypot(X(p) - ax - t * dx, Y(p) - ay - t * dy));
  }
  return best;
}

enum class Odd : uint8_t {
  OtherTarget,  // it goes for or strikes at another creature than the one clicked
  OtherOrder,   // another kind of order runs (a walk instead of the attack, an attack instead of the walk)
  Nothing,      // the click started nothing
  PathOff,      // the engine's path leaves the line that was shown
  WalkOff,      // it walked away from that line
  Longer,       // it walked much farther than shown
  NoAttack,     // the walk and the order are over and it never struck
};
inline const char* OddName(Odd o) {
  switch (o) {
    case Odd::OtherTarget: return "another target";
    case Odd::OtherOrder: return "another order";
    case Odd::Nothing: return "nothing happened";
    case Odd::PathOff: return "the engine's path leaves the line shown";
    case Odd::WalkOff: return "walked away from the line shown";
    case Odd::Longer: return "walked farther than shown";
    case Odd::NoAttack: return "never attacked";
  }
  return "";
}
struct OddNote {
  Odd what;
  int32_t target = -1;                  // OtherTarget: whom
  OrderKind kind = OrderKind::None;     // OtherOrder: what runs
  double feet = 0;                      // PathOff, WalkOff: off the line; Longer: walked
  Pt at{0, 0};                          // where
};

constexpr double kOffLineFt = 3.0;      // farther from the line than this is another way (the line cuts corners by 1 to 2 ft)
constexpr double kLongerShare = 1.4, kLongerFt = 5.0;  // walked more than shown * share + feet
constexpr int kOddTicks = 3;            // the action's target is last order's for a tick after a new one
constexpr int kNothingTicks = 45;       // 3 s with no order running and no path
constexpr int kOrderOverTicks = 8;      // that long without an order, a path or a search: it is over
constexpr double kTracePx = 24.0;       // one point of the walked way every so many px
constexpr size_t kTraceMax = 60;

class OrderWatch {
 public:
  struct In {
    Pt at;
    double moved = 0;                   // feet since the last tick
    OrderKind kind = OrderKind::None;   // what runs now
    int32_t target = -1;                // its target, -1 = none or a point
    bool path = false;                  // it has a path, or the search for one runs
    bool acted = false;                 // the turn's action is used (an item used between two ticks shows no order)
    bool detour = false;                // our walk round the crowd: its legs are MoveToPoint orders
    bool target_alive = true;           // the clicked creature
    const std::vector<Pt>* way = nullptr;  // the engine's path
  };

  void Clicked(const ClickedOrder& o) {
    *this = OrderWatch{};
    order_ = o;
    on_ = o.kind != OrderKind::None;
    if (on_) trace_.push_back(o.from);
  }
  bool On() const { return on_; }
  bool Struck() const { return struck_; }
  bool Started() const { return started_; }
  bool AnyOdd() const { return !said_.empty(); }
  double Walked() const { return walked_; }
  double Farthest() const { return farthest_; }
  const ClickedOrder& Order() const { return order_; }
  const std::vector<Pt>& Trace() const { return trace_; }

  // Refused with a word to the player ("Too far!", no movement left), or the engine took the creature: what comes now is
  // no answer to the click.
  void Excuse() { excused_ = true; }

  // One world tick. True when the order is over (then On() is false; the numbers stay until the next click).
  bool Step(const In& in, std::vector<OddNote>* out) {
    if (!on_) return false;
    walked_ += in.moved;
    const double tx = in.at.x - trace_.back().x, ty = in.at.y - trace_.back().y;
    if (std::hypot(tx, ty) >= kTracePx && trace_.size() < kTraceMax) trace_.push_back(in.at);
    if (!in.target_alive) excused_ = true;  // it died on the way: whatever follows is right
    const bool runs = in.kind != OrderKind::None || in.path;
    if (in.acted && order_.kind != OrderKind::Move) started_ = true;
    if (runs) started_ = true, idle_ = 0;
    else ++idle_;

    const bool wants = order_.kind == OrderKind::Attack || order_.kind == OrderKind::Use;
    const bool other = wants && in.kind == order_.kind && order_.target != -1 && in.target != -1 && in.target != order_.target;
    other_target_ = other ? other_target_ + 1 : 0;
    if (other_target_ >= kOddTicks) Say(out, {Odd::OtherTarget, in.target, in.kind, 0, in.at});
    other_kind_ = in.kind != OrderKind::None && in.kind != order_.kind && !in.detour ? other_kind_ + 1 : 0;
    if (other_kind_ >= kOddTicks) Say(out, {Odd::OtherOrder, in.target, in.kind, 0, in.at});

    if (order_.shown && !(order_.far && order_.line.empty())) {
      if (in.way && !in.way->empty() && !path_seen_) {
        path_seen_ = true;
        OddNote n{Odd::PathOff, -1, in.kind, 0, in.at};
        for (const Pt& p : *in.way)
          if (const double d = FeetOffLine(order_, p); d > n.feet) n.feet = d, n.at = p;
        if (n.feet > kOffLineFt) Say(out, n);
      }
      if (const double d = FeetOffLine(order_, in.at); d > farthest_) farthest_ = d;
      if (farthest_ > kOffLineFt) Say(out, {Odd::WalkOff, -1, in.kind, farthest_, in.at});
      if (walked_ > order_.feet * kLongerShare + kLongerFt) Say(out, {Odd::Longer, -1, in.kind, walked_, in.at});
    }

    if (!started_) {
      if (idle_ < kNothingTicks) return false;
      if (order_.shown && !order_.far) Say(out, {Odd::Nothing, -1, OrderKind::None, 0, in.at});
      on_ = false;
      return true;
    }
    if (idle_ < kOrderOverTicks) return false;
    if (order_.kind == OrderKind::Attack && !struck_ && order_.shown && !order_.far)
      Say(out, {Odd::NoAttack, -1, OrderKind::None, 0, in.at});
    on_ = false;
    return true;
  }
  // It struck at `target`. True: at another one than clicked (once per creature).
  bool Swing(int32_t target, Pt at, std::vector<OddNote>* out) {
    if (!on_) return false;
    struck_ = true;
    if (order_.kind == OrderKind::Use || (order_.kind == OrderKind::Attack && target == order_.target)) return false;
    return Say(out, {Odd::OtherTarget, target, OrderKind::Attack, 0, at});
  }
  // The turn ends with the order still watched.
  bool End() { return std::exchange(on_, false); }

 private:
  // Each kind once per click (another target: once per creature).
  bool Say(std::vector<OddNote>* out, const OddNote& n) {
    if (excused_) return false;
    for (const OddNote& s : said_)
      if (s.what == n.what && (n.what != Odd::OtherTarget || s.target == n.target)) return false;
    said_.push_back(n);
    out->push_back(n);
    return true;
  }
  ClickedOrder order_;
  bool on_ = false, started_ = false, struck_ = false, excused_ = false, path_seen_ = false;
  int idle_ = 0, other_target_ = 0, other_kind_ = 0;
  double walked_ = 0, farthest_ = 0;
  std::vector<Pt> trace_;
  std::vector<OddNote> said_;
};

}  // namespace pstf::tbc
