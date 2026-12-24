// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/net/net_bus.h"

#include <windows.h>

#include <map>
#include <vector>

#include "core/log.h"
#include "core/text_en.h"
#include "core/tick.h"
#include "engine/frame.h"
#include "engine/lua.h"
#include "engine/net_link.h"
#include "engine/sprites.h"
#include "modules/dev/lua_bridge.h"

#ifndef PSTF_VERSION
#define PSTF_VERSION "dev"
#endif

namespace pstf::net {
namespace {

struct G {
  bool on = false;
  NetRole role = NetRole::Alone;
  int32_t self = 0;
  MsgFn fn[static_cast<size_t>(NetMsg::Count)] = {};
  std::vector<void (*)(NetRole)> roles;
  NetPeers peers;
  NetSenders senders;
  std::map<int32_t, NetHello> said;  // player -> its last Hello (a difference is told once)
  uint32_t hello_at = 0;
  std::map<NetId, int32_t> local;    // every object this PC has, made when first asked for in a tick
  bool local_fresh = false;
  std::map<std::string, int> rules, host_rules;
  bool rules_changed = false;
  uint32_t bad = 0, unknown = 0, early = 0;
  uint32_t by_type[static_cast<size_t>(NetMsg::Count)] = {}, sent_type[static_cast<size_t>(NetMsg::Count)] = {};
} g;

void Tell(const std::string& text) {
  Log("net: %s", text.c_str());
  engine::LuaDoString(("Infinity_DisplayString(" + engine::LuaQuote(text) + ")").c_str());
}

void HeardHello(int32_t place, NetReader& r) {
  NetHello h;
  if (!h.Read(r) || h.player <= 0) return;
  const int32_t from = h.player;
  g.senders.Hello(place, from);
  const bool known = g.said.count(from) != 0;
  g.peers.Heard(from, GetTickCount());
  g.said[from] = h;
  if (known) return;
  Log("net: player %d has the mod: version %s, world tick %u ms (ours %s, %u ms)", from, h.version.c_str(), h.tick_ms,
      PSTF_VERSION, engine::InterpTickMs());
  if (h.version != PSTF_VERSION) Tell(Txf(T::net_version, {h.version, PSTF_VERSION}));
  if (h.tick_ms != engine::InterpTickMs()) Tell(Tx(T::net_speed));
}

void SendRules() {
  NetWriter w(NetMsg::Rules);
  w.U8(static_cast<uint32_t>(g.rules.size()));
  for (const auto& kv : g.rules) w.Str(kv.first), w.I32(kv.second);
  Send(w.Bytes());
  g.rules_changed = false;
}
void HeardRules(int32_t from, NetReader& r) {
  if (g.role != NetRole::Guest) return;
  std::map<std::string, int> m;
  for (uint32_t n = r.U8(); n > 0; --n) {
    const std::string k = r.Str();
    m[k] = r.I32();
  }
  if (!r.Done() || m == g.host_rules) return;
  g.host_rules = m;
  std::string t;
  for (const auto& kv : m) t += " " + kv.first + "=" + std::to_string(kv.second);
  Log("net: the host's rules (player %d):%s", from, t.c_str());
}

bool Ours(const uint8_t* p, size_t n) { return IsNetPacket(p, n); }
void Arrived(int32_t from, const std::string& packet) {
  NetReader r(packet);
  const size_t t = static_cast<size_t>(r.type);
  if (!r.Ok() || t >= static_cast<size_t>(NetMsg::Count)) {
    ++g.bad;
    return;
  }
  ++g.by_type[t];
  // Another protocol: only its Hello is read, which tells the player that the versions differ.
  if (r.version != kNetVersion && r.type != NetMsg::Hello) {
    ++g.bad;
    return;
  }
  if (!g.fn[t]) {
    ++g.unknown;
    return;
  }
  const int32_t player = g.senders.Player(from);
  if (r.type == NetMsg::Hello) g.fn[t](from, r);
  else if (player) g.fn[t](player, r);
  else ++g.early;  // its Hello is on the way; what matters is sent again
}

void Tick(uint64_t) {
  g.local_fresh = false;
  const NetRole now = RoleOf(engine::NetConnected(), engine::NetHosting());
  const int32_t self = engine::NetLocalPlayer();
  if (now != g.role || self != g.self) {
    const char* kName[] = {"no session", "host", "guest"};
    Log("net: %s (player %d)", kName[static_cast<int>(now)], self);
    g.role = now, g.self = self;
    g.peers = NetPeers{};
    g.senders = NetSenders{};
    g.said.clear();
    g.host_rules.clear();
    g.hello_at = 0;
    for (auto fn : g.roles) fn(now);
  }
  engine::NetPump();
  if (g.role == NetRole::Alone) return;
  if (g.rules_changed && g.role == NetRole::Host) SendRules();
  const uint32_t ms = GetTickCount();
  if (g.hello_at && ms - g.hello_at < kHelloMs) return;
  g.hello_at = ms | 1u;
  NetHello h;
  h.player = g.self, h.tick_ms = engine::InterpTickMs(), h.version = PSTF_VERSION;
  Send(h.Pack());
  if (g.role == NetRole::Host) SendRules();
}

// PSTF_Net([id]) -> "role=host player=1 peers=2 sent=.. got=.. bad=.. unknown=.. largest=.. types=2:5/7,.." (message
// type: sent/got); with an id also " id=owner:object mine=1 back=<the local id its name leads to>".
int __cdecl LuaNet(engine::LuaState* L) {
  const char* kName[] = {"alone", "host", "guest"};
  const engine::NetStats& s = engine::NetCounters();
  std::string t = std::string("role=") + kName[static_cast<int>(g.role)] + " player=" + std::to_string(g.self) +
                  " peers=" + std::to_string(g.peers.seen.size()) + " sent=" + std::to_string(s.sent) + "/" +
                  std::to_string(s.sent_bytes) + " got=" + std::to_string(s.got) + "/" + std::to_string(s.got_bytes) +
                  " bad=" + std::to_string(g.bad) + " unknown=" + std::to_string(g.unknown) + " early=" + std::to_string(g.early) +
                  " largest=" + std::to_string(s.largest) + " types=";
  for (size_t i = 1; i < static_cast<size_t>(NetMsg::Count); ++i)
    if (g.by_type[i] || g.sent_type[i])
      t += std::to_string(i) + ":" + std::to_string(g.sent_type[i]) + "/" + std::to_string(g.by_type[i]) + ",";
  if (engine::LuaTop(L) >= 1) {
    const int32_t id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
    const NetId n = IdOf(id);
    t += " id=" + std::to_string(n.player) + ":" + std::to_string(n.object) + " mine=" + (Mine(id) ? "1" : "0") +
         " back=" + std::to_string(Local(n));
  }
  Log("lua: PSTF_Net -> %s", t.c_str());
  engine::LuaPushString(L, t.c_str());
  return 1;
}

}  // namespace

void InstallNetBus(const IniMap& ini) {
  if (!IniBool(ini, "mp.enabled", false) || IniBool(ini, "party.enabled", false)) return;  // as mp_module.cpp
  if (!engine::InstallNetLink(&Ours, &Arrived)) return;
  if (!AddTickHandler(&Tick, "net")) return;
  On(NetMsg::Hello, &HeardHello);
  On(NetMsg::Rules, &HeardRules);
  dev::AddLuaFunction("PSTF_Net", &LuaNet);
  g.on = true;
  Log("net: messages between the players ready (turns, rolls, effects), version %s", PSTF_VERSION);
}

void On(NetMsg m, MsgFn fn) { g.fn[static_cast<size_t>(m)] = fn; }
void OnRole(void (*fn)(NetRole)) { g.roles.push_back(fn); }

bool Send(const std::string& packet) {
  if (!g.on || g.role == NetRole::Alone) return false;
  NetReader r(packet);
  if (r.Ok() && static_cast<size_t>(r.type) < static_cast<size_t>(NetMsg::Count)) ++g.sent_type[static_cast<size_t>(r.type)];
  return engine::NetSend(packet);
}

NetRole Role() { return g.role; }
bool Mine(int32_t id) { return g.role == NetRole::Alone || engine::InControl(id); }
NetId IdOf(int32_t id) {
  engine::NetName n;
  if (!engine::NetNameOf(id, &n)) return {};
  return {n.player, n.object};
}
int32_t Local(const NetId& id) {
  if (id.object == -1) return -1;
  if (!g.local_fresh) {
    g.local_fresh = true;
    g.local.clear();
    for (const auto& s : engine::AllSprites()) g.local[IdOf(s.id)] = s.id;
    for (const auto& o : engine::AllObjects()) g.local.emplace(IdOf(o.id), o.id);
  }
  const auto it = g.local.find(id);
  return it == g.local.end() ? -1 : it->second;
}
void SetRule(const char* name, int value) {
  g.rules[name] = value;
  g.rules_changed = true;
}
int Rule(const char* name, int own) {
  if (g.role != NetRole::Guest) return own;
  const auto it = g.host_rules.find(name);
  return it == g.host_rules.end() ? own : it->second;
}
bool PeerHere(int32_t player) { return player == g.self || g.peers.Here(player, GetTickCount()); }

}  // namespace pstf::net
