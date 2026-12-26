// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/rolls/roll_sync.h"

#include <cstdio>

#include "core/log.h"
#include "core/text_en.h"
#include "engine/lua.h"
#include "modules/dev/lua_bridge.h"
#include "modules/dlgroll/roll_logic.h"
#include "modules/net/net_bus.h"
#include "modules/rolls/roll_panel.h"

namespace pstf::rolls {
namespace {

int32_t g_from = 0;  // whose roll the panel here shows

void Run(const std::string& code) {
  const std::string err = engine::LuaDoString(code.c_str());
  if (!err.empty()) Log("rolls: shared panel: %s", err.c_str());
}

// PSTF_RollShare(kind, stat, mod, dc): our panel opened (roll_menu.cpp pstfDrOpen).
int __cdecl LuaShare(engine::LuaState* L) {
  NetRollOpen o;
  o.kind = static_cast<RollKind>(static_cast<int>(engine::LuaNumberArg(L, 1, 0)));
  o.stat = static_cast<uint32_t>(engine::LuaNumberArg(L, 2, 0));
  o.mod = static_cast<int32_t>(engine::LuaNumberArg(L, 3, 0));
  o.dc = static_cast<int32_t>(engine::LuaNumberArg(L, 4, 0));
  net::Send(o.Pack());
  return 0;
}
int __cdecl LuaShareThrow(engine::LuaState* L) {
  NetRollThrow t;
  t.natural = static_cast<int32_t>(engine::LuaNumberArg(L, 1, 0));
  t.total = static_cast<int32_t>(engine::LuaNumberArg(L, 2, 0));
  t.outcome = static_cast<uint32_t>(engine::LuaNumberArg(L, 3, 0));
  net::Send(t.Pack());
  return 0;
}
int __cdecl LuaShareSkip(engine::LuaState*) {
  net::Send(NetWriter(NetMsg::RollSkip).Bytes());
  return 0;
}
int __cdecl LuaShareClose(engine::LuaState*) {
  net::Send(NetWriter(NetMsg::RollClose).Bytes());
  return 0;
}
// PSTF_RollWatched() -> false once the player who rolls is gone.
int __cdecl LuaWatched(engine::LuaState* L) {
  engine::LuaPushBool(L, net::Online() && net::PeerHere(g_from));
  return 1;
}

void OnOpen(int32_t from, NetReader& r) {
  NetRollOpen o;
  if (!o.Read(r)) return;
  g_from = from;
  const dlgroll::Ability* a = o.kind == RollKind::Ability ? dlgroll::FindAbility(static_cast<int>(o.stat)) : nullptr;
  if (o.kind == RollKind::Ability && !a) return;
  const std::string ab = a ? dlgroll::AbilityLabel(*a) : std::string(o.kind == RollKind::Pick ? Tx(T::lock_picking) : Tx(T::ab_strength));
  const std::string title = a ? Txf(T::roll_check, {ab})
                              : std::string(Tx(o.kind == RollKind::Pick       ? T::lock_pick_title
                                               : o.kind == RollKind::BashDoor ? T::lock_bash_door
                                                                              : T::lock_bash_lock));
  char n[96];
  std::snprintf(n, sizeof n, ", card = %d, mod = %d, dc = %d, note = ", a ? a->card : o.kind == RollKind::Pick ? kCardDex : kCardStr, o.mod, o.dc);
  Log("rolls: player %d rolls: %s, DC %d, modifier %+d", from, title.c_str(), o.dc, o.mod);
  Run("pstfDrWatch{ title = " + engine::LuaQuote(title) + ", ab = " + engine::LuaQuote(ab) + n + engine::LuaQuote(Tx(T::roll_watch)) + " }");
}
void OnThrow(int32_t from, NetReader& r) {
  NetRollThrow t;
  if (!t.Read(r) || from != g_from) return;
  const Outcome o = static_cast<Outcome>(t.outcome);
  Log("rolls: player %d rolled d20 %d, total %d -> %s", from, t.natural, t.total, OutcomeName(o));
  char b[96];
  std::snprintf(b, sizeof b, "pstfDrWatchThrow(%d, %d, %u)", t.natural, t.total, t.outcome);
  Run(b);
}
void OnClose(int32_t from, NetReader& r) {
  if (r.Done() && from == g_from) Run("pstfDrWatchClose()");
}
void OnSkip(int32_t from, NetReader& r) {
  if (r.Done() && from == g_from) Run("pstfDrWatchSkip()");
}
// PSTF_RollHeard(ok): the watched panel took the throw: its sound.
int __cdecl LuaHeard(engine::LuaState* L) {
  PlayRollSound(engine::LuaNumberArg(L, 1, 0) != 0, "rolls (watched)");
  return 0;
}

}  // namespace

void InstallRollSync() {
  net::On(NetMsg::RollOpen, &OnOpen);
  net::On(NetMsg::RollThrow, &OnThrow);
  net::On(NetMsg::RollClose, &OnClose);
  net::On(NetMsg::RollSkip, &OnSkip);
  dev::AddLuaFunction("PSTF_RollShare", &LuaShare);
  dev::AddLuaFunction("PSTF_RollShareThrow", &LuaShareThrow);
  dev::AddLuaFunction("PSTF_RollShareSkip", &LuaShareSkip);
  dev::AddLuaFunction("PSTF_RollShareClose", &LuaShareClose);
  dev::AddLuaFunction("PSTF_RollWatched", &LuaWatched);
  dev::AddLuaFunction("PSTF_RollHeard", &LuaHeard);
}

}  // namespace pstf::rolls
