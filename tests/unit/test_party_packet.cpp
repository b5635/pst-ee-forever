// SPDX-License-Identifier: GPL-2.0-or-later
// The nine party slots in the engine's multiplayer messages (engine/party_packet.h).
#include "engine/party_packet.h"
#include "mini_test.h"

using namespace pstf::party;

namespace {
const uint8_t* U(const std::string& s) { return reinterpret_cast<const uint8_t*>(s.data()); }
OrderPacket Nine() {
  OrderPacket o;
  for (int i = 0; i < kNetSlots; ++i) o.slots[i] = {1 + i % 3, 0x140000 + i};
  o.waiting = {{2, 77}, {0, -1}};
  return o;
}
}  // namespace

TEST_CASE("party packet: nine slots and the waiting list come back as sent") {
  const OrderPacket o = Nine();
  const std::string s = PackOrder(o);
  CHECK(s.size() == 48 + 1 + 16 + 4 + 24);
  OrderPacket r;
  CHECK(ReadOrder(U(s), s.size(), &r) && r.big);
  for (int i = 0; i < kNetSlots; ++i) CHECK(r.slots[i] == o.slots[i]);
  CHECK(r.waiting == o.waiting);
}

TEST_CASE("party packet: the first six are where the engine has them, and its own message still reads") {
  const std::string s = PackOrder(Nine());
  int32_t v[2];
  std::memcpy(v, s.data() + 5 * 8, 8);
  CHECK(v[0] == 3 && v[1] == 0x140005 && s[48] == 2);
  OrderPacket r;
  CHECK(ReadOrder(U(s), 48 + 1 + 16, &r) && !r.big);  // as the engine sends it
  CHECK(r.slots[5].object == 0x140005 && r.slots[6] == SlotName{} && r.waiting.size() == 2);
  for (size_t n = 0; n < 65; ++n) CHECK(!ReadOrder(U(s), n, &r));  // cut short: refused
  CHECK(ReadOrder(U(s), s.size() - 1, &r) && !r.big);              // a torn tail is no tail
}

TEST_CASE("party packet: the settings' tail sits at the message's end") {
  SettingsTail t;
  t.player[0] = 1, t.player[2] = 70000, t.ready[1] = 1, t.status[0] = 1, t.status[2] = 2;
  const std::string s = std::string(200, 'x') + PackSettingsTail(t);
  CHECK(s.size() == 200 + kSettingsTailSize && kSettingsTailSize == 22);
  SettingsTail r;
  CHECK(ReadSettingsTail(U(s), s.size(), &r));
  CHECK(r.player[0] == 1 && r.player[2] == 70000 && r.ready[1] == 1 && r.ready[0] == 0 && r.status[0] == 1 && r.status[2] == 2);
  CHECK(!ReadSettingsTail(U(s), 200, &r) && !ReadSettingsTail(U(s), 5, &r));
}

TEST_CASE("party packet: what a guest does when a slot's state changes") {
  CHECK(OnSlotStatus(0, 1, true) == SlotStep::Ask);
  CHECK(OnSlotStatus(2, 1, true) == SlotStep::Ask);
  CHECK(OnSlotStatus(0, 1, false) == SlotStep::None);  // still in the lobby
  CHECK(OnSlotStatus(1, 1, true) == SlotStep::None);
  CHECK(OnSlotStatus(1, 0, true) == SlotStep::Clear);
  CHECK(OnSlotStatus(1, 2, false) == SlotStep::Clear);
  CHECK(OnSlotStatus(2, 0, true) == SlotStep::None);
}

TEST_CASE("party packet: the six states go where the engine's reader looks for them") {
  std::string s(186, 'x');
  const uint8_t status[kNetSlots] = {1, 2, 0, 1, 0, 2, 1, 1, 1};
  CHECK(PutStatus(reinterpret_cast<uint8_t*>(&s[0]), s.size(), status));
  CHECK(kSettingsStatus == 137 && s.substr(136, 8) == std::string("x\1\2\0\1\0\2x", 8));
  CHECK(!PutStatus(reinterpret_cast<uint8_t*>(&s[0]), 142, status));
}
