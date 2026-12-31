// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Who may give orders on a party member's turn, and when the player may end it ([tbc] turn_lock, issue #4). Pure logic.
// Party membership (initiative, budgets, side) never changes; control does.
#include <cstdint>

#include "modules/tbc/economy.h"
#include "modules/tbc/round_rules.h"

namespace pstf::tbc {

enum class Control : uint8_t {
  Player,    // the player gives the orders
  Engine,    // the engine's own AI moves it (panic, confusion, berserk, charm) or it just stands (feeblemind)
  Helpless,  // it cannot act at all: the turn is lost
};
// `orderable`: the engine's own answer to "may the player command it" (CGameSprite::Orderable: what a click on its
// portrait asks before selecting it). `state`: its STATE bits (-1 unknown).
inline Control WhoControls(bool orderable, int64_t state) {
  if (LosesTurn(state)) return Control::Helpless;
  return orderable ? Control::Player : Control::Engine;
}
// What the log says about it.
inline const char* ControlWhy(int64_t state) {
  if (state < 0) return "gone";
  const uint32_t s = static_cast<uint32_t>(state);
  if (LosesTurn(state)) return "helpless";
  if (s & 0x80000000u) return "confused";
  if (s & 0x4) return "panicked";
  if (s & 0x2) return "berserk";
  if (s & 0x2000) return "charmed";
  if (s & 0x100000) return "feebleminded";
  return "not orderable";
}

// What a party member's turn still has in progress.
enum class Hold : uint8_t {
  None,
  Order,     // an order is on its way (walking up to the target, turning to it): it can still be changed
  Acting,    // the swing, cast or item use is running
  Spell,     // the spell is not over: appearing, flying, pulsing, landing
  Reaction,  // an attack of opportunity at it
};
constexpr uint32_t kStuckTicks = 30;  // 2 s on a path without a step: a blocked walk never locks the turn
struct HoldIn {
  bool reaction = false;
  bool acting = false;       // Economy::acting
  bool order = false;        // an action that is neither idling nor a plain walk is current or queued
  uint32_t stuck = 0;        // ticks with an order or a chase and no step made
  bool aiming = false;       // a multi-missile spell waits for the player's next target
  bool hovering = false;     // the Missile of Patience hovers for its next target
  int flying = 0;            // its projectiles in the air
  SpellWait spell = SpellWait::None;  // economy.h TurnWaitsForSpell, asked every tick
};
inline Hold WhatHolds(const HoldIn& in) {
  if (in.reaction) return Hold::Reaction;
  if (in.hovering) return Hold::None;  // it stays up until it is used or the turn ends
  if (in.aiming) return in.flying > 0 ? Hold::Spell : Hold::None;
  const bool stuck = in.stuck >= kStuckTicks;
  if (in.acting && !stuck) return Hold::Acting;
  if (in.spell != SpellWait::None && in.spell != SpellWait::Capped) return Hold::Spell;
  if (in.order && !stuck) return Hold::Order;
  return Hold::None;
}
inline const char* HoldName(Hold h) {
  static const char* kNames[] = {"nothing", "an order on its way", "an action running", "a spell not over",
                                 "an attack of opportunity"};
  return kNames[static_cast<int>(h)];
}
// [tbc] attack_ends_turn: the player's action is over, and so is the turn when walking off would provoke an attack of
// opportunity (AttackEnd below). An attack: AttackOver. A spell, an ability or an item: ActionOver.
// An attack is over when at least one swing came, the action has stopped and nothing is in progress any more for a moment
// (kAfterAttackTicks: the hit shows, a walk ordered during the swing has started). An attack that never swung (the foe
// got away or died first) and a run or a withdrawal leave the end to the player.
constexpr uint32_t kAfterAttackTicks = 8;
inline bool AttackOver(bool on, const Economy& e, Control c, Hold h, bool has_path) {
  return on && e.party && c == Control::Player && h == Hold::None && e.action_used && !e.acting && !has_path &&
         IsAttackAction(e.act_action) && e.swings > 0 && e.since_act >= kAfterAttackTicks;
}
// The same for a spell, an ability (Block and Turn Undead too: IsOwnAction) or an item: it has gone off and landed (Hold::None: the pause
// after it is over as well) and no further target is waited for (`aiming`: Force Missiles, Missile of Patience).
inline bool ActionOver(bool on, const Economy& e, Control c, Hold h, bool has_path, bool aiming) {
  return on && e.party && c == Control::Player && h == Hold::None && e.action_used && !e.acting && !has_path && !aiming &&
         (IsCastAction(e.act_action) || IsUseItemAction(e.act_action) || IsOwnAction(e.act_action)) &&
         e.since_act >= kAfterAttackTicks;
}
// Decided once, as the action is over: a foe that could punish walking off = the turn ends; nobody (the foe died, a shot
// from afar, their reactions are used) = the feet left are free and the player ends the turn, wherever it walks then.
struct AttackEnd {
  bool free = false;
  template <class Threatened>
  bool Step(bool over, Threatened&& threatened) {  // -> the turn ends now
    if (!over || free) return false;
    free = !threatened();
    return !free;
  }
};
inline bool MayEndTurn(Control c, Hold h) { return c == Control::Player && h == Hold::None; }
// `aiming`: the next missile's target is an order the running spell waits for.
inline bool MayOrder(Control c, Hold h, bool aiming) {
  return c == Control::Player && (h == Hold::None || h == Hold::Order || (aiming && h != Hold::Reaction));
}

// Ticks a spell has held the turn in the same phase: past the cap it is hung and no longer locks anything.
struct SpellHoldClock {
  SpellWait phase = SpellWait::None;
  uint32_t ticks = 0;
  void Feed(SpellWait w, uint32_t dt) {
    if (w == SpellWait::Capped) return;  // stays capped until the phase changes
    if (w != phase) phase = w, ticks = 0;
    else if (w != SpellWait::None) ticks += dt;
  }
};

}  // namespace pstf::tbc
