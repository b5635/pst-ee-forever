// SPDX-License-Identifier: GPL-2.0-or-later
// Module: big party (up to nine: TNO, all seven companions and one more). Ini [party] enabled=1, size=7..9; off = vanilla
// (nothing patched). The engine keeps its own rules: joining, leaving, scripts and saves run the
// engine's code with its party arrays moved and grown to nine (engine/party.cpp, docs/PARTY8_PLAN.md).
// Multiplayer ([mp] enabled) always has the nine slots, so that every PC can hold the host's party; how many
// members the party takes is then the host's number (net rule "party.size").
#include "modules/party/party_module.h"

#include <algorithm>
#include <string>

#include "core/live_options.h"
#include "core/log.h"
#include "core/tick.h"
#include "engine/dialog.h"
#include "engine/lua.h"
#include "engine/menu.h"
#include "engine/party.h"
#include "engine/party_net.h"
#include "engine/party_layout.h"
#include "engine/save_portraits.h"
#include "engine/ui_point.h"
#include "modules/dev/lua_bridge.h"
#include "modules/net/net_bus.h"
#include "modules/party/pick_party.h"
#include "modules/party/save_list.h"
#include "modules/tbc/ui_layout.h"

namespace pstf::party {
namespace {

// PSTF_Party() -> "max=9 count=N order=... fixed=..." (party ids by order and by portrait slot).
int __cdecl LuaParty(engine::LuaState* L) {
  const std::string s = engine::PartyDump();
  Log("lua: PSTF_Party -> %s", s.c_str());
  engine::LuaPushString(L, s.c_str());
  return 1;
}

// PSTF_PartyNames() -> "NAMELESS,MORTE,..." (script names in party order).
int __cdecl LuaPartyNames(engine::LuaState* L) {
  const std::string s = engine::PartyNames();
  Log("lua: PSTF_PartyNames -> %s", s.c_str());
  engine::LuaPushString(L, s.c_str());
  return 1;
}

// PSTF_Trigger(who, triggerId, param1[, objectName[, string1[, quiet]]]) -> 1/0 as the engine evaluates it (-1 unavailable).
int __cdecl LuaTrigger(engine::LuaState* L) {
  const auto who = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const auto id = static_cast<uint16_t>(engine::LuaNumberArg(L, 2, 0));
  const auto p1 = static_cast<int32_t>(engine::LuaNumberArg(L, 3, 0));
  const std::string name = engine::LuaStringArg(L, 4);
  const std::string str = engine::LuaStringArg(L, 5);
  const bool quiet = engine::LuaNumberArg(L, 6, 0) != 0;
  const int r = engine::EvalTrigger(who, id, p1, name.c_str(), str.c_str());
  if (!quiet)
    Log("lua: PSTF_Trigger(%X, 0x%X, %d, %s, %s) -> %d", static_cast<unsigned>(who), id, p1, name.c_str(), str.c_str(), r);
  engine::LuaPushNumber(L, r);
  return 1;
}

// PSTF_CanSave() -> 1/0, refusal strref (CInfGame::CanSaveGame as the quick save asks it).
int __cdecl LuaCanSave(engine::LuaState* L) {
  uint32_t reason = 0;
  const int r = engine::CanSaveGame(&reason);
  Log("lua: PSTF_CanSave -> %d reason %d", r, static_cast<int32_t>(reason));
  engine::LuaPushNumber(L, r);
  engine::LuaPushNumber(L, static_cast<int32_t>(reason));
  return 2;
}

// PSTF_Formation(formation[, angle]) -> "selected=N pts=x,y;..." (CAIGroup::GetOffsets for a party move).
int __cdecl LuaFormation(engine::LuaState* L) {
  const int f = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  const int a = static_cast<int>(engine::LuaNumberArg(L, 2, 0));
  const std::string s = engine::FormationPoints(f, a);
  Log("lua: PSTF_Formation(%d, %d) -> %s", f, a, s.c_str());
  engine::LuaPushString(L, s.c_str());
  return 1;
}

// PSTF_GroupMove(x, y[, formation]) -> formation used (-1 = unavailable): the selection walks there in
// formation, as a ground click (CAIGroup::GroupSetTarget).
int __cdecl LuaGroupMove(engine::LuaState* L) {
  const int x = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  const int y = static_cast<int>(engine::LuaNumberArg(L, 2, 0));
  const int f = static_cast<int>(engine::LuaNumberArg(L, 3, -1));
  const int r = engine::GroupMove(x, y, f);
  Log("lua: PSTF_GroupMove(%d, %d, %d) -> %d", x, y, f, r);
  engine::LuaPushNumber(L, r);
  return 1;
}

// PSTF_UnselectAll() -> 1/0 (CInfGame::UnselectAll).
int __cdecl LuaUnselectAll(engine::LuaState* L) {
  const bool ok = engine::UnselectAll();
  Log("lua: PSTF_UnselectAll -> %d", ok ? 1 : 0);
  engine::LuaPushNumber(L, ok ? 1 : 0);
  return 1;
}

// PSTF_ScreenCaches() -> "map count=N ids=.. mask=X inv sel=S piles=.. flags=.." (map markers and the
// inventory ground-pile cache, 9 slots each with the layout on).
int __cdecl LuaScreenCaches(engine::LuaState* L) {
  const std::string s = engine::ScreenCaches();
  Log("lua: PSTF_ScreenCaches -> %s", s.c_str());
  engine::LuaPushString(L, s.c_str());
  return 1;
}

// PSTF_PartySeries([on]) -> "on,hooked,texts,lines,guard" (player_series switch, hook, dialogue action texts
// extended / lines added, save-guard repairs). on = 0/1 switches the series extension at run time.
int __cdecl LuaPartySeries(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on == 0 || on == 1) engine::SetPlayerSeries(on == 1);
  const std::string s = engine::PlayerSeriesState();
  Log("lua: PSTF_PartySeries(%d) -> %s", on, s.c_str());
  engine::LuaPushString(L, s.c_str());
  return 1;
}

// PSTF_DlgSpeaker([quiet]) -> id of the creature speaking the dialogue node on screen (-1 none).
int __cdecl LuaDlgSpeaker(engine::LuaState* L) {
  const int32_t id = engine::DialogSpeaker();
  if (engine::LuaNumberArg(L, 1, 0) == 0)
    Log("lua: PSTF_DlgSpeaker -> %X %s", static_cast<unsigned>(id), engine::ScriptName(id).c_str());
  engine::LuaPushNumber(L, id);
  return 1;
}

// PSTF_Banter([frequency[, probability[, quiet]]]) -> "frequency,probability,last" (banter timing; last = the
// party member the engine's banter picker chose last).
int __cdecl LuaBanter(engine::LuaState* L) {
  const int f = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  const int p = static_cast<int>(engine::LuaNumberArg(L, 2, -1));
  const std::string s = engine::Banter(f, p);
  if (engine::LuaNumberArg(L, 3, 0) == 0) Log("lua: PSTF_Banter(%d, %d) -> %s", f, p, s.c_str());
  engine::LuaPushString(L, s.c_str());
  return 1;
}

// Reform Party: up to nine portrait slots (the Nameless One cannot be removed, so he is not listed; eight others and one who
// asks to join).
std::string PickTransform(const std::string& ui) {
  std::string why;
  std::string out = PickPartyLayout(ui, &why);
  if (why.empty()) Log("party: Reform Party menu has %d portrait slots", kPickMaxSlots);
  else Log("party: Reform Party menu left as it is: %s", why.c_str());
  return out;
}

// The engine's own bottom bar with up to nine portraits (the BG3 layout has its own column).
std::string BarTransform(const std::string& ui) {
  std::string why;
  std::string out = tbc::ClassicBarBig(ui, &why);
  if (why.empty()) Log("party: bottom bar has %d portrait slots", tbc::kBarSlots);
  else Log("party: bottom bar left as it is: %s", why.c_str());
  return out;
}

// The save and load lists show portraits 7 to 9 (the rows' data: engine/save_portraits.cpp).
std::string SaveListTransform(const std::string& ui) {
  std::string why;
  std::string out = SaveListLayout(ui, engine::Party().max, &why);
  if (why.empty()) Log("party: save and load lists have %d portraits", engine::Party().max);
  else Log("party: save and load lists left as they are: %s", why.c_str());
  return out;
}

// PSTF_MoveItem(name, x, y, w, h) -> moved: Infinity_SetArea that takes the item's click shape along (the classic bar's
// layout, every time it changes; no log line).
int __cdecl LuaMoveItem(engine::LuaState* L) {
  auto n = [L](int i) { return static_cast<int>(engine::LuaNumberArg(L, i, 0)); };
  engine::LuaPushBool(L, engine::MoveUiItem(engine::LuaStringArg(L, 1).c_str(), n(2), n(3), n(4), n(5)));
  return 1;
}

// PSTF_PartyLimit([n]) -> how many members the party takes now (n: this PC's own number; the menus ask every frame, no log line).
int g_own_limit = 6;
int __cdecl LuaPartyLimit(engine::LuaState* L) {
  const int n = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  if (n >= 6 && n <= engine::Party().max) g_own_limit = n, net::SetRule("party.size", n);
  engine::LuaPushNumber(L, engine::Party().limit);
  return 1;
}

// PSTF_PartyNet() -> the big party's part of the multiplayer messages and the settings' nine slots (engine/party_net.h).
int __cdecl LuaPartyNet(engine::LuaState* L) {
  const std::string s = engine::PartyNetState();
  Log("lua: PSTF_PartyNet -> %s", s.c_str());
  engine::LuaPushString(L, s.c_str());
  return 1;
}

// In a multiplayer game the host's number counts (a guest that has not heard it yet keeps its own).
void LimitTick(uint64_t) { engine::SetPartyLimit(net::Rule("party.size", g_own_limit)); }

void LiveParty(std::string_view id, int v) {
  if (id == "party.size") g_own_limit = v < 6 ? 6 : v, net::SetRule("party.size", g_own_limit);
  else if (id == "party.formation8") engine::SetFormation8(v != 0);
  else if (id == "party.player_series") engine::SetPlayerSeries(v != 0);
  Log("party: %.*s = %d from the options panel", static_cast<int>(id.size()), id.data(), v);
}

}  // namespace

