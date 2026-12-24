// SPDX-License-Identifier: GPL-2.0-or-later
// The multiplayer session as the engine sees it, and our own packets through it (core/net_msg.h).
//
// Every object runs on one PC only, its owner's (CGameObject::InControl, win 1403D0E60). Objects are named
// across PCs by (owner's player id, object number on that PC): +0x50 / +0x54, kept by CGameRemoteObjectArray.
//
// Transport: CMessageHandler::AsynchronousUpdate (win 140228530) hands every packet whose first byte is not 0xFF to
// CBaldurMessage::OnChatMessage(this, player, data, size); ours are taken there and never reach the chat box.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

namespace pstf::engine {

bool NetConnected();         // a multiplayer session is on (also in its lobby)
bool NetHosting();
int32_t NetLocalPlayer();    // our player id, 0 with no session
bool InControl(int32_t id);  // this PC runs that object; always true with no session. false for an unknown id
struct NetName {
  int32_t player = 0, object = -1;
};
bool NetNameOf(int32_t id, NetName* out);   // false: no such object

using PacketFilter = bool (*)(const uint8_t* data, size_t size);               // true: it is ours
using PacketFn = void (*)(int32_t player, const std::string& packet);          // game thread, from NetPump()
bool InstallNetLink(PacketFilter ours, PacketFn fn);
// To every other player in the game (each message names whom it is for). false: no session, or not installed.
bool NetSend(const std::string& packet);
void NetPump();  // hands over what arrived since the last call
struct NetStats {
  uint32_t sent = 0, sent_bytes = 0, got = 0, got_bytes = 0, largest = 0;
};
const NetStats& NetCounters();

}  // namespace pstf::engine
