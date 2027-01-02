// SPDX-License-Identifier: GPL-2.0-or-later
// Turn-based fights in a multiplayer game: what the copies of the game tell each other (pure; the engine side is
// engine/net_link.*, the wiring in tbc_module.cpp).
//
// The engine runs every creature on one PC only, its owner's: scripts, orders, effects and swings. The turn order lives on
// the host's PC. So the host sends the order (Snapshot) and each creature's turn runs where the creature runs; a guest's
// own creature ends its turn with EndTurn. Creatures are named by the engine's network id (owner + object number there),
// the same on every PC, never by the local object id.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/net_msg.h"

namespace pstf::tbc {

using namespace net;

constexpr size_t kNetMaxList = 200;   // combatants in one snapshot

// --- messages ------------------------------------------------------------------------------------------
struct NetCombatant {
  NetId id;
  bool hostile = false, done = false, started = false, player = false;
  int roll = 0, initiative = 0;
  uint32_t own_rounds = 0, first_round = 0;
  int32_t swarm = 0;
};
// The host's whole turn state; sent when it changes and every kSnapshotMs (who joins or missed one is right again).
struct NetSnapshot {
  bool turn_based = true, running = false;
  uint32_t fight = 0, round = 0;
  // the host's rules count for everybody
  uint32_t move_feet = 31, effect_ticks = 75;
  bool maneuvers = true, opportunity = true, run = true;
  std::string why;  // why the last fight ended (log)
  std::vector<NetCombatant> who;
  std::vector<NetId> acting;

