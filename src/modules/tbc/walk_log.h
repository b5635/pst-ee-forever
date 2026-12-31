// SPDX-License-Identifier: GPL-2.0-or-later
// Turn-based combat: how smooth a walk was and whether it kept to its way (pure, unit-tested). Fed once per world tick for
// whoever acts. Only for the log (combat.log WAY / STUTTER): nothing here changes the game.
#pragma once
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "modules/tbc/economy.h"  // kPxPerFootX, Y
#include "modules/tbc/tbc_rules.h"  // Pt

namespace pstf::tbc {

constexpr int kPauseTicks = 3;      // a walker makes a step every tick: this long on one spot is a stop one can see
constexpr int kWalkOverTicks = 12;  // on one spot without a path or a search for this long: the walk is over
constexpr double kOffWayFt = 3.0;   // farther from the way it set off on than this is another way
constexpr double kSlowShare = 0.2;
constexpr double kSetOffFt = 3.0;   // a new way within its first steps is still the first way
constexpr double kBackPx = 12.0;    // the pieces of the walk compared for turning round

constexpr double kJumpFt = 5.0;     // a runner makes 1 to 2 ft a tick
constexpr bool IsJump(double moved_ft, int ticks) { return moved_ft > kJumpFt * (ticks > 1 ? ticks : 1); }

inline double FeetFromWay(const std::vector<Pt>& way, Pt p) {
  if (way.empty()) return 0;
  const auto X = [](Pt q) { return q.x / kPxPerFootX; };
  const auto Y = [](Pt q) { return q.y / kPxPerFootY; };
  double best = std::hypot(X(p) - X(way[0]), Y(p) - Y(way[0]));
  for (size_t i = 0; i + 1 < way.size(); ++i) {
    const double ax = X(way[i]), ay = Y(way[i]), dx = X(way[i + 1]) - ax, dy = Y(way[i + 1]) - ay;
    const double len2 = dx * dx + dy * dy;
    const double t = len2 > 0 ? std::clamp(((X(p) - ax) * dx + (Y(p) - ay) * dy) / len2, 0.0, 1.0) : 0.0;
    best = std::min(best, std::hypot(X(p) - ax - t * dx, Y(p) - ay - t * dy));
  }
  return best;
}

class WalkLog {
 public:
  // Why it stands with somewhere to go.
  enum class Why : unsigned char { Search, Detour, Blocked, NoPath };
  struct In {
    Pt at;
    int ticks = 1;
    double moved = 0;                      // feet since the last tick
    bool path = false, pending = false;    // it has a path; the search for one runs
    bool detour = false;                   // our own way round the crowd, leg by leg
    bool held = false;                     // it stands on purpose (an attack of opportunity at it)
    const std::vector<Pt>* way = nullptr;  // the engine's path
  };
  struct Pause {
    Pt at;
    int ticks;
    Why why;
  };
  struct Report {
    double feet = 0;
    int ticks = 0;
    int stood = 0;      // of them without a step (a walker makes one every tick)
    int held = 0;       // of them held on purpose
    std::vector<Pause> pauses;
    int turned_back = 0;
    Pt back_at{0, 0};
    double off_ft = 0;  // farthest from the way it set off on
    Pt off_at{0, 0};
    int ways = 0;       // paths that led another way than the one before
    bool Slow() const { return feet >= 4 && stood > kSlowShare * (ticks - held) + 1; }  // many short stops
    bool Smooth() const { return pauses.empty() && !turned_back && off_ft <= kOffWayFt && !Slow(); }
  };
  static const char* WhyName(Why w) {
    switch (w) {
      case Why::Search: return "waits for a path";
      case Why::Detour: return "between two legs of its way round";
      case Why::Blocked: return "has a path and does not step";
      default: return "no path";
    }
  }

  bool On() const { return on_; }
  // We planned its way anew as it set off: that way counts, not the engine's of the first tick or two.
  void Replanned(Pt at) {
    if (on_ && r_.feet < kSetOffFt) way_.assign(1, at);
  }

