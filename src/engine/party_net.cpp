// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/party_net.h"

#include <cstdio>
#include <cstring>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "engine/party.h"
#include "engine/party_layout.h"
#include "engine/party_packet.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

static_assert(party::kNetSlots == sym::party::kMax, "the messages carry every party slot");

template <typename T>
T& At(uint64_t a) { return *reinterpret_cast<T*>(a); }
template <typename Fn>
Fn Call(uint32_t rva) { return reinterpret_cast<Fn>(Va(rva)); }

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

int g_sent = 0, g_got = 0, g_big = 0, g_tails_sent = 0, g_tails_got = 0, g_no_tail = 0;

uint64_t Net() { return At<uint64_t>(sym::kVaChitin); }
uint64_t Baldur() { return At<uint64_t>(sym::kVaBaldurChitin); }
uint64_t Game() { return Baldur() ? At<uint64_t>(Baldur() + sym::kOffChitinGame) : 0; }
bool Connected() { return Net() && At<uint8_t>(Net() + sym::kOffChitinConnected) != 0; }
bool Hosting() { return Net() && At<uint8_t>(Net() + sym::kOffChitinHosting) == 1; }

party::SlotName NameOf(int32_t id) {
  const uint64_t p = id == -1 ? 0 : LookupObject(id);
  if (!p) return {};
  return {At<int32_t>(p + sym::kOffObjRemotePlayer), At<int32_t>(p + sym::kOffObjRemoteId)};
}
int32_t LocalOf(const party::SlotName& n) {
  int32_t id = -1;
  if (n.object == -1) return -1;
  const auto find = Call<int(__fastcall*)(uint64_t, int32_t, int32_t, int32_t*)>(sym::kRvaRemoteFind);
  return find(Game() + sym::kOffGameRemoteObjects, n.owner, n.object, &id) ? id : -1;
}

std::string OrderNow() {
  party::OrderPacket o;
  const uint64_t g = Game();
  for (int i = 0; i < party::kNetSlots; ++i) o.slots[i] = NameOf(At<int32_t>(g + sym::party::kNewFixed + 4 * i));
  const int n = At<uint8_t>(g + sym::kOffGameJoinCount);
  const uint64_t list = At<uint64_t>(g + sym::kOffGameJoinList);
  for (int i = 0; i < n && list; ++i) o.waiting.push_back(NameOf(At<int32_t>(list + 8 * i)));
  return party::PackOrder(o);
}

void SendOrder(const char* const* to, int flags, uint8_t kind, const std::string& body) {
  using SendFn = int(__fastcall*)(uint64_t, const char* const*, int, uint8_t, uint8_t, const void*, int);
  Call<SendFn>(sym::kRvaNetSendTyped)(Net() + sym::kOffChitinNetwork, to, flags, At<uint8_t>(sym::kVaMsgParty), kind, body.data(),
                                      static_cast<int>(body.size()));
  ++g_sent;
}

// CBaldurMessage::CharacterPartyOrderAnnounce (win 140146670): the host tells everybody the settings, then the slots.
uint8_t __fastcall OrderAnnounce(uint64_t self) {
  if (!Connected() || !Hosting() || !Game()) return 0;
  const char* const* nobody = reinterpret_cast<const char* const*>(sym::kVaEmptyCString);
  Call<int(__fastcall*)(uint64_t, const char* const*)>(sym::kRvaSendFullSettings)(self, nobody);
  SendOrder(nobody, At<int>(sym::kVaNetToAll) | At<int>(sym::kVaNetMustArrive), At<uint8_t>(sym::kVaMsgPartyAnnounce), OrderNow());
  return 1;
}

