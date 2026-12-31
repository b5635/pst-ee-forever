// SPDX-License-Identifier: GPL-2.0-or-later
// [gameplay] ghoul_paralysis: a ghoul's hit can paralyze, as in Baldur's Gate 1 and 2. Pure rules; the hook and the effect
// are in gameplay_module.cpp.
//
// Baldur's Gate: every hit of a ghoul (its weapon GHOUL1.ITM) asks for a save vs death or holds the victim for 30 s, 5 of
// that game's 6 s rounds (forums.beamdog.com/discussion/17345, pihwiki.bgforge.net on ghouls); undead are not affected.
// Ours: the same save, but only one hit in four asks for it, and the hold is one round (both the user's numbers).
#pragma once
#include <cstdint>

namespace pstf::gameplay {

constexpr int kGhoulChance = 25;           // percent of the hits that ask for the save
constexpr uint16_t kOpParalyze = 109;      // CGameEffectHoldCreature: sets STATE_HELPLESS 0x20
constexpr uint32_t kParalyzeWhom = 2;      // its parameter 2 = EA.IDS with parameter 1 = 0: anyone (conditions.lua ran it in game)
constexpr uint32_t kSaveVsDeath = 4;       // feature block save bits: paralyzation, poison and death are one save
// 5 game seconds = 75 ticks = one round. In a turn-based fight that is 1 lost turn: a hold that lands outside the victim's turn
// takes nothing off at its first turn start (EffectCoversFirstTurn), the turn is lost, and the next start ends it.
constexpr uint32_t kParalyzeSeconds = 5;

constexpr int kRaceGhoul = 27;             // RACE.IDS (data/chargen/races.tsv: what the game's own ghouls have)
constexpr int kGeneralUndead = 4;          // GENERAL.IDS

// Bodies by animation id, 0xF000 + the RESDATA.INI section (data/hitarmor.tsv): 25 Ghoul Female, 26 Ghoul Male, 28 Ghoul
// Queen Acaste. Not 27, the ghoul-shaped stone golem. For a ghoul whose race byte says something else.
constexpr bool IsGhoulBody(int anim) { return anim == 0xF019 || anim == 0xF01A || anim == 0xF01C; }
constexpr bool IsGhoul(int race, int anim) { return race == kRaceGhoul || IsGhoulBody(anim); }

struct Touch {
  int race = -1, anim = -1;      // the attacker's
  bool attacker_party = false;   // a party member's own hits stay as they are (a ghoul from the character maker)
  int victim_general = -1;       // GENERAL.IDS, -1 unreadable
  bool victim_alive = false;
};
// Can this hit paralyze at all? Who is immune to the effect itself (items, creatures) is the engine's to say.
constexpr bool CanParalyze(const Touch& t) {
  return IsGhoul(t.race, t.anim) && !t.attacker_party && t.victim_alive && t.victim_general != kGeneralUndead;
}
// d100: 1..100.
constexpr bool AsksForSave(int d100, int chance) { return d100 <= chance; }

}  // namespace pstf::gameplay
