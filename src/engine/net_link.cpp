// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/net_link.h"

#include <deque>

#include "core/log.h"
#include "core/patch.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

using ChatFn = void(__fastcall*)(uint64_t self, int32_t player, const uint8_t* data, uint32_t size);
using SendFn = uint8_t(__fastcall*)(uint64_t net, const char* const* to, int flags, const void* data, uint32_t size);
ChatFn g_chat = nullptr;
SendFn g_send = nullptr;
PacketFilter g_ours = nullptr;
PacketFn g_fn = nullptr;
std::deque<std::pair<int32_t, std::string>> g_in;
NetStats g_stats;

template <typename T>
T R(uint64_t a) { return *reinterpret_cast<const T*>(a); }

uint64_t Chitin() {
  const uint64_t c = R<uint64_t>(sym::kVaChitin);
  return PlausiblePtr(c) ? c : 0;
}

void __fastcall ChatDetour(uint64_t self, int32_t player, const uint8_t* data, uint32_t size) {
  if (!g_ours || !g_ours(data, size)) return g_chat(self, player, data, size);
  ++g_stats.got;
  g_stats.got_bytes += size;
  if (g_in.size() < 4096) g_in.emplace_back(player, std::string(reinterpret_cast<const char*>(data), size));
}

bool Fits() {
  static const int ok = [] {
    int n = 0;
    for (const auto& s : sym::kAll)
      if ((s.rva == sym::kRvaInControl || s.rva == sym::kRvaIsHosting) && CheckSymbol(s)) ++n;
    return n == 2 ? 1 : 0;
  }();
  return ok != 0;
}

}  // namespace

bool NetConnected() {
  if (!Fits()) return false;
  const uint64_t c = Chitin();
  return c && R<uint8_t>(c + sym::kOffChitinConnected) == 1;
}
bool NetHosting() {
  const uint64_t c = Chitin();
  return NetConnected() && R<uint8_t>(c + sym::kOffChitinHosting) == 1;
}
int32_t NetLocalPlayer() { return NetConnected() ? R<int32_t>(Chitin() + sym::kOffChitinLocalPlayer) : 0; }

bool InControl(int32_t id) {
  if (!NetConnected()) return true;
  const uint64_t p = LookupObject(id);
  return p && R<int32_t>(p + sym::kOffObjRemotePlayer) == NetLocalPlayer();
}
bool NetNameOf(int32_t id, NetName* out) {
  const uint64_t p = LookupObject(id);
  if (!p) return false;
  *out = {R<int32_t>(p + sym::kOffObjRemotePlayer), R<int32_t>(p + sym::kOffObjRemoteId)};
  return true;
}

bool InstallNetLink(PacketFilter ours, PacketFn fn) {
  if (g_chat) return true;
  const sym::Symbol* chat = nullptr;
  for (const auto& s : sym::kAll) {
    if (s.rva == sym::kRvaOnChatMessage && CheckSymbol(s)) chat = &s;
    if (s.rva == sym::kRvaNetSendMessage && CheckSymbol(s)) g_send = reinterpret_cast<SendFn>(Va(s.rva));
  }
  if (!Fits() || !chat || !g_send) {
    Log("net: the engine's chat or network code differs from the manifest: no packets of ours");
    return false;
  }
  g_ours = ours, g_fn = fn;
  g_chat = reinterpret_cast<ChatFn>(InlineHook(*chat, 15, reinterpret_cast<void*>(&ChatDetour)));
  Log("net: packets of ours %s", g_chat ? "installed (chat transport)" : "not installed");
  return g_chat != nullptr;
}

bool NetSend(const std::string& packet) {
  if (!g_chat || !NetConnected()) return false;
  const char* to = "";  // 0x100 everyone (the name is not read), 0x200 must arrive
  const uint64_t net = Chitin() + sym::kOffChitinNetwork;
  const bool ok = g_send(net, &to, 0x300, packet.data(), static_cast<uint32_t>(packet.size())) != 0;
  ++g_stats.sent;
  g_stats.sent_bytes += static_cast<uint32_t>(packet.size());
  if (packet.size() > g_stats.largest) g_stats.largest = static_cast<uint32_t>(packet.size());
  return ok;
}

void NetPump() {
  if (!NetConnected()) return g_in.clear();
  while (!g_in.empty()) {
    const auto p = std::move(g_in.front());
    g_in.pop_front();
    if (g_fn) g_fn(p.first, p.second);
  }
}
const NetStats& NetCounters() { return g_stats; }

}  // namespace pstf::engine
