// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: what a creature aims or was ordered to use, its line of sight, and its path search. Plain values for
// approach.h (the range rules). Game thread only. Evidence: src/engine/symbols.h ("walking into reach").
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace pstf::engine {

bool ReachAvailable();

// The engine is still searching a walk path for it (CGameSprite::m_currentSearchRequest). Only AIUpdateWalk takes the
// result, so a creature whose walk is held never gets it.
bool PathPending(int32_t id);
void DropSearch(int32_t id);  // CGameSprite::DropSearchRequest: ends that search

// CGameArea::CheckLOS between two points of the creature's area, as its spells ask it: walls and closed doors, and the
// engine's view distance.
// range: farther than this is never seen (0 = the area's visual range, as for aiming; an area search passes its radius).
bool SeesPoint(int32_t id, int x1, int y1, int x2, int y2, int range = 0);

// What the cursor holds for it (a spell or an item picked on the action bar, waiting for a target).
struct AimedUse {
  enum Kind { None, Spell, Item } kind = None;
  std::string res;  // SPL or ITM
  int ability = 0;  // item: its ability
  int type = 0;     // the engine's button type (2 item, 5 fired on the spot, else a spell); log
};
AimedUse AimedUseOf(int32_t id);
// The spell or item of the action it runs now (Spell*, UseItem*), and the point it is aimed at (the Point ones).
AimedUse OrderedUseOf(int32_t id);
void OrderedPoint(int32_t id, int* x, int* y);

// Its selected weapon: ITM and ability. False with none.
bool SelectedWeapon(int32_t id, std::string* res, int* ability);
// The ITM in one of its slots (the engine's numbering), "" = empty or no such slot.
std::string ItemAt(int32_t id, int slot);
// What it carries: every filled slot, with the uses left of the item's first ability (a stack: how many).
struct Carried {
  int slot = -1, uses = 0;
  uint32_t flags = 0;  // symbols.h kOffItemFlags
  std::string res;
};
std::vector<Carried> CarriedItems(int32_t id);
// The item its running UseItem / UseItemPoint is about, found as the engine finds it (by the action's name, else its slot);
// an empty res = none.
Carried OrderedItem(int32_t id);
Carried ItemFactsAt(uint64_t citem);  // a CItem the engine handed us (slot stays -1)
// Marks the stack in that slot as lost with its owner (the CRE flag "undroppable"). False: the item isn't `res` with `uses`
// left any more, or its fields don't read as a CItem's (nothing written then).
bool KeepItem(int32_t id, int slot, const std::string& res, int uses);
uint32_t VoiceRef(int32_t id, int slot);  // the text number in a sound slot of its voice set (SNDSLOT.IDS), 0 = none
bool SetVoiceRef(int32_t id, int slot, uint32_t text);  // the same slot set (base stats: saved with the game); false = no such creature
// After SetVoiceRef: the "selected" lines are loaded once and kept, so without this he answers a click in the old voice and an order in the new one.
bool ReloadVoice(int32_t id);

}  // namespace pstf::engine
