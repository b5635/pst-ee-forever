// SPDX-License-Identifier: GPL-2.0-or-later
// Spells and effect pictures of creatures another player's PC runs (multiplayer).
//
// Engine fact: a spell object, the pictures it leaves on creatures and the auras of a cast are made on one PC only, the
// owner's. PST's cast functions never tell the others (BG's send CMessageFireProjectile). Here the owner's PC reports each cast
// and each picture, and the others make a copy: the same engine object, but a ghost. While a ghost runs, no effect lands on a
// creature and no engine message goes out, so a copy can never hurt, heal or change anybody.
//
// Every object and picture belongs to a tag (one cast or one effect); what a tagged object makes takes its tag, so the end
// of the original can take the whole copy away.
#pragma once
#include <cstdint>
#include <string>

namespace pstf::engine {

struct FarCast {
  int32_t caster = -1, target = -1;
  uint16_t projectile = 0;  // the ability's number; 0 = one more shot of a spell that asks for targets (`multi`)
  int32_t level = 1, x = 0, y = 0, height = 0;
  uint32_t multi = 0;       // 2113 Missile of Patience, 2207 Ice Knife, 2405 / 2410 the force missiles
};
struct FarVisual {
  int32_t target = -1, source = -1;
  uint8_t item[48] = {};    // Item_effect_st
  int32_t left = 0;         // ticks to its end when it is timed (timing other than 1)
  int32_t kind = 0, points = 0, flags = 0;
  int32_t sx = -1, sy = -1, tx = -1, ty = -1;
};
struct FarSpellEvents {
  void (*cast)(const FarCast& c, uint32_t tag) = nullptr;                       // a creature of ours cast
  void (*visual)(const FarVisual& v, uint32_t tag, uint64_t attached) = nullptr;  // attached: the object it wears, 0 = none
};
bool InstallFarSpells(const FarSpellEvents& e);
bool FarSpellsOn(int set = -1);  // the A/B switch (probe)

// Every effect the engine is about to add, before its own CGameSprite::AddEffect: the turn clock uses it to know
// when a lasting effect landed outside its owner's turn (D1). This is the same hook InstallFarSpells uses; either
// order is allowed. The callback is not called for another player's ghost copy.
using AddEffectAddedFn = void (*)(uint64_t sprite, uint64_t effect);
bool InstallAddEffectNotifier(AddEffectAddedFn fn);
bool EnsureAddEffectHook();  // the hook alone (combat.cpp NoteEffectAdding is called from it)

uint32_t NewFarTag();
bool PlayFarCast(const FarCast& c, uint32_t tag);
bool PlayFarVisual(const FarVisual& v, uint32_t tag, uint64_t* attached);

int FarTagObjects(uint32_t tag);  // its objects still in the area
void DropFarTag(uint32_t tag);    // takes them away (one that holds the game frozen is left until it lets go)
bool Wears(int32_t sprite, uint64_t attached);
// The end of a picture worn by another player's creature: `keep` puts the end off while the owner still has it.
void EndAttachedPicture(int32_t sprite, uint64_t attached, bool now);
void KeepAttachedPicture(int32_t sprite, uint64_t attached);

// The casting time of the creature's current spell: what the engine's cast sequence shows for it (the spinning wheel of a slow
// spell). Another player's creature has none of its own: it must be set from its owner's. -1: no such creature.
int CastTime(int32_t sprite);
void SetCastTime(int32_t sprite, int time);

void FarSpellTrace(bool on);  // logs the kinds of engine messages sent and objects made (first three of each, totals at the end)

struct FarSpellStats {
  uint32_t casts = 0, visuals = 0, far_casts = 0, far_visuals = 0, ghosts = 0, effects = 0, messages = 0, local = 0;
};
const FarSpellStats& FarSpellCounters();  // effects/messages: kept from landing; local: pictures the engine wanted to make itself

}  // namespace pstf::engine
