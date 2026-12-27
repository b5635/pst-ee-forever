// SPDX-License-Identifier: GPL-2.0-or-later
// [menu] wait_instead: hours to wait when the game refuses a rest (rules and menu: wait_menu.h).
#include <string>

#include "core/live_options.h"
#include "core/log.h"
#include "core/tick.h"
#include "engine/combat.h"
#include "engine/dialog_state.h"
#include "engine/lua.h"
#include "engine/menu.h"
#include "engine/regions.h"
#include "engine/rest.h"
#include "engine/world.h"
#include "modules/dev/lua_bridge.h"
#include "modules/menu/menu_title.h"
#include "modules/menu/wait_menu.h"

namespace pstf::menu {
namespace {

bool g_on = false;
int g_offers = 0, g_waits = 0;

bool InDialogue() { return engine::DialogSprite() != 0; }

void WaitTick(uint64_t) {
  const uint32_t ref = engine::TakeRestRefusal();
  if (!ref || !g_on) return;
  const int battle = engine::VisibleBattleCounter();
  if (!OfferWait(g_on, ref, battle, InDialogue(), engine::CutsceneMode())) {
    Log("menu: rest refused (string %X): waiting not offered (%s)", ref,
        ref == kRefusedNoPermission ? "the host decides about resting" : battle > 0 ? "a fight" : "a dialogue or cutscene");
    return;
  }
  const std::string err = engine::LuaDoString(("pstfWaitSaid = pstfWaitOffer(" + std::to_string(ref) +
                                               ") if PSTF_Note then PSTF_Note('menu: rest refused, waiting offered: ' .. pstfWaitSaid) end").c_str());
  if (!err.empty()) Log("menu: wait menu failed: %s", err.c_str());
  ++g_offers;
}

// PSTF_Wait(hours) -> 1 = that much time passed, 0 = not now (a fight, a dialogue); then offers, waits so far.
int __cdecl LuaWait(engine::LuaState* L) {
  const int hours = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  bool ok = false;
  if (WaitTicks(hours)) {
    uint32_t before = 0, after = 0;
    bool run = false;
    engine::WorldTime(&before, &run);
    const int battle = engine::VisibleBattleCounter();
    ok = MayWait(battle, InDialogue(), engine::CutsceneMode()) && engine::PassWorldTime(WaitTicks(hours));
    engine::WorldTime(&after, &run);
    g_waits += ok;
    Log("menu: wait %d hour(s): %s, world time %u -> %u (battle counter %d)", hours, ok ? "passed" : "refused", before, after, battle);
  }
  engine::LuaPushNumber(L, ok ? 1 : 0);
  engine::LuaPushNumber(L, g_offers);
  engine::LuaPushNumber(L, g_waits);
  return 3;
}

void LiveWait(std::string_view, int v) {
  if (v && !engine::InstallRestWatch()) return LiveFailed();
  g_on = v != 0;
}

}  // namespace

void InstallWait(const IniMap& ini) {
  const bool on = IniBool(ini, "menu.wait_instead", false);
  if (!on && !IniBool(ini, "menu.ingame_options", false)) {  // with the options panel it is made ready, switched off
    Log("menu: waiting instead of a refused rest disabled in ini");
    return;
  }
  if (!engine::LuaApiAvailable() || !engine::InstallMenuHook() || !AddTickHandler(&WaitTick, "wait")) {
    Log("menu: Lua/menu functions differ from the manifest; no waiting instead of a refused rest");
    return;
  }
  dev::AddLuaFunction("PSTF_Wait", &LuaWait);
  engine::AddMenuText(WaitMenu());
  RegisterLive("menu.wait_instead", &LiveWait);
  g_on = on && engine::InstallRestWatch();
  Log("menu: waiting instead of a refused rest %s", g_on ? "on" : on ? "NOT installed (the engine's bytes differ)" : "off");
}

}  // namespace pstf::menu
