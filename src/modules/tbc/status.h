// SPDX-License-Identifier: GPL-2.0-or-later
// Status icons (BG3 style, as in our GemRB fork's CollectStatus): one icon per spell or item whose
// timed effects are on a creature, with the rounds left and the share of its duration still to run
// (drawn as a frame around the icon that drains counterclockwise from the top centre). Pure logic.
#pragma once
#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "modules/tbc/round_rules.h"

namespace pstf::tbc {

struct StatusEffect {
  uint32_t parent_type = 0;  // 1 spell, 2 item (EFF v2 0x90)
  std::string parent;        // resref (0x94)
  uint32_t parent_flags = 0; // the SPL/ITM flags (0x9C); bit 10 = hostile
  int32_t left = 0;          // ticks to expiry; <= 0 or not timed: not a status
  bool timed = false;
  bool delayed = false;      // not running yet (a spell on its way)
  uint64_t key = 0;          // the effect's identity while it lives
  int opcode = -1;           // -1 unknown (an attached spell object)
  bool orphan = false;       // its parent was given by AttributeOrphans (an engine-built effect)
};

// Effects a spell adds through the engine's own code carry no parent: Submerge the Will's AC and saves
// (opcode 375, CGameEffectAddAttachedObject builds them with DecodeEffect and no source), Power of One's
// strength (projectile 287), Halo of Lesser Revelation's AC (projectile 259). They belong to the spell last seen
// arriving on that creature: a delayed effect with a parent, or a timed one with a parent that was not there at the
// previous look (Halo brings only its glow, op 9, 3 s), seen within kOrphanWindowTicks. Once given, an effect keeps
// its parent. Only an orphan that is new at this look takes a parent (one the creature already had is no one's:
// Blindness took a 50-round leftover); a creature's first look marks nothing as arriving, nor does one
// after the clock went back (a game was loaded: Guardian Mantle's record was then dated in the future and took Shroud of
// Shadows' effects). A spell cast later than the parented one arrived goes first: Mantle's queued sounds are there for 50 s.
struct OrphanMap {
  struct Parent {
    std::string res;
    uint32_t type = 0, flags = 0;
    int64_t seen = 0;
    int64_t since = 0;  // when it arrived, or was cast
    int op = -2;       // the effect it was given to: a reused address with another opcode, or more time left than
    int32_t left = 0;  // at the last look, is a new effect (Black-Barbed Shield's AC took Submerge the Will's parent)
  };
  struct Seen {
    int op = -2;
    int32_t left = 0;
  };
  // the same effect as at the last look: same opcode and its time has not grown (the engine reuses freed memory)
  // but by what a pause or a menu took off the clock (back): every nameless Curse lost its icon as the options opened
  static bool Same(int op0, int32_t left0, const StatusEffect& e, int64_t back) { return op0 == e.opcode && e.left <= left0 + 1 + back; }
  std::map<int32_t, Parent> recent;                      // creature -> last spell on its way
  std::map<int32_t, std::map<uint64_t, Parent>> given;   // creature -> effect key -> its parent
  std::map<int32_t, std::map<uint64_t, int64_t>> parented;  // creature -> its parented effects at the last look -> first seen
  std::map<int32_t, int64_t> looked;                     // creature -> the last look
  std::map<int32_t, std::map<uint64_t, Seen>> orphans;   // creature -> its parentless effects at the last look
  // An aura (Prayer, Globe of Invulnerability, Antimagic Shell) puts the same short nameless effect on everyone near, again
  // and again: a pulse. It stays its aura's, whatever was cast since (Armor's name came up over the whole party).
  struct Pulse {
    Parent parent;
    int op = -2;
    int32_t length = 0;  // time left as it arrived
    int64_t last = 0;    // last seen on anyone
  };
  std::vector<Pulse> pulses;
  // creature -> aura -> its spell and the tick it is over unless another pulse comes: they leave gaps, the aura has none
  struct Held {
    Parent parent;
    int64_t until = 0;
  };
  std::map<int32_t, std::map<std::string, Held>> held;
  std::map<int32_t, std::map<uint64_t, std::pair<int32_t, int32_t>>> named;  // creature -> effect -> its length, time left
  std::string unnamed;  // the last look's nameless effects of a round or more that got no spell, and why (for the log)
  Parent cast;  // the spell being cast in the fight (any caster), last frame it was seen: a fallback parent
  // Halo of Lesser Revelation and Black-Barbed Shield bring only parentless effects (their projectiles build them):
  // with no parented effect arriving, a new orphan takes the spell being cast (CGameSprite +0x47F8, engine::CurrentSpell).
  // fresh: it went off just now (the engine's "casts" line), so a second cast of the same spell counts from here.
  void NoteCast(const std::string& res, uint32_t flags, int64_t now, bool fresh = false) {
    const int64_t since = fresh || res != cast.res || now + kPauseBackTicks < cast.since ? now : cast.since;
    cast = {res, 1, flags, now, since};
  }
};
constexpr int64_t kOrphanWindowTicks = 150;
constexpr int32_t kPulseTicks = 100;   // Globe puts its effects on for 45 ticks each time, Antimagic Shell 60, Prayer 90
constexpr int32_t kPulseSlack = 6;     // looks are up to a few ticks after the pulse
constexpr int64_t kPulseMemoryTicks = 1500;  // in a fight the next pulse waits for the caster's turn
constexpr int32_t kHeldTicks = 60;     // time left of an aura between two pulses: a round
constexpr int64_t kPulseGapTicks = 15; // from a pulse's end to the next one (Globe: 8)
// hold: an aura's spell stays on between its pulses (real time; in a fight the round clock holds them).
inline void AttributeOrphans(int32_t id, std::vector<StatusEffect>* fx, int64_t now, OrphanMap* m, bool hold = false) {
  const auto seen = m->parented.find(id);
  const auto last = m->looked.find(id);
  const int64_t last_look = last != m->looked.end() ? last->second : -1;
  const bool steady = last != m->looked.end() && now + kPauseBackTicks >= last_look;  // further back: a game was loaded
  const int64_t back = steady ? std::max<int64_t>(0, last_look - now) : 0;  // a pause takes a tick or two
  m->looked[id] = now;
  m->unnamed.clear();
  const bool looked = seen != m->parented.end() && steady;
  const auto recently = [now](const OrphanMap::Parent& p) { return now + kPauseBackTicks >= p.seen && now - p.seen <= kOrphanWindowTicks; };
  std::map<uint64_t, int64_t> keys;
  OrphanMap::Parent latest;
  for (const StatusEffect& e : *fx) {
    if (e.parent.empty() || (e.parent_type != 1 && e.parent_type != 2)) continue;
    const bool known = looked && e.key && seen->second.count(e.key);
    const int64_t since = known ? seen->second.at(e.key) : now;
    if (e.key) keys[e.key] = since;
    // one more pulse of an aura that is up is no spell arriving: Howl of Pandemonium's stun went to Globe
    const auto up = m->held.find(id);
    const bool pulse = e.left <= kHeldTicks && up != m->held.end() && up->second.count(e.parent) && now < up->second.at(e.parent).until;
    const bool arrived = e.timed && e.key && looked && !known && !pulse;
    if ((e.delayed || arrived) && (latest.res.empty() || since >= latest.since))
      latest = {e.parent, e.parent_type, e.parent_flags, now, since};
  }
  if (!latest.res.empty()) m->recent[id] = latest;
  m->parented[id].swap(keys);
  const auto old = m->orphans.find(id);
  const bool had_look = old != m->orphans.end() && steady;
  std::map<uint64_t, OrphanMap::Seen> orphan_keys;
  for (const StatusEffect& e : *fx)
    if (e.timed && e.parent.empty() && e.key) orphan_keys[e.key] = {e.opcode, e.left};
  std::map<uint64_t, OrphanMap::Parent>& mine = m->given[id];
  std::map<uint64_t, OrphanMap::Parent> keep;
  const auto rec = m->recent.find(id);
  const bool have_rec = rec != m->recent.end() && recently(rec->second);
  const bool have_cast = !m->cast.res.empty() && recently(m->cast);
  m->pulses.erase(std::remove_if(m->pulses.begin(), m->pulses.end(), [now](const OrphanMap::Pulse& p) {
                    return now + kPauseBackTicks < p.last || now - p.last > kPulseMemoryTicks;
                  }), m->pulses.end());
  const auto pulse_of = [&](const StatusEffect& e) -> OrphanMap::Pulse* {
    if (e.opcode < 0 || e.left > kPulseTicks) return nullptr;
    for (OrphanMap::Pulse& p : m->pulses)
      if (p.op == e.opcode && std::abs(p.length - e.left) <= kPulseSlack &&
          (now - p.last <= kOrphanWindowTicks || !have_cast || m->cast.res == p.parent.res))  // else another spell's, just cast
        return &p;
    return nullptr;
  };
  auto& held = m->held[id];
  // Globe's pulses bring their spell's name. One that was never longer than this counts, not the last second of a long spell.
  std::map<uint64_t, std::pair<int32_t, int32_t>> named;
  auto& named_before = m->named[id];
  for (const StatusEffect& e : *fx) {
    if (!e.timed || e.parent.empty() || !e.key || e.parent_type != 1 || IsPresentationOpcode(e.opcode)) continue;
    const auto was = named_before.find(e.key);
    const bool same = was != named_before.end() && e.left <= was->second.second + 1 + back;
    if (!same && !had_look) continue;  // the first look: how long it was is not known
    const int32_t length = same ? was->second.first : e.left;
    named[e.key] = {length, e.left};
    if (length <= kHeldTicks && e.left > 0) held[e.parent] = {{e.parent, e.parent_type, e.parent_flags}, now + e.left + kPulseGapTicks};
  }
  named_before.swap(named);
  for (StatusEffect& e : *fx) {
    if (!e.timed || !e.parent.empty() || !e.key) continue;
    const auto it = mine.find(e.key);
    bool arrived = false;
    if (had_look) {
      const auto was = old->second.find(e.key);
      arrived = was == old->second.end() || !OrphanMap::Same(was->second.op, was->second.left, e, back);
    }
    OrphanMap::Parent p;
    if (it != mine.end() && OrphanMap::Same(it->second.op, it->second.left, e, back)) {
      p = it->second;
    } else if (const OrphanMap::Pulse* pulse = arrived ? pulse_of(e) : nullptr) {
      p = pulse->parent;
    } else if (arrived && have_rec && !(have_cast && m->cast.since > rec->second.since)) {
      p = rec->second;
    } else if (arrived && have_cast) {
      p = m->cast;
    } else {
      if (e.left >= 75 && !IsPresentationOpcode(e.opcode))
        m->unnamed += "op " + std::to_string(e.opcode) + ", " + (arrived ? "no spell on its way or cast" : had_look ? "there before" : last_look < 0 ? "first look"
                      : "the clock went back from " + std::to_string(last_look) + " to " + std::to_string(now)) + "; ";
      continue;
    }
    if (arrived && e.opcode >= 0 && e.left > 0 && e.left <= kPulseTicks && !pulse_of(e)) m->pulses.push_back({p, e.opcode, e.left, now});
    for (OrphanMap::Pulse& pulse : m->pulses)
      if (pulse.op == e.opcode && pulse.parent.res == p.res) {
        pulse.last = now;
        if (e.left > 0 && !IsPresentationOpcode(e.opcode)) held[p.res] = {p, now + e.left + kPulseGapTicks};
      }
    p.op = e.opcode, p.left = e.left;
    keep[e.key] = p;
    e.parent = p.res, e.parent_type = p.type, e.parent_flags = p.flags;
    e.orphan = true;
  }
  for (auto it = held.begin(); it != held.end();) {
    if (now >= it->second.until || it->second.until - now > kPulseTicks + kPulseGapTicks + kPauseBackTicks) {  // over, or the clock went back
      it = held.erase(it);
      continue;
    }
    if (hold) {
      const OrphanMap::Parent& p = it->second.parent;
      StatusEffect e;
      e.parent_type = p.type, e.parent = p.res, e.parent_flags = p.flags;
      e.left = kHeldTicks, e.timed = true, e.opcode = -2, e.orphan = true;
      fx->push_back(e);
    }
    ++it;
  }
  mine.swap(keep);  // effects that are gone forget their parent (their keys may be reused)
  m->orphans[id].swap(orphan_keys);
}

// Rounds left on an icon, rounded up. The engine's stamps leave a tick or two over whole rounds (Power Word, Blind: 110 s and
// one tick): that is gone as soon as its owner's turn starts, so it is no round of its own.
inline int RoundsShown(int32_t left, int round_ticks) {
  return left <= 0 ? 0 : std::max(static_cast<int>((int64_t(left) - 3 + round_ticks - 1) / round_ticks), 1);
}

struct StatusIcon {
  std::string parent;
  uint32_t parent_type = 0;
  int rounds = 0;      // rounds left, rounded up
  double share = 1.0;  // of its duration still to run
  bool debuff = false;
};

// Remembers how long each (creature, source) span was when first seen (its length at the cast); a recast restarts
// it. A recast is the time left going UP: in a turn-based fight the round clock holds effect time still while the
// world clock runs (left stays, now grows), so "now + left" grows every frame and must not count as a recast (it
// did: the drain frame refilled between turns and the length restarted from what was left).
struct StatusSpans {
  struct Span {
    int32_t last_left = -1;  // -1: not seen yet
    int32_t length = 1;
    bool own = false;  // a timed effect of its own of two rounds or more was there
  };
  std::map<std::pair<int32_t, std::string>, Span> spans;
  // a pause takes a tick or two off the clock: that is no recast
  static bool Recast(const Span& s, int32_t left) { return s.last_left < 0 || left > s.last_left + 1 + static_cast<int32_t>(kPauseBackTicks); }
};

constexpr uint32_t kHostileFlag = 0x400;
// Effects "until destroyed" (Armor's AC, op 375 type 7) run ~INT_MAX ticks: no countdown (rounds 0), a full frame.
// (left + round - 1) overflowed int32 and showed r-28633114.
constexpr int32_t kNoEndTicks = 15 * 60 * 60 * 24;  // a day of world time

inline std::vector<StatusIcon> CollectStatus(int32_t id, const std::vector<StatusEffect>& fx, int64_t now,
                                             int round_ticks, StatusSpans* spans, size_t max_icons) {
  struct Src {
    std::string res;
    uint32_t type = 0, flags = 0;
    int32_t left = 0;     // longest of its own timed effects
    int32_t attached = 0; // longest of its attached spell objects (opcode -1)
    int32_t orphan = 0;   // longest of its engine-built (parentless) timed effects
  };
  (void)now;  // spans follow the time left, not the world clock (frozen in a fight)
  std::vector<Src> src;
  if (round_ticks <= 0) round_ticks = 100;
  for (const StatusEffect& e : fx) {
    if (!e.timed || e.parent.empty() || (e.parent_type != 1 && e.parent_type != 2)) continue;
    // flashes, sounds: not a status. A quarter round, not half: Globe of Invulnerability's sphere re-applies
    // its 3 s (45 tick) protections while the caster stands in it.
    if (e.left < round_ticks / 4) continue;
    // a glow, colour pulse or sound only shows the spell: Blessing's glow (op 9, 32 s) outlasts its 30 s bless
    // and made the icon a round too long; a spell with nothing but such effects left has no status
    if (IsPresentationOpcode(e.opcode)) continue;
    auto it = std::find_if(src.begin(), src.end(), [&](const Src& s) { return s.res == e.parent; });
    if (it == src.end()) it = src.insert(src.end(), {e.parent, e.parent_type, e.parent_flags, 0, 0, 0});
    // An attached spell object counts only for a spell with no timed effect of its own: Friends' sparkle (its op
    // 369 visual, an attached object) outlived its CHR bonus by a round and held the icon (spell_follow, 2026-11-25);
    // Submerge the Will's and the shields' objects carry their spell when the effects are short re-applies.
    // Antimagic Shell's object re-applies 60-tick parentless resistances: those never decide against the object's own
    // 5 minutes (the icon showed r1 while they were up, r59 between; spell_follow -During, 2026-11-25).
    int32_t& slot = e.opcode == -1 ? it->attached : e.orphan ? it->orphan : it->left;
    slot = std::max(slot, e.left);
    it->flags |= e.parent_flags;
  }
  std::vector<StatusIcon> out;
  for (Src s : src) {
    if (spans) {
      // Friends' CHR bonus and its sparkle are rolled apart: once the bonus is over the icon goes, however long the sparkle
      // plays on (it jumped from r1 back to r2). Two rounds: a shield's short re-applied effects don't count.
      bool& own = spans->spans[{id, s.res}].own;
      if (s.left >= 2 * round_ticks) own = true;
      if (s.left <= 0 && s.orphan <= 0 && own) continue;
    }
    if (s.left <= 0) s.left = std::max(s.orphan, s.attached);
    StatusIcon icon;
    icon.parent = s.res;
    icon.parent_type = s.type;
    const bool no_end = s.left >= kNoEndTicks;
    icon.rounds = no_end ? 0 : RoundsShown(s.left, round_ticks);
    icon.debuff = (s.flags & kHostileFlag) != 0;
    if (spans) {
      auto& span = spans->spans[{id, s.res}];
      if (StatusSpans::Recast(span, s.left)) span.length = std::max<int32_t>(1, s.left);  // first / recast
      span.last_left = s.left;
      icon.share = no_end ? 1.0 : std::clamp(double(s.left) / double(span.length), 0.0, 1.0);
    }
    out.push_back(icon);
  }
  // debuffs first, then the ones running out soonest
  std::stable_sort(out.begin(), out.end(), [](const StatusIcon& a, const StatusIcon& b) {
    if (a.debuff != b.debuff) return a.debuff;
    return (a.rounds ? a.rounds : INT32_MAX) < (b.rounds ? b.rounds : INT32_MAX);  // no end: last
  });
  if (out.size() > max_icons) out.resize(max_icons);
  return out;
}

// The drained frame: up to five rectangles (x, y, w, h) covering `share` of the outline of the box
// (x, y, size, size), `thick` px wide, from the top centre counterclockwise (left along the top, down
// the left side, along the bottom, up the right side, back left to the centre).
struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
};
inline std::vector<Rect> DrainFrame(int x, int y, int size, int thick, double share) {
  std::vector<Rect> r;
  if (share <= 0 || size < 2 * thick) return r;
  share = std::min(share, 1.0);
  const int side = size - thick;           // each leg's length along the outline (corners counted once)
  const int perimeter = 4 * side;
  int left = static_cast<int>(share * perimeter + 0.5);
  const int half = side / 2;
  // leg 1: top, from the centre to the left corner
  int n = std::min(left, half);
  if (n > 0) r.push_back({x + half - n + thick / 2, y, n, thick});
  left -= n;
  // leg 2: left side, top to bottom
  n = std::min(left, side);
  if (n > 0) r.push_back({x, y, thick, std::min(size, n + thick)});
  left -= n;
  // leg 3: bottom, left to right
  n = std::min(left, side);
  if (n > 0) r.push_back({x, y + size - thick, std::min(size, n + thick), thick});
  left -= n;
  // leg 4: right side, bottom to top
  n = std::min(left, side);
  if (n > 0) r.push_back({x + size - thick, y + size - std::min(size, n + thick), thick, std::min(size, n + thick)});
  left -= n;
  // leg 5: top, from the right corner back to the centre
  n = std::min(left, side - half);
  if (n > 0) r.push_back({x + size - thick - n, y, n + thick, thick});
  return r;
}

// An icon of w x h fitted into a box of `box` px, aspect kept, centred: {x, y, w, h} offsets.
inline Rect FitIcon(int w, int h, int box) {
  if (w <= 0 || h <= 0) return {0, 0, box, box};
  const double s = std::min(double(box) / w, double(box) / h);
  const int fw = std::max(1, static_cast<int>(w * s + 0.5)), fh = std::max(1, static_cast<int>(h * s + 0.5));
  return {(box - fw) / 2, (box - fh) / 2, fw, fh};
}

}  // namespace pstf::tbc
