// SPDX-License-Identifier: GPL-2.0-or-later
// One line between the copies of the mod in a multiplayer game ([mp] enabled): modules send and listen here
// (core/net_msg.h has the bytes, engine/net_link.* the engine side). With no session, or with multiplayer off, Role() is
// Alone, Mine() is true for everything and Send() does nothing, so callers need no switch of their own.
#pragma once
#include <cstdint>
#include <string>

#include "core/ini.h"
#include "core/net_msg.h"

namespace pstf::net {

void InstallNetBus(const IniMap& ini);  // before the modules whose ticks read what arrived

using MsgFn = void (*)(int32_t from, NetReader& r);  // game thread, before the other modules' ticks
void On(NetMsg m, MsgFn fn);
void OnRole(void (*fn)(NetRole now));  // the session began, ended, or its host changed
// To every other PC. False: nobody to send to.
bool Send(const std::string& packet);

NetRole Role();
inline bool Online() { return Role() != NetRole::Alone; }
bool Mine(int32_t id);            // this PC runs that object
NetId IdOf(int32_t id);           // its name on every PC; object -1: no such object
int32_t Local(const NetId& id);   // the local id, -1 when this PC does not have it (yet)
bool PeerHere(int32_t player);    // that player's game has the mod and was heard from lately

// Rules that must be the same for everyone: the host's count. Rule() is the host's value on a guest that has heard it, else
// `own`. SetRule: this PC's value, which the others get while it hosts.
void SetRule(const char* name, int value);
int Rule(const char* name, int own);

}  // namespace pstf::net
