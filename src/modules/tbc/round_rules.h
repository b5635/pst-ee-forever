// SPDX-License-Identifier: GPL-2.0-or-later
// Turn-based effect timing rules (pure, unit-tested).
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace pstf::tbc {

constexpr int32_t kRoundTicks5s = 75;  // 5 game seconds x 15 ticks: one combat round of effect time

// A delayed effect (duration types 6/7/8) seen for the first time with `left` ticks to its onset:
//   - on a 5-second step (75, 150, ...: PST's own damage-over-time series, e.g. Adder's Kiss' later
//     hits) it is round-clocked: it lands at the start of the victim's turn that many rounds on;
//   - otherwise, if it is less than a round and a half away (Cone of Cold's 100-tick onset, a
//     projectile's impact), it is the spell resolving: it runs on world time now and the caster's turn
//     waits for it.
inline bool OnFiveSecondStep(int32_t left) {
  const int32_t m = left % kRoundTicks5s;
  return m <= 3 || m >= kRoundTicks5s - 3;  // a tick or two may pass before we see it
}
// A new persistent effect may run its first pulse in the turn it was added only when it is on the creature
// taking that turn (Prayer's aura on its caster): an effect landing on another creature waits for that
// creature's turn (D2, Acid Storm's poison on the thug). The cloud re-adds the poison in the victim's turn.
inline bool FirstPulseNow(bool fresh, int32_t owner, int32_t current) {
  return fresh && owner == current;
}
inline bool OnsetResolvesNow(int32_t left) {
  // A few ticks away is now (Adder's Kiss' op374 casting feature sits 3 ticks out: the old
  // "within 3 of a 75-tick step" test read it as step 0 and deferred the spell a round).
  if (left <= 3) return true;
  if (left >= kRoundTicks5s + kRoundTicks5s / 2) return false;
  return !OnFiveSecondStep(left);
}

// PST:EE opcodes that only show or play something (glows, colour changes and pulses, sounds, BAM/VVC plays, the
// animation override of 138, the camera move 347, the screen tint 353): a delayed one of these is presentation and
// plays on world time, never deferred to a later turn (Aid's sparkle SP21SAID from the Whispering Flask is op369
// with a 5-second delay); none of them is a status (Black-Barbed Shield's 3 s tint is no icon round).
inline bool IsPresentationOpcode(int op) {
  switch (op) {
    case 7: case 8: case 9: case 50: case 51: case 52: case 61: case 138: case 140: case 141: case 174: case 215:
    case 347: case 353:
    case 369: case 370: case 371: case 372: case 373:
      return true;
    default:
      return false;
  }
}

// combat.h OnsetFn: 0 = round-clocked, 1 = the spell resolving now, 2 = presentation (world time).
inline int OnsetKind(int32_t left, int opcode) {
  if (IsPresentationOpcode(opcode)) return 2;
  return OnsetResolvesNow(left) ? 1 : 0;
}

// Delayed effects that arrived together (one ShiftEffectClock pass, one creature), each with its OnsetKind.
// A round-clocked one (kind 0, on a 75-tick step) that lands within kOnsetSync ticks of a sibling from the
// same source that plays or resolves now is the spell's own impact timed to its visuals, not a damage-over-time
// step: it resolves now too (Stygian Ice Storm: op12 8d8 at 75 ticks, its ice drop op373 at 65, shake op269 and
// sound op174 at 70; deferred a round it looked like the storm did no damage). A series (the same opcode at
// another step from the same source, Adder's Kiss' later hits) stays round-clocked.
// A hit off the 5-second steps that continues a series resolving now (the same opcode from the same source within
// half a round of a hit that resolves now) is that impact spread over the animation, not a later round: Desert
// Hell's op12 hits at 30/60/90/120 ticks; 120 alone is past a round and a half and would land a round late.
struct OnsetSeen {
  int32_t left;     // ticks to the onset
  int opcode;
  uint64_t source;  // parent resref bytes (0 = unknown: all of the pass count as one source)
  int kind;         // in: OnsetKind; out: synced
};
constexpr int32_t kOnsetSync = 12;
inline void SyncSpellOnsets(OnsetSeen* v, int n) {
  for (int i = 0; i < n; ++i) {
    if (v[i].kind != 0) continue;
    bool series = false, synced = false;
    for (int j = 0; j < n; ++j) {
      if (j == i || v[j].source != v[i].source) continue;
      const int32_t d = std::abs(v[j].left - v[i].left);
      if (v[j].opcode == v[i].opcode && d >= kRoundTicks5s - 3) series = true;
      if (OnsetKind(v[j].left, v[j].opcode) != 0 && d <= kOnsetSync) synced = true;
    }
    if (synced && !series) v[i].kind = 1;
  }
  for (bool changed = true; changed;) {
    changed = false;
    for (int i = 0; i < n; ++i) {
      if (v[i].kind != 0 || OnFiveSecondStep(v[i].left)) continue;
      for (int j = 0; j < n; ++j) {
        if (j == i || v[j].kind != 1 || v[j].source != v[i].source || v[j].opcode != v[i].opcode) continue;
        if (std::abs(v[j].left - v[i].left) > kRoundTicks5s / 2) continue;
        v[i].kind = 1, changed = true;
        break;
      }
    }
  }
}

// A creature that cannot act loses its turn at once (after its round clock stepped: a sleep that ends at this turn
// start does not cost it): STATE.IDS sleeping 0x1 (Sleep, Blacksphere op 39), stunned 0x8 (op 45), helpless 0x20
// (paralysed op 109: Chromatic Orb, Pacify, Cone of Cold; held op 185), frozen 0x40, stone 0x80. Without this the turn
// ran out the AI's idle wait, and a party member's turn waited for an End Turn the player had to find. Panic,
// confusion and berserk act on their own (the engine's AI moves them) and keep their turn; dead is not a turn.
constexpr uint32_t kLoseTurnStates = 0x1 | 0x8 | 0x20 | 0x40 | 0x80;
inline bool LosesTurn(int64_t state) {
  return state >= 0 && (static_cast<uint32_t>(state) & 0x800) == 0 && (static_cast<uint32_t>(state) & kLoseTurnStates) != 0;
}

// An attached spell object's pulse countdown (kinds 8 and 0xD, symbols.h kOffAttachedPulse) on the round clock. The
// engine counts it down by one per owner update and acts at 0; the clock shift gives the frame's world ticks back
// (frozen; at 1 it never reaches the 0 the engine checks first), the turn-start step (ticks < 0) takes a round off,
// to 0 at the least: the next update acts, then the engine resets it to ROUND_LENGTH. So once per owner round.
// A due pulse (0) stays due through the shift: the step set it in our frame hook, the same frame's shift ran after it
// and the engine's next update saw 1 (no burn after the first one; spell_follow SPWI902, 2026-11-25). Frozen at its
// reset value, a counter never drifts down to 0 by itself.
inline uint16_t PulseAfterShift(uint16_t counter, int32_t ticks) {
  if (counter == 0 && ticks > 0) return 0;
  const int32_t v = static_cast<int32_t>(counter) + ticks;
  return static_cast<uint16_t>(v < 0 ? 0 : v > 0x7FFF ? 0x7FFF : v);
}

// The "turn lost" check waits kTicks world ticks after the turn start: the round clock's step runs a sleep or a
// paralysis out (Blacksphere's 150 ticks, Cone of Cold's 105: gone at the owner's 2nd turn start), but the engine
// drops the expired effect and clears its STATE bit only on the creature's next update (ForceEffects); read at once,
// the stale bit cost a 2-round disable a 3rd turn. Due() is true once, on the first tick at or after kTicks.
struct LoseTurnCheck {
  static constexpr uint32_t kTicks = 2;
  bool armed = false;
  uint32_t waited = 0;
  void Start() { armed = true, waited = 0; }
  void Stop() { armed = false; }
  bool Due(uint32_t dt) {
    if (!armed) return false;
    waited += dt;
    if (waited < kTicks) return false;
    armed = false;
    return true;
  }
};

// Panic 0x4 (Horror, op 24), berserk 0x2 and confusion 0x80000000 (op 128): the engine's own AI picks what the
// creature does on its turn (flee, attack anyone, wander or stand). Our turn layer must not order anything for it:
// no "idle: attack the nearest party member" nudge (a confused thug attacked the party every turn of Confusion),
// no directed-AI maneuver on top of the engine's choice.
constexpr uint32_t kEngineDrivenStates = 0x2 | 0x4 | 0x80000000u;
inline bool EngineDrivesAi(int64_t state) {
  return state >= 0 && (static_cast<uint32_t>(state) & kEngineDrivenStates) != 0;
}

// Confusion in a turn ([tbc] confusion_turns). In real time the engine rolls a d10 for a confused creature once every 5 s
// (75 of its own AI ticks): stand, attack anyone, or wander off. Those ticks run only in its turns, so most turns had no
// roll (a thug stood there turn after turn) and a long one had two. A round is those 5 s: one roll per turn, once the
// turn-start step is applied (LoseTurnCheck: a confusion that ends now is not rolled for). An action already taken this
// turn (confused in the middle of it) = no roll before its next turn.
constexpr uint32_t kStateConfusedBit = 0x80000000u;
inline bool IsConfused(int64_t state) {
  return state >= 0 && (static_cast<uint32_t>(state) & kStateConfusedBit) != 0 && (static_cast<uint32_t>(state) & 0x800) == 0;
}
inline bool ConfusionRollDue(bool rolled, bool action_used, uint32_t turn_ticks) {
  return !rolled && !action_used && turn_ticks >= LoseTurnCheck::kTicks;
}
// Whose hand is on a party member's turn: the player's, unless party AI is on or it is confused (the engine unselects a
// confused creature and takes no orders for it).
constexpr bool PlayerCommands(bool party_member, bool auto_party, bool confused) {
  return party_member && !auto_party && !confused;
}

// The delayed effects already classified (OnsetKind / SyncSpellOnsets), by effect address. An entry lives only
// while its effect is still pending on its owner: the engine frees effects and reuses their memory, and a stale
// entry gave a new effect the old one's kind (Submerge the Will's 29-tick shield was round-clocked to its caster's
// next turn: tbc_decay.lua). Known() also checks opcode and source, for a reuse within one pass.
struct OnsetBook {
  struct Entry {
    int kind = 0;
    int32_t owner = -1;
    int opcode = -1;
    uint64_t source = 0;
  };
  std::map<uint64_t, Entry> e;
  // the effect at `addr` was classified as this one; a different effect there forgets the old entry
  bool Known(uint64_t addr, int32_t owner, int opcode, uint64_t source) {
    const auto it = e.find(addr);
    if (it == e.end()) return false;
    if (it->second.owner == owner && it->second.opcode == opcode && it->second.source == source) return true;
    e.erase(it);
    return false;
  }
  void Add(uint64_t addr, int kind, int32_t owner, int opcode, uint64_t source) { e[addr] = {kind, owner, opcode, source}; }
  // the owner's delayed effects now (sorted or not): its other entries ran or were removed
  void Prune(int32_t owner, const uint64_t* pending, int n) {
    for (auto it = e.begin(); it != e.end();) {
      bool live = false;
      for (int i = 0; i < n && !live; ++i) live = pending[i] == it->first;
      if (it->second.owner == owner && !live) it = e.erase(it);
      else ++it;
    }
  }
  int Kind(uint64_t addr) const {  // -1 unknown
    const auto it = e.find(addr);
    return it == e.end() ? -1 : it->second.kind;
  }
  void Clear() { e.clear(); }
};

// Pictures, glows and tints that last less than a round (the Bone Charm's sparkle: op 369, 1 s) are a moment of the item or
// spell that made them, no duration: they run out on world time. On the round clock their end was pushed on every tick,
// so they looped until their owner's next turn. Decided once, at first sight (by address, as OnsetBook), with the ticks
// they have left then: a longer one stays on the round clock, also in its last round.
inline bool IsMomentPicture(int32_t left) { return left < kRoundTicks5s - 3; }
struct MomentBook {
  struct Entry {
    int32_t owner = -1;
    bool moment = false;
    uint32_t end = 0;  // its end stamp, which nothing moves: another one there = something new at that address
  };
  std::map<uint64_t, Entry> e;
  // -> it runs on world time. *fresh: seen for the first time.
  bool Moment(uint64_t addr, int32_t owner, uint32_t end, int32_t left, bool* fresh = nullptr) {
    const auto it = e.find(addr);
    const bool known = it != e.end() && it->second.owner == owner && (!it->second.moment || it->second.end == end);
    if (fresh) *fresh = !known;
    if (known) return it->second.moment;
    const bool m = IsMomentPicture(left);
    e[addr] = {owner, m, end};
    return m;
  }
  // the owner's pictures now: its other entries are gone, their memory may be used again
  void Prune(int32_t owner, const std::vector<uint64_t>& live) {
    for (auto it = e.begin(); it != e.end();) {
      if (it->second.owner == owner && std::find(live.begin(), live.end(), it->first) == live.end()) it = e.erase(it);
      else ++it;
    }
  }
  void Clear() { e.clear(); }
};

// The casting aura: after a cast starts, CGameSprite::DoAction counts the caster's AI ticks (lin 4A26A0 l.39-52,
// win 1404079D0: word +0x46A8) and clears it (-1) at ROUND_LENGTH unless a cast still runs (+0x46B0); SpellPST
// refuses a new spell while the counter is >= 0. In a fight the caster's AI runs on its own turns only, so the
// round clock steps the counter by the round that passed between its turns, as it steps effects.
inline int16_t StepCastAura(int16_t counter, uint32_t ticks, uint32_t round_length, bool casting) {
  if (counter < 0) return counter;  // -1: aura clean (-2.. unused)
  const uint32_t c = static_cast<uint32_t>(counter) + ticks;
  if (c >= round_length && !casting) return -1;
  return static_cast<int16_t>(c > 0x7FFF ? 0x7FFF : c);
}

// Script timers (StartTimer / StartRandomTimer, TimerActive) count down one second per 15 of the creature's own AI
// updates (CGameAIBase::CheckTimers from ProcessAI), so in a fight they ran only during its turn: the Transcendent
// One's StartTimer(2,30) lasted 11 of its turns instead of 6 rounds. Each round gives every combatant one round of
// timer time, as it gives effects: what its own turn did not run (round_ticks - own_ticks) is owed and paid at its
// next turn start in whole seconds (CheckTimers(seconds)), the rest carried. own_ticks counts only while its AI ran: after
// a cast it stands frozen until the spell has landed, and a 3 s spell timer was still running at its next turn.
struct TimerClock {
  uint32_t debt = 0;  // ticks owed, < 15 after a payment
  int Owe(uint32_t round_ticks, uint32_t own_ticks) {
    if (round_ticks > own_ticks) debt += round_ticks - own_ticks;
    const int s = static_cast<int>(debt / 15);
    debt -= static_cast<uint32_t>(s) * 15;
    return s;
  }
};

// A fight in which nobody can reach anybody (a foe behind a wall or on ground the search map closes, an order
// the engine drops at once) would hold turn-based forever: real time stands the same way, so after `limit`
// whole rounds in which no combatant walked, swung, cast, or lost or gained HP and nobody joined or left,
// the fight ends and real time goes on. Turn() is called at each turn end; Round() after it, with the round
// the next turn belongs to: true = end the fight.
struct Stalemate {
  uint32_t round = 0;   // round being watched (0 = none yet)
  uint32_t quiet = 0;   // whole quiet rounds in a row
  bool busy = false;    // something happened in the watched round
  int64_t last_hp = -1; // HP total and combatant count at the last turn end
  uint32_t last_n = 0;
  void Turn(bool walked, bool swung, bool cast, int64_t hp_total, uint32_t n) {
    if (walked || swung || cast || (last_hp >= 0 && (hp_total != last_hp || n != last_n))) busy = true;
    last_hp = hp_total;
    last_n = n;
  }
  bool Round(uint32_t r, uint32_t limit) {
    if (r != round) {
      if (round) quiet = busy ? 0 : quiet + 1;
      busy = false;
      round = r;
    }
    return limit && quiet >= limit;
  }
};

// After a stalemate the same creatures would start a new fight at once (they are still in range): a new fight
// waits until something changed: a creature of the would-be fight not in the stalemate, an HP change, or one
// moved more than kMovePx from where it stood.
// Did the world clock going from `last` to `now` mean a game was loaded? CTimerWorld::StopTime takes one tick off the
// clock every time it runs (lin 346150 `*this = v1 - 1`, win 1402B33C0): pausing, a spell description opened from the
// hotbar, a dialogue. That must not end the fight.
constexpr uint32_t kPauseBackTicks = 8;
inline bool ClockSaysLoaded(uint32_t last, uint32_t now, bool guest = false) {
  // In another player's game the host sets our clock now and then, back too (29 ticks seen): that is no load.
  return !guest && now < last && last - now > kPauseBackTicks;
}

struct StaleHold {
  struct At { int32_t id; int x, y, hp; };
  static constexpr int kMovePx = 32;  // two search-map cells across
  std::vector<At> at;                 // empty = no hold
  bool Holds(const std::vector<At>& now) const {
    if (at.empty() || now.empty()) return false;
    for (const auto& n : now) {
      bool same = false;
      for (const auto& a : at)
        if (a.id == n.id) {
          same = a.hp == n.hp && std::abs(a.x - n.x) <= kMovePx && std::abs(a.y - n.y) <= kMovePx;
          break;
        }
      if (!same) return false;
    }
    return true;
  }
};

// Lingering spells (area clouds, Swarm Curse) pulse on a tick countdown once they have landed. Each
// gets one round of ticks per round of its caster: kFirst from landing (the first pulse belongs to the
// round it was cast in), then kRound from the start of each of the caster's turns. Swarm Curse pulses
// every 75 ticks of its counter, so every 75-tick window holds exactly one pulse (120 gave two).
struct PulseBudget {
  static constexpr int32_t kFirst = kRoundTicks5s, kRound = kRoundTicks5s;  // any 75 ticks hold exactly one swarm pulse
  std::map<int32_t, int32_t> left;  // projectile id -> AIUpdate ticks it may still run this round
  bool Run(int32_t proj) {
    auto it = left.try_emplace(proj, kFirst).first;
    if (it->second <= 0) return false;
    --it->second;
    return true;
  }
  bool Spent(int32_t proj) const {
    const auto it = left.find(proj);
    return it != left.end() && it->second <= 0;
  }
  void NewRound(int32_t proj) { left[proj] = kRound; }
  void Clear() { left.clear(); }
};

// Swarm Curse after its last pulse: its duration counter has run out (one pulse every 75 ticks, on the update that steps
// the counter to a multiple of 75: 225 -> pulses at 150, 75 and 0, three in 15 s). The round's 75 pulse ticks end on
// that last pulse, and what is left (the insects flying off) waited a whole round for its caster's next turn. It is only
// something to look at, so it runs on world time (ProjectilePace below). The counter's offset is one of two places
// (symbols.h kSwarmLeftAt); a place is believed only once it went down by exactly one on kTrust updates in a row
// (updates the gate skipped do not count), and a swarm it found over stays over.
struct SwarmEnd {
  static constexpr int kFields = 2, kTrust = 3;
  struct Watch {
    int16_t last[kFields] = {};
    int streak[kFields] = {};
    bool seen = false, ran = false;
    int over = -1;  // the place that showed it over
  };
  std::map<int32_t, Watch> swarms;  // projectile id
  // Before an update of a landed swarm, with the values at both places now. -> the place that shows its counter has run
  // out, -1 while it still pulses.
  int Over(int32_t proj, const int16_t* now) {
    Watch& w = swarms[proj];
    if (w.over >= 0) return w.over;
    for (int i = 0; i < kFields; ++i) {
      if (w.seen && w.ran) w.streak[i] = now[i] == static_cast<int16_t>(w.last[i] - 1) ? w.streak[i] + 1 : 0;
      else if (w.seen && now[i] != w.last[i]) w.streak[i] = 0;  // moved while it did not run: not its counter
      w.last[i] = now[i];
      if (w.over < 0 && w.streak[i] >= kTrust && now[i] <= 0) w.over = i;
    }
    w.seen = true;
    return w.over;
  }
  // Whether the update just asked about ran (only swarms seen by Over are kept).
  void Ran(int32_t proj, bool ran) {
    const auto it = swarms.find(proj);
    if (it != swarms.end()) it->second.ran = ran;
  }
  void Clear() { swarms.clear(); }
};

// Shroud of Shadows (SPWI408, CPsSpellShroudOfShadows, projectile 229) is a projectile that stays on its caster for its
// whole time and keeps its AC bonus up (5-20 s + 10 s in real time). Counted as one in the air, it held its caster's turn
// while it played out its whole time in world time (up to the 300-tick cap), so it ended long before the AC did, or was
// cut by the cap and finished in a later turn. Now it gets a round of ticks per caster round like the effects, in any turn.
inline bool StaysOnCaster(const std::string& spell) { return spell == "SPWI408"; }

// Plan D1: an effect of N rounds that lands on a creature while it is not its turn covers N of its own turns; its
// first turn start steps nothing. `out_of_turn` is the module's decision (in a fight, the target is not acting).
// Only the absolute timed rule effects (type 4096, not a presentation opcode) with time left take it; a delayed
// effect (6..8) lands later, and a 0-round record is already over.
inline bool EffectCoversFirstTurn(bool out_of_turn, uint32_t type, int32_t left, bool presentation) {
  return out_of_turn && type == 4096 && left > 0 && !presentation;
}

// Plan D1, second half: the engine's spell timer starts at the cast (Halo's op 0 was 4125 of 4200 at the
// target's first turn, F-25); m_durationTemp keeps the full N. At that first turn restore N, so the effect
// covers N of its own turns as well as skipping the first step.
inline int32_t EffectFirstTurnTicks(int32_t original, int32_t left) {
  return original > 0 && left > 0 && original > left ? original : left;
}

// Plan D2: Swarm Curse's counter is 225 (3 hits) at level 20; its hit counter is moved by 75 at each victim turn
// start. Round the landing value up to the next 75 so the number of hits matches real time, then step down.
inline int SwarmLandTicks(int counter) { return counter > 0 ? (counter + 74) / 75 * 75 : 0; }
inline int SwarmPulseNext(int remaining) { return remaining >= 75 ? (remaining / 75 - 1) * 75 : 0; }

// Whether a combatant's projectile moves this tick. It moves in its caster's turn (a landed cloud or swarm only
// while this round's pulse ticks last). One born outside its caster's turn (already flying when the fight began:
// Ignus' fire that started the fight; or an attack of opportunity's) flies on and lands: held in mid-air until
// its caster's turn, it hung there and hit a whole round late. A lingering one whose pulses are over (SwarmEnd, or it
// no longer counts as landed) only flies off: world time. One that stays on its caster (StaysOnCaster) runs this round's
// ticks in anyone's turn and holds no turn.
struct ProjectilePace {
  std::map<int32_t, bool> free;     // projectile id -> born outside its caster's turn
  std::map<int32_t, bool> landed;   // projectile id -> lingered once
  std::map<int32_t, int32_t> auras;  // projectile id -> its caster (StaysOnCaster)
  bool Known(int32_t proj) const { return free.count(proj) != 0 || auras.count(proj) != 0; }
  void Aura(int32_t proj, int32_t caster) { auras[proj] = caster; }
  bool IsAura(int32_t proj) const { return auras.count(proj) != 0; }
  std::vector<int32_t> AurasOf(int32_t caster) const {
    std::vector<int32_t> v;
    for (const auto& [p, c] : auras)
      if (c == caster) v.push_back(p);
    return v;
  }
  bool Runs(int32_t caster, int32_t proj, int32_t current, bool lingers, PulseBudget* pulses) {
    if (auras.count(proj)) return pulses->Run(proj);
    const bool born_free = free.try_emplace(proj, caster != current).first->second;
    if (lingers) landed[proj] = true;
    else if (landed.count(proj)) return true;  // its pulses are over: the flight off is only a look
    if (born_free && !lingers) return true;
    if (caster != current) return false;
    return !lingers || pulses->Run(proj);
  }
  void Clear() { free.clear(), landed.clear(), auras.clear(); }
};

// Ice Knives that missed and lie on the ground ([tbc] ice_knife). Out of a fight one lies for 5 seconds; in a fight for one
// round: it melts when its caster's next turn starts, however long the turns in between take. Until then whoever comes
// near sets it off, in anybody's turn. The engine's own time (3 s per caster level) is only how long the cold's penalty to
// hit lasts, so that number keeps running as the engine has it, and stands still in a fight like every other effect.
struct MissedKnives {
  static constexpr int32_t kGroundTicks = kRoundTicks5s;
  struct Knife {
    int32_t caster = -1;
    uint32_t last = 0;       // world tick of its last update
    int32_t lain = 0;        // ticks on the ground out of a fight
    int32_t left = 0;        // the engine's ticks still to go
    bool round_over = false;  // its caster's next turn has started
    bool melted = false;
  };
  std::map<int32_t, Knife> knives;  // projectile id
  // Not updated for this long, or a clock that went back further: its area or its game is gone (ids are used again).
  static constexpr int32_t kStaleTicks = 150;
  static bool Stale(const Knife& k, uint32_t now) {
    const int32_t d = static_cast<int32_t>(now - k.last);
    return d > kStaleTicks || d < -kStaleTicks;
  }
  // One update. `in_fight`: its caster takes turns now. `left`: the engine's ticks to go, in and out; 0 = melt now.
  // Returns true for a knife not seen before.
  bool Tick(int32_t id, int32_t caster, bool on_ground, bool in_fight, uint32_t now, int32_t* left) {
    for (auto i = knives.begin(); i != knives.end();) i = Stale(i->second, now) ? knives.erase(i) : std::next(i);
    const auto [it, fresh] = knives.try_emplace(id);
    Knife& k = it->second;
    const int32_t dt = fresh || now < k.last ? 0 : static_cast<int32_t>(now - k.last);
    if (fresh) k.caster = caster, k.left = *left;
    k.last = now;
    if (!in_fight) {
      k.left = std::max(k.left - dt, 1);
      if (on_ground) k.lain += dt;
    }
    k.melted = on_ground && (k.round_over || k.lain >= kGroundTicks);
    *left = k.melted ? 0 : k.left;
    return fresh;
  }
  int CasterTurn(int32_t caster) {  // -> how many of its knives melt now
    int n = 0;
    for (auto& [id, k] : knives)
      if (k.caster == caster && !k.round_over) k.round_over = true, ++n;
    return n;
  }
};

}  // namespace pstf::tbc
