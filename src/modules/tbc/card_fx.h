// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Turn order cards, BG3 style (reference: build/ref/portrait_death, BG3 clip at 0:37-0:42, measured frame by frame at 30 fps):
//   - damage fills a card red from the bottom; the fill rises to a new value over 0.2 s instead of jumping;
//   - a creature that dies: its card fills red to the top (0.2 s), stays (0.2 s), falls about its own height while
//     it fades (0.43 s, accelerating), and once it is gone the gap closes (from 0.96 s, 0.24 s, slowing down), so
//     the cards on both sides slide together and the row stays centred;
//   - a card is grey while its creature has had its turn this round, or cannot act (asleep, stunned, held,
//     paralysed, frozen, stone, knocked down, unconscious); the one whose turn it is never is;
//   - the card whose turn it is is larger; at a turn change (build/ref/portrait_grow, same video at 0:48 and 0:50) the
//     old one is back to small within a frame and the new one grows over about 4 frames (130 ms), slowing down; its
//     neighbours slide apart as it widens. There is no panel behind the row: a gap shows the world.
// Pure: the module feeds what it sees each frame; Lua only places what this says.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace pstf::tbc {

constexpr uint32_t kCardRedRiseMs = 200;   // red fill to its new height (damage, and to the top at death)
constexpr uint32_t kCardDeadHoldMs = 400;  // the full red card stays until here
constexpr uint32_t kCardFallMs = 430;      // falls and fades out
constexpr uint32_t kCardGapFromMs = 960;   // the gap starts closing here
constexpr uint32_t kCardGapMs = 240;       // and is closed after this long
constexpr uint32_t kCardDeathMs = kCardGapFromMs + kCardGapMs;  // 1200: the card is gone
constexpr double kCardFallHeights = 0.95;  // how far it falls, in card heights
constexpr double kCardFallPow = 1.7;
constexpr uint32_t kCardGrowMs = 130;      // small -> large when its turn comes
constexpr uint32_t kCardShrinkMs = 40;     // large -> small when it ends       // distance = t^1.7 (measured: 2, 4, 4, 4, 4, 6, 8, 10, 10 px a frame)

// How a dying card looks `ms` after its creature reached 0 HP (or left the order dead).
struct DeathLook {
  double red = 1;   // share of the card filled red (from the bottom)
  double fall = 0;  // how far it has fallen, in card heights
  double alpha = 1; // 0 = gone
  double slot = 1;  // share of its place in the row still kept (1 = full card + gap, 0 = closed)
};
inline DeathLook DeathLookAt(uint32_t ms, double red_before) {
  DeathLook d;
  const double r0 = std::clamp(red_before, 0.0, 1.0);
  d.red = ms >= kCardRedRiseMs ? 1.0 : r0 + (1.0 - r0) * double(ms) / kCardRedRiseMs;
  if (ms > kCardDeadHoldMs) {
    const double t = std::min(1.0, double(ms - kCardDeadHoldMs) / kCardFallMs);
    d.fall = kCardFallHeights * std::pow(t, kCardFallPow);
    d.alpha = 1.0 - t;
  }
  if (ms > kCardGapFromMs) {
    const double t = std::min(1.0, double(ms - kCardGapFromMs) / kCardGapMs);
    d.slot = (1.0 - t) * (1.0 - t);  // ease-out: 1 - (1 - (1-t)^2)
  }
  return d;
}

// The red share shown, rising (or falling, a heal) toward `want` at a full card per kCardRedRiseMs.
inline double RedStep(double shown, double want, uint32_t dt_ms) {
  const double step = double(dt_ms) / kCardRedRiseMs;
  return shown < want ? std::min(want, shown + step) : std::max(want, shown - step);
}

