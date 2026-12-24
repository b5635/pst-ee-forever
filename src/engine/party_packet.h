// SPDX-License-Identifier: GPL-2.0-or-later
// The big party in the engine's own multiplayer messages (pure). Two of them list the six party slots: the party order
// (win 140146670 / 1401469F0 send it, 14014A620 / 14014A810 read it) and the settings (win 140245F70 packs, 140247160 reads).
// We keep the engine's six where they are and put slots 7 to 9 behind the message's end, after a mark: a reader finds them by the
// message's size, and one that does not know them reads the first six as before.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace pstf::party {

constexpr int kNetSlots = 9, kEngineSlots = 6, kExtraSlots = kNetSlots - kEngineSlots;
constexpr char kOrderMark[4] = {'P', 'F', 'O', '9'}, kSettingsMark[4] = {'P', 'F', 'S', '9'};

// A creature's name for all PCs: the owner's player id and the object's number there (0, -1 = an empty slot).
struct SlotName {
  int32_t owner = 0, object = -1;
};
inline bool operator==(const SlotName& a, const SlotName& b) { return a.owner == b.owner && a.object == b.object; }

struct OrderPacket {
  SlotName slots[kNetSlots];
  std::vector<SlotName> waiting;  // the engine's list of those who want to join (CInfGame +0xA260, count +0xA268)
  bool big = false;               // read: the sender put slots 7 to 9 in it
};

namespace packet_detail {
inline void Put(std::string& s, const void* p, size_t n) { s.append(static_cast<const char*>(p), n); }
inline void Put(std::string& s, const SlotName& n) { Put(s, &n.owner, 4), Put(s, &n.object, 4); }
inline SlotName Get(const uint8_t* p) {
  SlotName n;
  std::memcpy(&n.owner, p, 4), std::memcpy(&n.object, p + 4, 4);
  return n;
}
}  // namespace packet_detail

// The message's body (the engine puts its three header bytes in front).
inline std::string PackOrder(const OrderPacket& o) {
  using namespace packet_detail;
  std::string s;
  for (int i = 0; i < kEngineSlots; ++i) Put(s, o.slots[i]);
  const size_t n = o.waiting.size() > 255 ? 255 : o.waiting.size();
  s += static_cast<char>(n);
  for (size_t i = 0; i < n; ++i) Put(s, o.waiting[i]);
  Put(s, kOrderMark, 4);
  for (int i = kEngineSlots; i < kNetSlots; ++i) Put(s, o.slots[i]);
  return s;
}

// `body` = the message after its header. False: shorter than it says it is.
inline bool ReadOrder(const uint8_t* body, size_t size, OrderPacket* out) {
  using namespace packet_detail;
  *out = OrderPacket{};
  constexpr size_t kHead = 8 * kEngineSlots + 1, kTail = 4 + 8 * kExtraSlots;
  if (size < kHead) return false;
  for (int i = 0; i < kEngineSlots; ++i) out->slots[i] = Get(body + 8 * i);
  const size_t n = body[kHead - 1], end = kHead + 8 * n;
  if (size < end) return false;
  for (size_t i = 0; i < n; ++i) out->waiting.push_back(Get(body + kHead + 8 * i));
  if (size >= end + kTail && std::memcmp(body + end, kOrderMark, 4) == 0) {
    out->big = true;
    for (int i = 0; i < kExtraSlots; ++i) out->slots[kEngineSlots + i] = Get(body + end + 4 + 8 * i);
  }
  return true;
}

// Slots 7 to 9 of the settings: who controls the character, its Ready mark, its state (0 empty, 1 there, 2 being made).
struct SettingsTail {
  int32_t player[kExtraSlots] = {};
  uint8_t ready[kExtraSlots] = {}, status[kExtraSlots] = {};
};
constexpr size_t kSettingsTailSize = 4 + 6 * kExtraSlots;

inline std::string PackSettingsTail(const SettingsTail& t) {
  using namespace packet_detail;
  std::string s;
  Put(s, kSettingsMark, 4), Put(s, t.player, sizeof t.player), Put(s, t.ready, sizeof t.ready), Put(s, t.status, sizeof t.status);
  return s;
}
// The state of slots 4 to 6 in the engine's own part. Marshal reads each with a one byte displacement (win 14024612B, 140246139,
// 14024614D) and the moved bytes lie past +0x7F, out of its reach: written after it. `data` = the message without its header: two bytes,
// eight, 20 for each of six players, one, six Ready marks, then the states (CMultiplayerSettings::Marshal, win 140245FC2..140246152).
constexpr size_t kSettingsStatus = 2 + 8 + 6 * 20 + 1 + 6;
inline bool PutStatus(uint8_t* data, size_t size, const uint8_t* status) {
  if (size < kSettingsStatus + kEngineSlots) return false;
  std::memcpy(data + kSettingsStatus, status, kEngineSlots);
  return true;
}
// `msg`, `size` = the whole message, header included.
inline bool ReadSettingsTail(const uint8_t* msg, size_t size, SettingsTail* out) {
  if (size < kSettingsTailSize) return false;
  const uint8_t* p = msg + size - kSettingsTailSize;
  if (std::memcmp(p, kSettingsMark, 4) != 0) return false;
  std::memcpy(out->player, p + 4, sizeof out->player);
  std::memcpy(out->ready, p + 4 + sizeof out->player, sizeof out->ready);
  std::memcpy(out->status, p + 4 + sizeof out->player + sizeof out->ready, sizeof out->status);
  return true;
}

// What a guest does with a slot whose state changed, as the engine does for the first six (win 14024738A..1402473FE).
enum class SlotStep { None, Ask, Clear };
inline SlotStep OnSlotStatus(uint8_t old_status, uint8_t new_status, bool may_ask) {
  if (old_status == new_status) return SlotStep::None;
  if (new_status == 1) return may_ask ? SlotStep::Ask : SlotStep::None;
  return old_status == 1 ? SlotStep::Clear : SlotStep::None;
}

}  // namespace pstf::party
