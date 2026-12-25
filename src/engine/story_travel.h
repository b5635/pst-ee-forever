// SPDX-License-Identifier: GPL-2.0-or-later
// Special exits in a multiplayer game, and who plays a companion (rules: modules/mp/story_rules.h).
//
// CGameSprite::LeaveAreaName (win 140419C10, lin 4DF1A0) asks CPlanescape::PlanescapeLeaveAreaName (win 1402582D0) where an exit really
// leads. Alone, it goes there. In a multiplayer game it sends the area to the host, and CInfGame::LeaveAreaNameMultiplayer (win
// 1402E16C0, lin 3A0E10) reads area and entry from the exit again (trigger +0x550 / +0x558) on every PC.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace pstf::engine {

bool InstallStoryTravel();       // all of it or nothing
void StoryTravelOn(bool on);     // the A/B switch
struct StoryTravelStats {
  bool in = false, on = true;
  int sent = 0, arrived = 0;     // special destinations sent from here / followed here
  std::string last;
};
const StoryTravelStats& StoryTravel();
// Variables a special exit changed on this PC since the last call: name, value.
std::vector<std::pair<std::string, int>> TakeStoryVars();

// The host's side of companions. Game thread only.
int32_t PartySlotId(int slot);                  // the creature of a multiplayer slot, -1 none
void SetCutscene(bool on);                        // this PC only, as the engine's own message does it
void TakeControl(int32_t id);                   // this PC runs that creature from now on
bool GiveSlot(int slot, int32_t player);        // as the Players panel does; false: that player is not here
bool PlayerHere(int32_t player);

}  // namespace pstf::engine
