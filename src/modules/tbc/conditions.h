// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Conditions: what a creature's STATE bits say about it (Paralyzed, Unconscious, Stunned, ...), whatever put them there.
// The status icons (status.h) are per spell or item; a condition is the state itself, so a monster's touch, a trap or a
// script shows too. Read from the engine's own derived state, never worked out by us. Pure logic.
// PST:EE has one bit for both kinds of helplessness: CGameEffectSleep (op 39), CGameEffectHoldCreature (109),
// CGameEffectHoldCreatureSpell (185) and CGameEffectWebHold (157) all set STATE_HELPLESS 0x20 (lin 223AC0, 1F2A90,
// 1F2EF0, 1E2D40), so the running effect's opcode tells them apart.
#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/text_en.h"
#include "modules/tbc/status.h"

namespace pstf::tbc {

struct ConditionEffect {
  int opcode = -1;
  uint32_t type = 0;   // effect duration type: 4096 running timed, 6/7/8 (3/4/5) delayed, others no end
  int32_t left = 0;    // ticks to its end (type 4096)
  std::string parent;  // SPL/ITM resref
};
constexpr bool EffectRuns(uint32_t type) { return type < 3 || type > 8; }

// The one condition the engine announces itself: CGameEffectConfusion::ApplyEffect (lin 216A40, win 1401C4920) shows
// ENGINEST STRREF_GUI_FEEDBACK_CONFUSION "Confusion" over the creature, beside our "Confused".
constexpr int32_t kConfusionNoticeRef = 28081;
constexpr uint32_t kCondHelpless = 0x20, kCondDead = 0x800;
constexpr bool IsParalysisOpcode(int op) { return op == 109 || op == 157 || op == 175 || op == 185; }

// Litany of Curses (SPIN101): op 358 makes its victim go for Morte; beside it a 2 s stun (op 45), the moment it
// stands there hurt. That stun is part of the taunt and has no name of its own. Who saves is stunned and not taunted.
constexpr int kTauntOpcode = 358;

struct ConditionDef {
  const char* name;   // also the key
  int32_t name_ref;   // the game's own word (dialog.tlk, so it follows the language); -1: `name`
  uint32_t state;     // STATE.IDS bit; 0 = it has none, the running effect alone says it
  int ops[4];         // effects that set it, 0 = end
  const char* icon;   // spell whose icon stands for it; "" = the source's own icon
};
// In the order they are shown.
inline const std::vector<ConditionDef>& Conditions() {
  static const std::vector<ConditionDef> kDefs = {
      {"Paralyzed", -1, kCondHelpless, {109, 157, 175, 185}, "SPWI307"},  // Hold Undead
      {"Unconscious", 106753, kCondHelpless, {39}, "SPWI108"},            // Pacify
      {"Taunted", -1, 0, {kTauntOpcode}, ""},  // Morte's Litany of Curses
      {"Stunned", 59830, 0x8, {45, 210}, ""},
      {"Panic", 59826, 0x4, {24}, "SPWI213"},  // Horror
      {"Confused", 59853, 0x80000000u, {128}, "SPWI402"},
      {"Charmed", 59835, 0x2000, {5, 241}, ""},
      {"Berserk", 59825, 0x2, {3}, ""},
      {"Blinded", 59840, 0x40000, {74}, "SPWI115"},
      {"Silenced", 59834, 0x1000, {38}, ""},
      {"Poisoned", 59836, 0x4000, {25}, "SPWI201"},  // Adder's Kiss
      {"Diseased", 59841, 0x80000, {78}, ""},
      {"Feebleminded", 59842, 0x100000, {76}, ""},
      {"Slowed", -1, 0x10000, {40}, ""},
  };
  return kDefs;
}
// The name a status shows for a condition the game has no word of its own for (name_ref -1).
inline const char* ConditionLabel(const ConditionDef& d) {
  const std::string_view n = d.name;
  if (n == "Paralyzed") return Tx(T::cond_paralyzed);
  if (n == "Slowed") return Tx(T::cond_slowed);
  if (n == "Taunted") return Tx(T::cond_taunted);
  return d.name;
}
constexpr const char* kConditionIconSpell = "SPPR103";  // Curse: for a condition whose source has no icon either

struct Condition {
  const ConditionDef* def = nullptr;
  int32_t left = 0;                  // ticks to the end of its longest effect; 0 = no known end
  std::vector<std::string> sources;  // the spells and items it comes from
};

inline bool Causes(const ConditionDef& d, int opcode) {
  for (int op : d.ops)
    if (op && op == opcode) return true;
  return false;
}

// An effect that sets one of them (what the other PCs of a multiplayer game are told about: turn_sync.h NetStatus).
inline bool ConditionOpcode(int opcode) {
  for (const ConditionDef& d : Conditions())
    if (Causes(d, opcode)) return true;
  return false;
}

// The conditions of a creature. A state bit with no effect behind it (a script's, the creature's own) counts too, except
// that helplessness nobody can name is left out: lying bodies and statues are helpless by design.
inline std::vector<Condition> FindConditions(uint32_t state, const std::vector<ConditionEffect>& fx) {
  std::vector<Condition> out;
  if (state & kCondDead) return out;
  std::set<std::string> taunts;
  for (const ConditionEffect& e : fx)
    if (e.opcode == kTauntOpcode && EffectRuns(e.type) && !e.parent.empty()) taunts.insert(e.parent);
  for (const ConditionDef& d : Conditions()) {
    if (d.state && !(state & d.state)) continue;
    bool of_taunt = false;
    Condition c;
    c.def = &d;
    bool found = false, endless = false;
    for (const ConditionEffect& e : fx) {
      if (!EffectRuns(e.type) || !Causes(d, e.opcode)) continue;
      if (e.opcode == 45 && taunts.count(e.parent)) {
        of_taunt = true;
        continue;
      }
      found = true;
      if (e.type == 4096 && e.left < kNoEndTicks) c.left = std::max(c.left, e.left);
      else endless = true;
      if (!e.parent.empty() && std::find(c.sources.begin(), c.sources.end(), e.parent) == c.sources.end())
        c.sources.push_back(e.parent);
    }
    if ((d.state == kCondHelpless || !d.state || of_taunt) && !found) continue;
    if (endless) c.left = 0;
    out.push_back(std::move(c));
  }
  return out;
}

// Spells and items with a condition effect running on the creature: the condition's name says it, not theirs.
inline std::set<std::string> ConditionSources(const std::vector<ConditionEffect>& fx) {
  std::set<std::string> out;
  for (const ConditionEffect& e : fx) {
    if (e.parent.empty() || !EffectRuns(e.type)) continue;
    for (const ConditionDef& d : Conditions())
      if (Causes(d, e.opcode)) out.insert(e.parent);
  }
  return out;
}

// Paralyzed: the bit and a hold effect behind it (statusfx's yellow pulse).
inline bool IsParalyzed(uint32_t state, const std::vector<ConditionEffect>& fx) {
  for (const Condition& c : FindConditions(state, fx))
    if (IsParalysisOpcode(c.def->ops[0])) return true;
  return false;
}

// Unconscious (op 39) and not merely held: it lies down.
inline bool IsUnconscious(uint32_t state, const std::vector<ConditionEffect>& fx) {
  for (const Condition& c : FindConditions(state, fx))
    if (c.def->ops[0] == 39) return true;
  return false;
}

// What starts and ends on the creatures looked at (4 times a second), as the combat text says it.
struct StatusEvent {
  bool on = false;
  std::string key, label;
};
// The sounds of one look at everybody ([sound] wear_off, paralyze): one each, however many creatures it happened to.
struct StatusSounds {
  bool wore_off = false, paralyzed = false;
  void Add(const StatusEvent& e) {
    if (!e.on) wore_off = true;
    else if (e.key == "#Paralyzed") paralyzed = true;
  }
};
constexpr uint32_t kWearOffGapMs = 1000;  // a spell's icon goes one look before its condition does: heard once
class StatusWatch {
 public:
  static constexpr int64_t kSettleTicks = 15;  // a creature just met: what it has was there before (effects need a tick to count)
  static constexpr int kGoneLooks = 2;         // a condition (key "#...") gone this many looks in a row has ended: an area
                                               // effect re-applies itself; a spell's icon is gone at the first look