// How far a card is grown (0 small, 1 the active size): `p` = linear progress kept between frames, moved toward
// `want` (0/1); the size shown is GrowEase(p), slowing down as it reaches full size.
inline double GrowStep(double p, bool want, uint32_t dt_ms) {
  return want ? std::min(1.0, p + double(dt_ms) / kCardGrowMs) : std::max(0.0, p - double(dt_ms) / kCardShrinkMs);
}
inline double GrowEase(double p) {
  p = std::clamp(p, 0.0, 1.0);
  return 1.0 - (1.0 - p) * (1.0 - p);
}

// Why a card is grey ("" = in colour). `state` = STATE bits (-1 unknown); `down` = knocked down or unconscious (our pose).
constexpr uint32_t kCardNoActStates = 0x1 | 0x8 | 0x20 | 0x40 | 0x80;  // sleeping, stunned, helpless, frozen, stone (round_rules.h)
inline std::string CardGreyWhy(bool active, bool done, int64_t state, bool down) {
  if (active) return "";
  if (state >= 0 && (static_cast<uint32_t>(state) & 0x800) == 0 && (static_cast<uint32_t>(state) & kCardNoActStates))
    return "cannot act";
  if (down) return "knocked down";
  if (done) return "turn done";
  return "";
}

// One card as the row shows it this frame.
struct CardShown {
  int32_t id = -1;
  int src = -1;          // index in the order given to Step, -1 = a card that already left it (dead)
  bool dying = false;
  uint32_t dying_ms = 0;
  DeathLook look;        // dying cards only
  double red = 0;        // living cards: red share shown
  double big = 0;        // 0 small .. 1 the active card's size (a dying card keeps the size it had)
};