  std::string Pack() const {
    NetWriter w(NetMsg::Snapshot);
    w.U8((turn_based ? 1 : 0) | (running ? 2 : 0) | (maneuvers ? 4 : 0) | (opportunity ? 8 : 0) | (run ? 16 : 0));
    w.U32(fight), w.U32(round), w.U16(move_feet), w.U16(effect_ticks);
    w.Str(why);
    const size_t n = who.size() < kNetMaxList ? who.size() : kNetMaxList;
    w.U8(static_cast<uint32_t>(n));
    for (size_t i = 0; i < n; ++i) {
      const NetCombatant& c = who[i];
      w.Id(c.id);
      w.U8((c.hostile ? 1 : 0) | (c.done ? 2 : 0) | (c.started ? 4 : 0) | (c.player ? 8 : 0));
      w.U8(static_cast<uint32_t>(c.roll));
      w.I32(c.initiative);
      w.U32(c.own_rounds), w.U32(c.first_round), w.I32(c.swarm);
    }
    const size_t a = acting.size() < kNetMaxList ? acting.size() : kNetMaxList;
    w.U8(static_cast<uint32_t>(a));
    for (size_t i = 0; i < a; ++i) w.Id(acting[i]);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    const uint32_t f = r.U8();
    turn_based = f & 1, running = f & 2, maneuvers = f & 4, opportunity = f & 8, run = f & 16;
    fight = r.U32(), round = r.U32(), move_feet = r.U16(), effect_ticks = r.U16();
    why = r.Str();
    who.assign(r.U8(), {});
    for (NetCombatant& c : who) {
      c.id = r.Id();
      const uint32_t k = r.U8();
      c.hostile = k & 1, c.done = k & 2, c.started = k & 4, c.player = k & 8;
      c.roll = static_cast<int>(r.U8());
      c.initiative = r.I32();
      c.own_rounds = r.U32(), c.first_round = r.U32(), c.swarm = r.I32();
    }
    acting.assign(r.U8(), {});
    for (NetId& a : acting) a = r.Id();
    return r.Done() && move_feet > 0 && effect_ticks > 0;
  }
};

// The owner to the host: this creature's turn is over. Fight and round make a late or repeated one harmless.
struct NetEndTurn {
  uint32_t fight = 0, round = 0;
  NetId id;
  bool walked = false, swung = false, cast = false;  // for the host's stalemate count
  std::string Pack() const {
    NetWriter w(NetMsg::EndTurn);
    w.U32(fight), w.U32(round), w.Id(id);
    w.U8((walked ? 1 : 0) | (swung ? 2 : 0) | (cast ? 4 : 0));
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    fight = r.U32(), round = r.U32(), id = r.Id();
    const uint32_t f = r.U8();
    walked = f & 1, swung = f & 2, cast = f & 4;
    return r.Done();
  }
};
inline bool EndTurnCounts(const NetEndTurn& e, bool running, uint32_t fight, uint32_t round, bool acting) {
  return running && acting && e.fight == fight && e.round == round;
}

// The owner to everyone: what the creature whose turn it is has left (their movement bar and action icons).
struct NetBudget {
  NetId id;
  uint32_t move_dft = 0, max_dft = 0;  // tenths of a foot
  bool action_used = false, acting = false;
  int want_swings = 0, swings = 0;
  bool operator==(const NetBudget& o) const {
    return id == o.id && move_dft == o.move_dft && max_dft == o.max_dft && action_used == o.action_used &&
           acting == o.acting && want_swings == o.want_swings && swings == o.swings;
  }
  std::string Pack() const {
    NetWriter w(NetMsg::Budget);
    w.Id(id), w.U16(move_dft), w.U16(max_dft);
    w.U8((action_used ? 1 : 0) | (acting ? 2 : 0));
    w.U8(static_cast<uint32_t>(want_swings)), w.U8(static_cast<uint32_t>(swings));
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    id = r.Id(), move_dft = r.U16(), max_dft = r.U16();
    const uint32_t f = r.U8();
    action_used = f & 1, acting = f & 2;
    want_swings = static_cast<int>(r.U8()), swings = static_cast<int>(r.U8());
    return r.Done();
  }
};

// Whoever changed it to everyone: a creature's stance (maneuvers.h) and whether it lies unconscious.
struct NetStance {
  NetId id;
  bool ran = false, withdrawn = false, prone = false, reaction_used = false, asleep = false;
  uint32_t takedown = 0, blocks = 0;
  bool Same(const NetStance& o) const {
    return ran == o.ran && withdrawn == o.withdrawn && prone == o.prone && reaction_used == o.reaction_used &&
           asleep == o.asleep && takedown == o.takedown && blocks == o.blocks;
  }
  std::string Pack() const {
    NetWriter w(NetMsg::Stance);
    w.Id(id);
    w.U8((ran ? 1 : 0) | (withdrawn ? 2 : 0) | (prone ? 4 : 0) | (reaction_used ? 8 : 0) | (asleep ? 16 : 0));
    w.U8(takedown), w.U8(blocks);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    id = r.Id();
    const uint32_t f = r.U8();
    ran = f & 1, withdrawn = f & 2, prone = f & 4, reaction_used = f & 8, asleep = f & 16;
    takedown = r.U8(), blocks = r.U8();
    return r.Done() && takedown <= 2;
  }
};

// An attack of opportunity by a creature of another PC: the mover's owner asks (React), the reactor's owner swings and
// answers (ReactDone). Also a takedown (Trip): the attacker's owner tells the target's owner, who rolls the save.
// And Turn Undead: the priest's owner tells the undead's what the roll did to it.
struct NetPair {
  NetId a, b;        // React/ReactDone: reactor, mover. Trip: target, attacker. TurnUndead: undead, priest
  uint32_t arg = 0;  // React: 1 = the engine's extra cell of reach. ReactDone: 1 = it swung. Trip: the Takedown. TurnUndead: PackTurn
  std::string Pack(NetMsg m) const {
    NetWriter w(m);
    w.Id(a), w.Id(b), w.U8(arg);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    a = r.Id(), b = r.Id(), arg = r.U8();
    return r.Done();
  }
};

// What a weapon action does to a creature of another PC (weapon_actions.inl ActMsg): the attacker's PC to the target's; its
// debuff icon and its open wound are told to everybody.
struct NetAct {
  NetId target, attacker;
  uint32_t act = 0, what = 0;
  int32_t value = 0;
  uint32_t type = 0;
  std::string Pack() const {
    NetWriter w(NetMsg::WeaponAct);
    w.Id(target), w.Id(attacker), w.U8(act), w.U8(what), w.I32(value), w.U32(type);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    target = r.Id(), attacker = r.Id(), act = r.U8(), what = r.U8(), value = r.I32(), type = r.U32();
    return r.Done();
  }
};

// A line of combat text over a creature (combat_text.h CtSeg).
struct NetText {
  NetId id;
  uint32_t kind = 0, color = 0;
  int32_t value = -1;
  bool weapon = false;
  std::string text;
  std::string Pack() const {
    NetWriter w(NetMsg::Text);
    w.Id(id), w.U8(kind), w.U32(color), w.I32(value), w.U8(weapon), w.Str(text);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    id = r.Id(), kind = r.U8(), color = r.U32(), value = r.I32(), weapon = r.U8() != 0, text = r.Str();
    return r.Done();
  }
};

// A roll (engine/combat.h RollEvent): the attack die, the save banner and the words over the target.
struct NetRoll {
  NetId actor, target;
  bool save = false, success = false, crit = false, sure = false, helpless = false;
  bool quiet = false;  // no "Miss!" (a takedown's own words said it)
  bool extra = false;  // no swing of its own (Cleave, Piercing Shot): no attack die
  int roll = 0, total = 0, needs = 0, save_type = 0;
  uint32_t outcome = 0;
  std::string Pack() const {
    NetWriter w(NetMsg::Roll);
    w.Id(actor), w.Id(target);
    w.U8((save ? 1 : 0) | (success ? 2 : 0) | (crit ? 4 : 0) | (sure ? 8 : 0) | (helpless ? 16 : 0) | (quiet ? 32 : 0) | (extra ? 64 : 0));
    w.I32(roll), w.I32(total), w.I32(needs), w.U8(static_cast<uint32_t>(save_type)), w.U8(outcome);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    actor = r.Id(), target = r.Id();
    const uint32_t f = r.U8();
    save = f & 1, success = f & 2, crit = f & 4, sure = f & 8, helpless = f & 16, quiet = f & 32, extra = f & 64;
    roll = r.I32(), total = r.I32(), needs = r.I32(), save_type = static_cast<int>(r.U8()), outcome = r.U8();
    return r.Done();
  }
};

// Dust, smoke, sparks (at a creature, or at a point when id.object is -1). saved: a weapon action's save held.
struct NetFx {
  uint32_t kind = 0;
  NetId id;
  int32_t x = 0, y = 0;
  bool saved = false;
  std::string Pack() const {
    NetWriter w(NetMsg::Fx);
    w.U8(kind), w.Id(id), w.I32(x), w.I32(y), w.U8(saved ? 1 : 0);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    kind = r.U8(), id = r.Id(), x = r.I32(), y = r.I32(), saved = r.U8() != 0;
    return r.Done();
  }
};

// An attack, a spell or an item use begins on its owner's PC: the others' cameras show both ends of it too.
struct NetShot {
  NetId actor, target;  // target.object -1: the point x, y
  int32_t x = 0, y = 0;
  std::string Pack() const {
    NetWriter w(NetMsg::Shot);
    w.Id(actor), w.Id(target), w.I32(x), w.I32(y);
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    actor = r.Id(), target = r.Id(), x = r.I32(), y = r.I32();
    return r.Done() && actor.object != -1;
  }
};

// The timed effects and conditions of a creature, from its owner's PC: effects run there only.
struct NetStatus {
  struct Fx {
    uint32_t parent_type = 0;
    std::string parent;
    uint32_t flags = 0;
    int32_t left = 0;
    bool delayed = false;
    int opcode = -1;
  };
  struct Cond {
    int opcode = -1;
    uint32_t type = 0;
    int32_t left = 0;
    std::string parent;
  };
  static constexpr size_t kMax = 60;
  NetId id;
  std::vector<Fx> fx;
  std::vector<Cond> conditions;
  // What the players would see change: sent again only then. Time left counts in rounds.
  std::string Key(uint32_t round) const {
    std::string k;
    const int32_t r = round ? static_cast<int32_t>(round) : 75;
    for (const Fx& f : fx) k += f.parent + ':' + std::to_string(f.opcode) + ':' + std::to_string((f.left + r - 1) / r) + (f.delayed ? "d," : ",");
    if (!conditions.empty()) k += '|';
    for (const Cond& c : conditions) k += c.parent + ':' + std::to_string(c.opcode) + ':' + std::to_string((c.left + r - 1) / r) + ',';
    return k;
  }
  std::string Pack() const {
    NetWriter w(NetMsg::Status);
    w.Id(id);
    const size_t n = fx.size() < kMax ? fx.size() : kMax, m = conditions.size() < kMax ? conditions.size() : kMax;
    w.U8(static_cast<uint32_t>(n));
    for (size_t i = 0; i < n; ++i) {
      const Fx& f = fx[i];
      w.U8(f.parent_type | (f.delayed ? 0x80 : 0)), w.Str(f.parent), w.U32(f.flags), w.I32(f.left), w.U16(static_cast<uint32_t>(f.opcode));
    }
    w.U8(static_cast<uint32_t>(m));
    for (size_t i = 0; i < m; ++i) {
      const Cond& c = conditions[i];
      w.U16(static_cast<uint32_t>(c.opcode)), w.U32(c.type), w.I32(c.left), w.Str(c.parent);
    }
    return w.Bytes();
  }
  bool Read(NetReader& r) {
    id = r.Id();
    fx.assign(r.U8(), {});
    for (Fx& f : fx) {
      const uint32_t t = r.U8();
      f.parent_type = t & 0x7F, f.delayed = (t & 0x80) != 0;
      f.parent = r.Str(), f.flags = r.U32(), f.left = r.I32(), f.opcode = static_cast<int16_t>(r.U16());
    }
    conditions.assign(r.U8(), {});
    for (Cond& c : conditions) c.opcode = static_cast<int16_t>(r.U16()), c.type = r.U32(), c.left = r.I32(), c.parent = r.Str();
    return r.Done();
  }
};

// One of our own sounds (ACT_06 = Turn Undead, by the engine's name). The name goes into a Lua string on the other PC: ours only, letters and digits.
inline bool NetSoundName(const std::string& s) {
  if (s == "ACT_06") return true;
  if (s.size() < 6 || s.size() > 8 || s.compare(0, 5, "PFSND") != 0) return false;
  for (char c : s)
    if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return false;
  return true;
}

// --- rules ----------------------------------------------------------------------------------------------
constexpr uint32_t kSnapshotMs = 2000;
constexpr uint32_t kBudgetMs = 200;       // at most five movement updates a second
constexpr uint32_t kEndTurnAgainMs = 1500;  // no new order from the host yet: said again
constexpr uint32_t kNoPeerMs = 4000;      // the turn of a player whose game is not there lasts this long
constexpr uint32_t kStatusAgainMs = 10000;
constexpr uint32_t kReactWaitMs = 8000;   // no answer about an attack of opportunity: the mover walks on

}  // namespace pstf::tbc