// CBaldurMessage::CharacterPartyOrderRequest (win 1401469F0): a guest asks the host for a new order, the host announces it.
uint8_t __fastcall OrderRequest(uint64_t self) {
  if (!Connected() || !Game()) return 0;
  if (Hosting()) return OrderAnnounce(self);
  const int32_t host = At<int32_t>(Net() + sym::kOffChitinHostIndex);
  const char* const* to = host < 0 || host > 5 ? reinterpret_cast<const char* const*>(sym::kVaEmptyCString)
                                               : reinterpret_cast<const char* const*>(Net() + sym::kOffChitinPlayerNames + 8 * host);
  SendOrder(to, At<int>(sym::kVaNetMustArrive), At<uint8_t>(sym::kVaMsgPartyRequest), OrderNow());
  return 1;
}

// The slots of a message, as creatures here, through CInfGame::UpdateCharacterPartyOrder. False: a broken message.
bool TakeOrder(const uint8_t* msg, int size, int16_t* waiting) {
  const uint32_t head = At<uint32_t>(sym::kVaNetHeader);
  party::OrderPacket o;
  if (size < 0 || static_cast<uint32_t>(size) < head || !party::ReadOrder(msg + head, static_cast<uint32_t>(size) - head, &o)) {
    Log("party: a party order message of %d bytes is too short, not used", size);
    return false;
  }
  ++g_got;
  int32_t slots[party::kNetSlots];
  for (int i = 0; i < party::kNetSlots; ++i) slots[i] = LocalOf(o.slots[i]);
  if (!o.big)  // a sender without our nine slots: the ones it does not know stay
    for (int i = party::kEngineSlots; i < party::kNetSlots; ++i) slots[i] = At<int32_t>(Game() + sym::party::kNewFixed + 4 * i);
  g_big += o.big;
  std::vector<int32_t> list;
  for (const auto& n : o.waiting) list.push_back(LocalOf(n));
  using UpdateFn = void(__fastcall*)(uint64_t, int32_t*, int16_t, int32_t*);
  Call<UpdateFn>(sym::kRvaUpdatePartyOrder)(Game(), slots, static_cast<int16_t>(list.size()), list.empty() ? nullptr : list.data());
  *waiting = static_cast<int16_t>(list.size());
  return true;
}

// CBaldurMessage::OnCharacterPartyOrderAnnounce (win 14014A620): a guest hears it from the host.
uint8_t __fastcall OnOrderAnnounce(uint64_t, int from, const uint8_t* msg, int size) {
  if (!Connected() || Hosting() || !Game() || from != At<uint8_t>(Net() + sym::kOffChitinHostIndex)) return 0;
  int16_t n = 0;
  if (!TakeOrder(msg, size, &n)) return 0;
  const uint64_t world = At<uint64_t>(Baldur() + sym::kOffChitinWorldScreen);
  if (world && At<uint64_t>(Baldur() + sym::kOffChitinActiveEngine) == world && At<int32_t>(world + sym::kOffWorldPickOpen)) {
    At<int16_t>(Game() + sym::kOffGamePickCount) = n;
    At<int32_t>(world + sym::kOffWorldPickCount) = -1;
    Call<void(__fastcall*)(uint64_t)>(sym::kRvaResetPickParty)(world);
  }
  return 1;
}

// CBaldurMessage::OnCharacterPartyOrderRequest (win 14014A810): the host hears a guest's wish.
uint8_t __fastcall OnOrderRequest(uint64_t, int, const uint8_t* msg, int size) {
  if (!Connected() || !Hosting() || !Game()) return 0;
  int16_t n = 0;
  return TakeOrder(msg, size, &n) ? 1 : 0;
}

// --- the settings (CMultiplayerSettings) ---

using PackFn = void(__fastcall*)(uint64_t, uint8_t**, int*);
using ReadFn = void(__fastcall*)(uint64_t, const uint8_t*, int);
PackFn g_pack = nullptr;
ReadFn g_read = nullptr;

