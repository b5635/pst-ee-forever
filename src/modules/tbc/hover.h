// SPDX-License-Identifier: GPL-2.0-or-later
// Turn-based HUD helpers (pure, unit-tested): which creature the cursor is over, the chance to hit
// it (the attack die's timing is attack_die.h).
#pragma once
#include <cstdint>
#include <vector>

#include "core/text_en.h"

namespace pstf::tbc {

// AD&D 2e as CGameSprite::Hit rolls it (lin 4C29F0): d20 + bonuses >= THAC0 - AC hits; a natural 1
// always misses and a natural 20 always hits, so the chance is 5..95 %.
inline int NeedsToHit(int thac0, int ac) { return thac0 - ac; }
inline int HitChancePercent(int thac0, int ac) {
  int faces = 21 - NeedsToHit(thac0, ac);  // faces of the d20 that hit
  if (faces < 1) faces = 1;
  if (faces > 19) faces = 19;
  return faces * 5;
}

// The same from the engine's own numbers: the lowest natural d20 that hits (engine::HitNeeds, 1 = always).
inline int HitChanceNatural(int natural) { return natural < 1 ? 0 : natural > 20 ? 5 : (21 - natural) * 5; }

// The cursor the "80%" by the mouse goes with: the game's normal one, and its attack cursor. A click on a weapon of the
// action bar (a weapon switch) leaves the game in target mode with the attack cursor (CInfGame state word != 0, cursor
// mode 12, CGameSprite::OnActionButton win 1403D52D0): the next click on a foe is still a plain attack, so the chance
// stays. Any other target mode (a spell, an item, talk, a pickpocket) aims something else: no chance.
constexpr int kCursorModeAttack = 12;
inline bool HitChanceCursor(int game_state, int cursor_mode) {
  return game_state == 0 || cursor_mode == kCursorModeAttack;
}

// The attack cursor (the axe) and the chance beside it promise an attack: not on a party member's turn whose action is used.
inline bool AttackCursorShows(bool fight, bool party_turn, bool action_used) { return !(fight && party_turn && action_used); }

// The creature the hover card is about: the one the engine picked under the mouse (engine::PickedId, the object a
// click selects or attacks: the cursor is inside its selection circle), when it is one of the candidates (alive in
// the leader's area; combatants only in a fight). -1 otherwise (nothing, a door, a container, a bystander).
inline int32_t HoverPick(const std::vector<int32_t>& candidates, int32_t picked) {
  if (picked == -1) return -1;
  for (int32_t id : candidates)
    if (id == picked) return id;
  return -1;
}

// [tbc] hover_card: when the card (name, health bar, statuses) at the top shows for the creature under the mouse.
enum HoverCardMode { kCardNever = 0, kCardInFights = 1, kCardAlways = 2 };
inline bool HoverCardShows(int mode, bool fight) { return mode >= kCardAlways || (mode == kCardInFights && fight); }

// The engine's tooltip stays on a creature a few frames after the mouse leaves it (and the card with it): for this long
// it still counts as the card's creature, so its text does not flash up.
constexpr uint32_t kCardLingerMs = 600;
// [tbc] head_text: the engine's own name and health text over the head of the creature under the mouse. Off = never;
// on = only while the hover card does not show that creature (the card says the same: never both).
inline bool HeadTextShows(bool on, int32_t id, int32_t card_id) { return on && id != card_id; }

// Initiative portrait: red fills from the bottom with the share of HP lost (BG3), no bar.
inline double DamageShare(int hp, int max_hp) {
  if (max_hp <= 0) return 0.0;
  if (hp <= 0) return 1.0;
  if (hp >= max_hp) return 0.0;
  return 1.0 - static_cast<double>(hp) / max_hp;
}

// Hover card (BG3: "Anders Lv. 5" over "Sword of Tyr"): the level is the highest of a creature's class levels
// (STATS.IDS LEVEL/LEVEL2/LEVEL3: the Nameless One keeps his apart); the line under the name is a party member's
// class (CLASS.IDS, PST calls clerics priests), else how the creature stands towards the party.
inline int HoverLevel(int l1, int l2, int l3) {
  int l = l1 > l2 ? l1 : l2;
  return l > l3 ? l : l3;
}
inline const char* HoverSubtitle(int cls, uint8_t ea, bool party) {
  if (party) {
    switch (cls) {
      case 1: return Tx(T::cls_mage);
      case 2: return Tx(T::cls_fighter);
      case 3: return Tx(T::cls_priest);
      case 4: return Tx(T::cls_thief);
      case 7: return Tx(T::cls_fighter_mage);
      case 8: return Tx(T::cls_fighter_priest);
      case 9: return Tx(T::cls_fighter_thief);
      case 13: return Tx(T::cls_mage_thief);
      default: break;
    }
    return Tx(T::cls_companion);
  }
  if (ea >= 200) return Tx(T::cls_hostile);
  if (ea <= 30) return Tx(T::cls_ally);
  return Tx(T::cls_neutral);
}

}  // namespace pstf::tbc