  // True when a walk is over: *out says how it went.
  bool Step(const In& in, Report* out) {
    if (!on_) {
      if (in.moved <= 0 || !(in.path || in.detour)) return Remember(in);
      *this = WalkLog{};
      on_ = true;
      way_.push_back(prev_known_ ? prev_ : in.at);
      chunk_ = in.at;
    }
    r_.ticks += in.ticks;
    r_.feet += in.moved;
    TakeWay(in);
    if (in.moved > 0) {
      if (still_ > 1) r_.stood += still_ - 1;
      if (still_ >= kPauseTicks) r_.pauses.push_back({stood_, still_, why_});
      still_ = 0;
      Heading(in.at);
      if (const double d = FeetFromWay(way_, in.at); d > r_.off_ft) r_.off_ft = d, r_.off_at = in.at;
    } else if (in.held) {
      r_.held += in.ticks;
    } else {
      if (still_ == 0) stood_ = in.at;
      still_ += in.ticks;
      if (still_ <= kPauseTicks)
        why_ = in.pending ? Why::Search : in.detour ? Why::Detour : in.path ? Why::Blocked : Why::NoPath;
    }
    if (still_ >= kWalkOverTicks && !in.path && !in.pending && !in.detour) return End(out);
    return false;
  }
  // A new order, or the turn ends.
  bool End(Report* out) {
    if (!on_) return false;
    r_.ticks -= still_;  // the time it stood at the end is no part of the walk
    *out = r_;
    *this = WalkLog{};
    return true;
  }

 private:
  bool Remember(const In& in) {
    prev_ = in.at, prev_known_ = true;
    return false;
  }
  // The way grows with each further part the engine or our legs add at its end; a path that leads elsewhere is counted, and
  // the walk is still measured against the first.
  void TakeWay(const In& in) {
    if (!in.way || in.way->empty() || *in.way == last_) return;
    std::vector<Pt> now{in.at};
    now.insert(now.end(), in.way->begin(), in.way->end());
    last_ = *in.way;
    if (way_.size() < 2) {
      way_.insert(way_.end(), in.way->begin(), in.way->end());
      return;
    }
    if (FeetFromWay(now, way_.back()) <= kOffWayFt) {  // goes on from where the way ended
      size_t from = 0;
      double best = 1e9;
      for (size_t i = 0; i < in.way->size(); ++i) {
        const Pt p = (*in.way)[i];
        const double d = std::hypot((p.x - way_.back().x) / kPxPerFootX, (p.y - way_.back().y) / kPxPerFootY);
        if (d < best) best = d, from = i;
      }
      for (size_t i = from; i < in.way->size(); ++i)
        if (FeetFromWay(way_, (*in.way)[i]) > 0.5) way_.push_back((*in.way)[i]);
      return;
    }
    for (const Pt& p : *in.way)
      if (FeetFromWay(way_, p) > kOffWayFt) {
        ++r_.ways;
        return;
      }
  }
  void Heading(Pt at) {
    const double dx = at.x - chunk_.x, dy = at.y - chunk_.y;
    if (std::hypot(dx, dy) < kBackPx) return;
    // Against the last piece and the one before it: a turn in the middle of a piece bends in two halves.
    const auto back = [&](double hx, double hy) {
      return (hx != 0 || hy != 0) && dx * hx + dy * hy < -0.5 * std::hypot(dx, dy) * std::hypot(hx, hy);
    };
    if (back(hx_, hy_) || back(hx2_, hy2_)) {
      ++r_.turned_back;
      r_.back_at = chunk_;
      hx_ = hy_ = 0;
    }
    hx2_ = hx_, hy2_ = hy_;
    hx_ = dx, hy_ = dy, chunk_ = at;
  }
  bool on_ = false, prev_known_ = false;
  Pt prev_{0, 0}, stood_{0, 0}, chunk_{0, 0};
  int still_ = 0;
  Why why_ = Why::NoPath;
  double hx_ = 0, hy_ = 0, hx2_ = 0, hy2_ = 0;
  std::vector<Pt> way_, last_;
  Report r_;
};

}  // namespace pstf::tbc