// Settings::Marshal: one caller, which sends *size bytes and deletes them.
void __fastcall SettingsPack(uint64_t self, uint8_t** data, int* size) {
  g_pack(self, data, size);
  if (!*data || *size <= 0) return;
  party::PutStatus(*data, static_cast<size_t>(*size), reinterpret_cast<const uint8_t*>(self + sym::kOffMpStatus));
  party::SettingsTail t;
  for (int i = 0; i < party::kExtraSlots; ++i) {
    const int s = party::kEngineSlots + i;
    t.player[i] = At<int32_t>(self + sym::kOffMpControlled + 4 * s);
    t.ready[i] = At<uint8_t>(self + sym::kOffMpReady + s);
    t.status[i] = At<uint8_t>(self + sym::kOffMpStatus + s);
  }
  const std::string tail = party::PackSettingsTail(t);
  auto* more = Call<uint8_t*(__fastcall*)(size_t)>(sym::kRvaOperatorNew)(*size + tail.size());
  if (!more) return;
  std::memcpy(more, *data, *size);
  std::memcpy(more + *size, tail.data(), tail.size());
  Call<void(__fastcall*)(void*)>(sym::kRvaOperatorDelete)(*data);
  *data = more;
  *size += static_cast<int>(tail.size());
  ++g_tails_sent;
}

void __fastcall SettingsRead(uint64_t self, const uint8_t* msg, int size) {
  party::SettingsTail t;
  const bool have = size > 0 && party::ReadSettingsTail(msg, static_cast<size_t>(size), &t);
  g_read(self, msg, size);  // a refresh in it clears all nine first
  if (!have) {
    if (!g_no_tail++) Log("party: the host's settings have no slots past the sixth: it runs without the big party");
    return;
  }
  ++g_tails_got;
  const bool may_ask = At<uint8_t>(self + sym::kOffMpInArea) == 1 || At<uint8_t>(self + sym::kOffMpStarted) != 0;
  for (int i = 0; i < party::kExtraSlots; ++i) {
    const int s = party::kEngineSlots + i;
    At<uint8_t>(self + sym::kOffMpReady + s) = t.ready[i];
    uint8_t& status = At<uint8_t>(self + sym::kOffMpStatus + s);
    switch (party::OnSlotStatus(status, t.status[i], may_ask)) {
      case party::SlotStep::Ask:
        Call<void(__fastcall*)(uint64_t, uint16_t, int, uint8_t)>(sym::kRvaDemandSlot)(
            Baldur() + sym::kOffChitinBaldurMessage, static_cast<uint16_t>(s), 0, At<uint8_t>(Net() + sym::kOffChitinHostIndex));
        break;
      case party::SlotStep::Clear:
        Call<void(__fastcall*)(uint64_t, int)>(sym::kRvaClearSlot)(Game(), s);
        break;
      case party::SlotStep::None: break;
    }
    status = t.status[i];
    At<int32_t>(self + sym::kOffMpControlled + 4 * s) = t.player[i];
  }
}

// Hosting a saved game: while it loads every slot is the host's, then the players' slots come back (win 140246FA0,
// 140246690; the engine's copy lay where ready and status are now).
int32_t g_kept[party::kNetSlots];
void __fastcall KeepPlayers(uint64_t self, int32_t host) {
  for (int i = 0; i < party::kNetSlots; ++i) {
    int32_t& p = At<int32_t>(self + sym::kOffMpControlled + 4 * i);
    g_kept[i] = p;
    p = host;
  }
}
void __fastcall PlayersBack(uint64_t self) {
  for (int i = 0; i < party::kNetSlots; ++i) At<int32_t>(self + sym::kOffMpControlled + 4 * i) = g_kept[i];
}

// The lobby screen's texts per slot moved to the end of the grown object (tools/party_patches.tsv): empty CStrings there.
using ScreenCtorFn = uint64_t(__fastcall*)(uint64_t);
ScreenCtorFn g_screen = nullptr;
uint64_t __fastcall LobbyCtor(uint64_t self) {
  const uint64_t r = g_screen(self);
  for (uint32_t o = sym::kOffLobbyTexts; o < sym::kSizeLobby; o += 8) At<uint64_t>(self + o) = At<uint64_t>(sym::kVaEmptyCString);
  return r;
}