void InstallParty(const IniMap& ini) {
  dev::AddLuaFunction("PSTF_PartyNames", &LuaPartyNames);  // only reads, also with the big party off (the vanilla A/B's driver)
  const bool wanted = IniBool(ini, "party.enabled", false) && IniInt(ini, "party.size", 6) > 6;
  if (!wanted && !IniBool(ini, "mp.enabled", false)) {
    Log("party: big party disabled in ini");
    return;
  }
  g_own_limit = wanted ? std::min(IniInt(ini, "party.size", 6), sym::party::kMax) : 6;
  engine::SetFormation8(IniBool(ini, "party.formation8", true));
  engine::SetPlayerSeries(IniBool(ini, "party.player_series", true));
  if (!engine::InstallBigParty()) return;
  engine::SetPartyLimit(g_own_limit);
  net::SetRule("party.size", g_own_limit);
  if (!AddTickHandler(&LimitTick, "party size")) Log("party: no tick: a guest keeps its own party size");
  if (wanted) RegisterLive("party.size", &LiveParty);
  engine::AddMenuTransform(&PickTransform);
  if (engine::InstallSavePortraits()) engine::AddMenuTransform(&SaveListTransform);
  else Log("party: save and load lists keep six portraits: the engine's list code differs from the manifest");
  if (engine::MoveUiItemAvailable()) dev::AddLuaFunction("PSTF_MoveItem", &LuaMoveItem);
  else Log("party: the bottom bar's buttons stay in place: the menu item lookup differs from the manifest");
  if (engine::Formation8Hooked()) RegisterLive("party.formation8", &LiveParty);
  if (engine::PlayerSeriesHooked()) RegisterLive("party.player_series", &LiveParty);
  dev::AddLuaFunction("PSTF_PartyLimit", &LuaPartyLimit);
  dev::AddLuaFunction("PSTF_PartyNet", &LuaPartyNet);
  dev::AddLuaFunction("PSTF_PartySeries", &LuaPartySeries);
  dev::AddLuaFunction("PSTF_DlgSpeaker", &LuaDlgSpeaker);
  dev::AddLuaFunction("PSTF_Banter", &LuaBanter);
  dev::AddLuaFunction("PSTF_Party", &LuaParty);
  dev::AddLuaFunction("PSTF_Trigger", &LuaTrigger);
  dev::AddLuaFunction("PSTF_CanSave", &LuaCanSave);
  dev::AddLuaFunction("PSTF_Formation", &LuaFormation);
  dev::AddLuaFunction("PSTF_UnselectAll", &LuaUnselectAll);
  dev::AddLuaFunction("PSTF_GroupMove", &LuaGroupMove);
  dev::AddLuaFunction("PSTF_ScreenCaches", &LuaScreenCaches);
}

void InstallPartyBar() {
  if (!engine::BigParty()) return;
  if (!engine::InstallMenuHook()) {
    Log("party: no menu hook: portraits 7 to 9 do not show in the bottom bar and Reform Party");
    return;
  }
  engine::AddMenuTransform(&BarTransform);
}

}  // namespace pstf::party
