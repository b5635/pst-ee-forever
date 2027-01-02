// SPDX-License-Identifier: GPL-2.0-or-later
// L0 tests for turn-based fights in multiplayer: the packets (turn_sync.h) and the guest's mirror of the host's order.
#include "mini_test.h"
#include "modules/tbc/director.h"
#include "modules/tbc/turn_sync.h"

using namespace pstf::tbc;
using namespace pstf::net;

namespace {
NetSnapshot Fight() {
  NetSnapshot s;
  s.running = true, s.fight = 3, s.round = 2, s.move_feet = 40, s.effect_ticks = 90, s.opportunity = false;
  s.why = "one side is gone";
  s.who.push_back({{7, 0x10014}, false, true, true, true, 9, 7, 2, 0, 0});
  s.who.push_back({{8, 0x20022}, true, false, true, false, 4, -3, 1, 2, 5551});
  s.acting = {{8, 0x20022}};
  return s;
}
}  // namespace

TEST_CASE("turn sync: a snapshot arrives as it was sent") {
  const std::string b = Fight().Pack();
  CHECK(static_cast<uint8_t>(b[0]) != 0xFF);  // 0xFF would make it an engine message
  CHECK(IsNetPacket(reinterpret_cast<const uint8_t*>(b.data()), b.size()));
  NetReader r(b);
  CHECK(r.Ours() && r.version == kNetVersion && r.type == NetMsg::Snapshot);
  NetSnapshot s;
  CHECK(s.Read(r));
  CHECK(s.running && s.turn_based && s.maneuvers && !s.opportunity && s.run);
  CHECK(s.fight == 3 && s.round == 2 && s.move_feet == 40 && s.effect_ticks == 90 && s.why == "one side is gone");
  CHECK(s.who.size() == 2 && s.acting.size() == 1 && s.acting[0] == s.who[1].id);
  CHECK(s.who[1].hostile && !s.who[1].done && s.who[1].started && !s.who[1].player && s.who[1].initiative == -3 && s.who[1].swarm == 5551);
  CHECK(s.who[0].done && s.who[0].own_rounds == 2 && s.who[1].first_round == 2);
  CHECK(s.who[0].player);
  CHECK(s.Pack() == b);
}

TEST_CASE("turn sync: a cut or padded packet is refused, whatever its length") {
  const std::string b = Fight().Pack();
  for (size_t n = 0; n < b.size(); ++n) {
    const std::string cut = b.substr(0, n);
    NetReader r(cut);
    NetSnapshot s;
    CHECK(!r.Ours() || !s.Read(r));
  }
  const std::string more = b + "x";
  NetReader r(more);
  NetSnapshot s;
  CHECK(!s.Read(r));
}

TEST_CASE("turn sync: a player's chat line is not ours") {
  const std::string chat = std::string("\x08pstf-nex\x05hello", 15), hi = std::string("\x05Guest\x02hi", 9);
  CHECK(!IsNetPacket(reinterpret_cast<const uint8_t*>(chat.data()), chat.size()));
  CHECK(!IsNetPacket(reinterpret_cast<const uint8_t*>(hi.data()), hi.size()));
  CHECK(!IsNetPacket(nullptr, 0));
}

TEST_CASE("turn sync: the small messages") {
  const NetId a{1, 100}, b{2, -5};
  { NetEndTurn m{4, 9, a, true, false, true}, o; const std::string p = m.Pack(); NetReader r(p);
    CHECK(r.type == NetMsg::EndTurn && o.Read(r) && o.fight == 4 && o.round == 9 && o.id == a && o.walked && !o.swung && o.cast); }
  { NetBudget m{a, 155, 310, true, false, 3, 1}, o; const std::string p = m.Pack(); NetReader r(p); CHECK(o.Read(r) && o == m); }
  { NetStance m; m.id = b, m.prone = m.asleep = true, m.blocks = 2, m.takedown = 1; NetStance o; const std::string p = m.Pack();
    NetReader r(p); CHECK(o.Read(r) && o.Same(m) && o.id == b); m.takedown = 9; const std::string q = m.Pack(); NetReader r2(q); CHECK(!o.Read(r2)); }
  { NetPair m{a, b, 2}, o; const std::string p = m.Pack(NetMsg::Trip); NetReader r(p); CHECK(r.type == NetMsg::Trip && o.Read(r) && o.a == a && o.b == b && o.arg == 2); }
  { NetText m{a, 3, 0xABCDEF, 12, true, "12"}, o; const std::string p = m.Pack(); NetReader r(p);
    CHECK(o.Read(r) && o.kind == 3 && o.color == 0xABCDEF && o.value == 12 && o.weapon && o.text == "12"); }
  { NetRoll m; m.actor = a, m.target = b, m.success = m.quiet = true, m.roll = 17, m.total = -2, m.needs = 11; NetRoll o;
    const std::string p = m.Pack(); NetReader r(p); CHECK(o.Read(r) && o.success && o.quiet && !o.save && o.roll == 17 && o.total == -2 && o.needs == 11); }
  { NetShot m{a, b, -1, 40}, o; const std::string p = m.Pack(); NetReader r(p);
    CHECK(r.type == NetMsg::Shot && o.Read(r) && o.actor == a && o.target == b && o.x == -1 && o.y == 40); }
  { NetFx m{2, b, -7, 900, true}, o; const std::string p = m.Pack(); NetReader r(p);
    CHECK(o.Read(r) && o.kind == 2 && o.x == -7 && o.y == 900 && o.saved); }
}