constexpr uint32_t kNeeded[] = {
    sym::kRvaOrderAnnounce, sym::kRvaOrderRequest,  sym::kRvaOnOrderAnnounce, sym::kRvaOnOrderRequest,  sym::kRvaSettingsPack,
    sym::kRvaSettingsRead,  sym::kRvaKeepCall,      sym::kRvaBackCall,        sym::kRvaLobbyCtorCall,   sym::kRvaDemandSlot,
    sym::kRvaClearSlot,     sym::kRvaRemoteFind,    sym::kRvaNetSendTyped,    sym::kRvaSendFullSettings, sym::kRvaResetPickParty,
    sym::kRvaOperatorNew,   sym::kRvaOperatorDelete, sym::kRvaUpdatePartyOrder};

}  // namespace

bool PartyNetFits() {
  for (uint32_t r : kNeeded) {
    const sym::Symbol* s = Find(r);
    if (!s || !CheckSymbol(*s)) {
      Log("party: %s differs from the manifest", s ? s->name : "a multiplayer function");
      return false;
    }
  }
  return true;
}

bool InstallPartyNet() {
  auto hook = [](uint32_t rva, size_t n, auto fn) { return InlineHook(*Find(rva), n, reinterpret_cast<void*>(fn)); };
  bool ok = hook(sym::kRvaOrderAnnounce, 10, &OrderAnnounce) != 0;
  ok &= hook(sym::kRvaOrderRequest, 10, &OrderRequest) != 0;
  ok &= hook(sym::kRvaOnOrderAnnounce, 8, &OnOrderAnnounce) != 0;
  ok &= hook(sym::kRvaOnOrderRequest, 8, &OnOrderRequest) != 0;
  g_pack = reinterpret_cast<PackFn>(hook(sym::kRvaSettingsPack, 15, &SettingsPack));
  g_read = reinterpret_cast<ReadFn>(hook(sym::kRvaSettingsRead, 16, &SettingsRead));
  ok &= RedirectCall(*Find(sym::kRvaKeepCall), reinterpret_cast<void*>(&KeepPlayers)) != 0;
  ok &= RedirectCall(*Find(sym::kRvaBackCall), reinterpret_cast<void*>(&PlayersBack)) != 0;
  g_screen = reinterpret_cast<ScreenCtorFn>(RedirectCall(*Find(sym::kRvaLobbyCtorCall), reinterpret_cast<void*>(&LobbyCtor)));
  return ok && g_pack && g_read && g_screen;
}

void ClearNewSettings(uint8_t* game) {
  const uint64_t s = reinterpret_cast<uint64_t>(game) + sym::kOffGameMpSettings;
  for (int i = party::kEngineSlots; i < party::kNetSlots; ++i) {
    At<int32_t>(s + sym::kOffMpControlled + 4 * i) = At<int32_t>(s + sym::kOffMpControlled + 4 * 5);
    At<uint8_t>(s + sym::kOffMpReady + i) = 0;
    At<uint8_t>(s + sym::kOffMpStatus + i) = 0;
  }
}

std::string PartyNetState() {
  char b[128];
  std::snprintf(b, sizeof b, "sent=%d got=%d big=%d tails=%d/%d slots=", g_sent, g_got, g_big, g_tails_sent, g_tails_got);
  std::string s = b;
  if (!Game()) return s;
  const uint64_t m = Game() + sym::kOffGameMpSettings;
  for (int i = 0; i < party::kNetSlots; ++i) {
    std::snprintf(b, sizeof b, "%s%d:%d:%d", i ? "," : "", At<int32_t>(m + sym::kOffMpControlled + 4 * i),
                  At<uint8_t>(m + sym::kOffMpReady + i), At<uint8_t>(m + sym::kOffMpStatus + i));
    s += b;
  }
  return s;
}

}  // namespace pstf::engine