  // have: key -> label of what the creature has now; quiet: keys never announced (their condition says it).
  std::vector<StatusEvent> Step(int32_t id, int64_t now, const std::map<std::string, std::string>& have,
                                const std::set<std::string>& quiet) {
    std::vector<StatusEvent> out;
    auto at = who_.find(id);
    if (at == who_.end() || now + kPauseBackTicks < at->second.last) {  // new, or the clock went back (a game was loaded)
      Who w;
      w.first = now;
      at = who_.insert_or_assign(id, std::move(w)).first;
    }
    Who& w = at->second;
    w.last = now;
    w.seen = true;
    const bool settle = now - w.first < kSettleTicks;
    for (const auto& [key, label] : have) {
      const auto it = w.has.find(key);
      if (it != w.has.end()) {
        it->second.gone = 0;
        continue;
      }
      const bool said = !quiet.count(key);
      const bool shown = Shown(w, label);  // a second spell of the same name (a spell and its sub-spell): said once
      w.has[key] = {label, said, 0};
      if (said && !shown && !settle) out.push_back({true, key, label});
    }
    for (auto it = w.has.begin(); it != w.has.end();) {
      if (have.count(it->first) || (!settle && it->first[0] == '#' && ++it->second.gone < kGoneLooks)) {
        ++it;
        continue;
      }
      const std::string key = it->first;
      const Has gone = it->second;
      it = w.has.erase(it);
      if (gone.said && !settle && !Shown(w, gone.label)) out.push_back({false, key, gone.label});  // the last of that name
    }
    return out;
  }
  // After a round of Steps: creatures not looked at (dead, gone, out of sight) are forgotten.
  void EndLook() {
    for (auto it = who_.begin(); it != who_.end();) {
      if (!it->second.seen) {
        it = who_.erase(it);
      } else {
        it->second.seen = false;
        ++it;
      }
    }
  }

 private:
  struct Has {
    std::string label;
    bool said = true;
    int gone = 0;
  };
  struct Who {
    int64_t first = 0, last = 0;
    bool seen = false;
    std::map<std::string, Has> has;
  };
  static bool Shown(const Who& w, const std::string& label) {
    for (const auto& [key, has] : w.has)
      if (has.said && has.label == label) return true;
    return false;
  }
  std::map<int32_t, Who> who_;
};

}  // namespace pstf::tbc