TEST_CASE("turn sync: a long text is cut between letters") {
  NetText m, o;
  m.text = std::string(kNetMaxText - 1, 'a') + "\xC3\xA9";  // the two bytes of e-acute over the limit
  const std::string p = m.Pack();
  NetReader r(p);
  CHECK(o.Read(r) && o.text == std::string(kNetMaxText - 1, 'a'));
}

TEST_CASE("turn sync: End Turn counts once, for the turn it was said in") {
  const NetEndTurn e{4, 9, {1, 100}, false, false, false};
  CHECK(EndTurnCounts(e, true, 4, 9, true));
  CHECK(!EndTurnCounts(e, true, 4, 9, false));   // said twice: it no longer acts
  CHECK(!EndTurnCounts(e, true, 4, 10, true));   // an old one in its next turn
  CHECK(!EndTurnCounts(e, true, 5, 9, true));
  CHECK(!EndTurnCounts(e, false, 4, 9, true));
}

TEST_CASE("turn sync: sounds by name are ours only") {
  CHECK(NetSoundName("PFSNDRUN") && NetSoundName("PFSNDBLK"));
  CHECK(!NetSoundName("PFSND") && !NetSoundName("X') os.e") && !NetSoundName("PFSND')x") && !NetSoundName("CHA_FM01"));
}

TEST_CASE("turn sync: players who went silent") {
  NetPeers p;
  CHECK(!p.Here(2, 1000));
  p.Heard(2, 1000);
  CHECK(p.Here(2, 1000 + kPeerSilentMs - 1) && !p.Here(2, 1000 + kPeerSilentMs) && !p.Here(3, 1000));
  p.Heard(2, 20000);
  CHECK(p.Here(2, 21000) && p.seen.size() == 1);
  CHECK(RoleOf(false, true) == NetRole::Alone && RoleOf(true, true) == NetRole::Host && RoleOf(true, false) == NetRole::Guest);
}

TEST_CASE("turn sync: the guest's director follows the host's through a whole fight") {
  Director host(77, 51), guest(1, 51);
  host.Start({{1, Side::Party, 0, 2, 0, 0, true}, {2, Side::Party, 0, 2, 0, 0, true}, {3, Side::Hostile, 0, 2, 0},
              {4, Side::Hostile, 0, 2, 0}}, 0);
  const auto same = [&] {
    guest.Mirror(host.All(), host.Round(), host.Acting(), host.Running());
    return guest.Order() == host.Order() && guest.Acting() == host.Acting() && guest.Round() == host.Round() &&
           guest.Current() == host.Current() && guest.Running() == host.Running();
  };
  CHECK(same());
  for (int i = 0; i < 9; ++i) {
    CHECK(host.EndTurn(host.Current()));
    CHECK(same());
  }
  host.Remove(3);
  CHECK(same() && guest.Order().size() == 3);
  host.Join({5, Side::Hostile, 0, 2, 0, 0, false});
  CHECK(same() && guest.Find(5) && guest.Find(5)->first_round == host.Find(5)->first_round);
  host.Remove(4), host.Remove(5);
  CHECK(same() && !guest.Running() && guest.Current() == -1);
}

TEST_CASE("net: a line longer than one text goes in pieces") {
  std::string line = "[PFCG:" + std::string(193, 'x') + "\xC3\xA9" + std::string(300, 'y') + "]", got;
  for (const std::string& s : {line, std::string("short"), std::string()}) {
    const std::string p = PackLong(NetMsg::Chargen, s);
    NetReader r(p);
    CHECK(r.type == NetMsg::Chargen && ReadLong(r, &got) && got == s);
  }
  const std::string cut = PackLong(NetMsg::Chargen, line).substr(0, 260);
  NetReader r(cut);
  CHECK(!ReadLong(r, &got));
}
