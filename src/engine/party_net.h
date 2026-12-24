// SPDX-License-Identifier: GPL-2.0-or-later
// The big party in a multiplayer session: the engine's messages and lobby screen with nine slots (engine/party_net.cpp).
#pragma once
#include <cstdint>
#include <string>

namespace pstf::engine {

// The engine code this file replaces or calls is the one we know. Before the party patches are written.
bool PartyNetFits();
// After the party patches are written. False: a hook failed.
bool InstallPartyNet();
// The multiplayer settings of a new game object: slots 7 to 9 start as slot 6 does.
void ClearNewSettings(uint8_t* game);
// "sent=N got=N big=N tails=S/G slots=player:ready:status,.." (order messages; those with nine slots; settings tails sent/read).
std::string PartyNetState();

}  // namespace pstf::engine