// Keeps the row between frames: the red fills, and the dead cards until they have fallen and their gap closed.
class CardRow {
 public:
  // `ids` in turn order, `red_want` the HP lost share of each (1 = dead), `dead` per id (0 HP or dead state),
  // `active` per id (its turn: the large card; empty = none). A card that leaves the order without having died
  // vanishes at once (it fled, or the fight handed it back). A card seen for the first time takes its size at once.
  std::vector<CardShown> Step(const std::vector<int32_t>& ids, const std::vector<double>& red_want,
                              const std::vector<bool>& dead, uint32_t now_ms, bool animate,
                              const std::vector<bool>& active = {}) {
    const uint32_t dt = have_t_ ? now_ms - t_ : 0;
    t_ = now_ms, have_t_ = true;
    // dying starts: the first frame a card in the order is dead; one back alive (raised) is a plain card again
    for (size_t i = 0; i < ids.size(); ++i) {
      if (!dead[i] && dying_.erase(ids[i])) shown_red_.erase(ids[i]);
      if (!dead[i] || !animate) continue;
      if (!dying_.count(ids[i])) {
        dying_[ids[i]] = {now_ms, shown_red_.count(ids[i]) ? shown_red_[ids[i]] : 0.0};
        started_.push_back(ids[i]);
      }
    }
    // a dead card that left the order keeps its place after the card it followed last frame
    std::vector<int32_t> row;
    for (int32_t id : ids) row.push_back(id);
    for (size_t k = 0; k < last_.size(); ++k) {
      const int32_t id = last_[k];
      if (std::find(ids.begin(), ids.end(), id) != ids.end()) continue;
      const auto d = dying_.find(id);
      if (d == dying_.end() || now_ms - d->second.t0 >= kCardDeathMs) continue;
      auto at = row.begin();
      for (size_t j = k; j-- > 0;) {
        const auto p = std::find(row.begin(), row.end(), last_[j]);
        if (p != row.end()) {
          at = p + 1;
          break;
        }
      }
      row.insert(at, id);
    }
    std::vector<CardShown> out;
    for (int32_t id : row) {
      CardShown c;
      c.id = id;
      const auto src = std::find(ids.begin(), ids.end(), id);
      c.src = src == ids.end() ? -1 : static_cast<int>(src - ids.begin());
      const auto d = dying_.find(id);
      const auto g = grow_.find(id);
      if (d != dying_.end()) {
        c.big = g == grow_.end() ? 0.0 : GrowEase(g->second);  // frozen at its size when it died
        c.dying = true;
        c.dying_ms = now_ms - d->second.t0;
        c.look = DeathLookAt(c.dying_ms, d->second.red0);
        if (c.dying_ms >= kCardDeathMs) continue;  // fallen and its gap closed
      } else {
        const double want = c.src >= 0 ? std::clamp(red_want[c.src], 0.0, 1.0) : 0.0;
        const auto r = shown_red_.find(id);
        c.red = !animate || r == shown_red_.end() ? want : RedStep(r->second, want, dt);
        shown_red_[id] = c.red;
        const bool want_big = c.src >= 0 && static_cast<size_t>(c.src) < active.size() && active[c.src];
        const double p = g == grow_.end() ? (want_big ? 1.0 : 0.0) : GrowStep(g->second, want_big, dt);
        grow_[id] = p;
        c.big = GrowEase(p);
      }
      out.push_back(c);
    }
    // forget the dead that have finished: once the order no longer lists them (while it does, the card stays hidden)
    for (auto it = dying_.begin(); it != dying_.end();) {
      const auto src = std::find(ids.begin(), ids.end(), it->first);
      if (src == ids.end() && now_ms - it->second.t0 >= kCardDeathMs) {
        it = dying_.erase(it);
      } else {
        ++it;
      }
    }
    for (auto it = grow_.begin(); it != grow_.end();)
      it = std::find_if(out.begin(), out.end(), [&](const CardShown& c) { return c.id == it->first; }) == out.end()
               ? grow_.erase(it)
               : std::next(it);
    last_.clear();
    for (const CardShown& c : out) last_.push_back(c.id);
    return out;
  }
  // A card shown last frame whose creature left the order dead before Step saw it at 0 HP: it falls from where it was.
  void Died(int32_t id, uint32_t now_ms) {
    if (dying_.count(id) || std::find(last_.begin(), last_.end(), id) == last_.end()) return;
    dying_[id] = {now_ms, shown_red_.count(id) ? shown_red_[id] : 0.0};
    started_.push_back(id);
  }
  const std::vector<int32_t>& Shown() const { return last_; }
  // ids whose death animation started since the last call (for the log)
  std::vector<int32_t> TakeStarted() {
    std::vector<int32_t> s;
    s.swap(started_);
    return s;
  }
  void Reset() { *this = CardRow(); }
  size_t Dying() const { return dying_.size(); }
  bool IsDying(int32_t id) const { return dying_.count(id) > 0; }

 private:
  struct DeathAt {
    uint32_t t0 = 0;
    double red0 = 0;
  };
  std::map<int32_t, DeathAt> dying_;
  std::map<int32_t, double> shown_red_;
  std::map<int32_t, double> grow_;  // linear grow progress per shown card (GrowStep)
  std::vector<int32_t> last_, started_;
  uint32_t t_ = 0;
  bool have_t_ = false;
};

// Which cards may be drawn yet. The first draw of a face uploads its picture (3 texture pages, 1.5 to 2 ms), and a row of nine
// did that in the fight's first frame: 15 to 20 ms. So the row keeps its full width at once and the faces come in from the
// left, `per_frame` new ones each drawn frame (nine in about 55 ms at 165 frames/s). 0 = all at once.
class CardEntrance {
 public:
  // The row of this frame; true per card = draw it.
  std::vector<bool> Step(const std::vector<int32_t>& row, int per_frame) {
    std::vector<bool> out;
    int left = per_frame;
    for (int32_t id : row) {
      const bool in = shown_.count(id) > 0 || per_frame <= 0 || left-- > 0;
      if (in) shown_.insert(id);
      out.push_back(in);
    }
    return out;
  }
  void Reset() { shown_.clear(); }

 private:
  std::set<int32_t> shown_;
};

}  // namespace pstf::tbc
