// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/mp/mp_module.h"

#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include "core/config.h"
#include "core/log.h"
#include "core/patch.h"
#include "core/tick.h"
#include "engine/hires_tiles.h"
#include "engine/lua.h"
#include "engine/menu.h"
#include "engine/net_link.h"
#include "engine/party.h"
#include "engine/regions.h"
#include "engine/story_travel.h"
#include "engine/symbols.h"
#include "engine/engine_fixes.h"
#include "engine/weapon_glow.h"
#include "modules/dev/lua_bridge.h"
#include "modules/mp/lobby_rows.h"
#include "modules/mp/mp_bark.h"
#include "modules/mp/mp_home.h"
#include "modules/mp/mp_hud.h"
#include "modules/mp/mp_menu.h"
#ifdef PSTF_LINUX_GAME
#include "linux/mp_fixes_linux.h"
#else
#include "modules/mp/mp_patches.h"
#endif
#include "modules/mp/story_rules.h"
#include "modules/net/net_bus.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::mp {
namespace {

bool g_installed = false;
bool g_have_ui = false;
std::string g_ui;  // pst_forever\mp\mp_ui.menu

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

#ifndef PSTF_LINUX_GAME
bool AllZero(uint32_t rva, size_t n) {
  const uint8_t* p = Va(rva);
  for (size_t i = 0; i < n; ++i)
    if (p[i] != 0) return false;
  return true;
}
#endif

// Looking into a container stops the world of that PC alone: its creatures stand still for everybody while the other
// PCs play on. With other players in the game the world goes on for all.
using StopTimeFn = void(__fastcall*)(void* timer);
StopTimeFn g_stop_time = nullptr;
int g_kept_going = 0;
void __fastcall ContainerStopTime(void* timer) {
  if (!net::Online()) return g_stop_time(timer);
  if (++g_kept_going <= 5) Log("mp: a container opened, the world goes on");
}

#ifndef PSTF_LINUX_GAME
// A whole-function rewrite: the manifest head checked, then `n` bytes written.
bool Rewrite(uint32_t rva, const uint8_t* bytes, size_t n, const char* what) {
  const sym::Symbol* s = Find(rva);
  if (!s || !CheckSymbol(*s) || !WriteBytesAt(rva, bytes, n)) {
    Log("mp: %s: not installed (the bytes differ)", what);
    return false;
  }
  Log("mp: %s installed", what);
  return true;
}

// A jump/call at a site into a routine in the zero tail of .text (both written; the cave must be empty).
bool SiteAndCave(uint32_t site, const uint8_t* site_new, size_t site_n, uint32_t cave, const uint8_t* code, size_t code_n,
                 const char* what) {
  const sym::Symbol* s = Find(site);
  if (cave + code_n > sym::kRvaMpCaveEnd || Rel32(site, cave) != ReadRel32(site_new)) {
    Log("mp: %s: internal error (the routine does not fit or the jump misses it)", what);
    return false;
  }
  if (!s || !CheckSymbol(*s)) {
    Log("mp: %s: not installed (the bytes at the site differ)", what);
    return false;
  }
  if (!AllZero(cave, code_n)) {
    Log("mp: %s: not installed (the space for its routine at %X is in use: another mod?)", what, cave);
    return false;
  }
  if (!WriteBytesAt(cave, code, code_n) || !WriteBytesAt(site, site_new, site_n)) {
    Log("mp: %s: write failed", what);
    return false;
  }
  Log("mp: %s installed", what);
  return true;
}

int InstallEngineFixes() {
  int ok = 0;
  ok += Rewrite(sym::kRvaMpResrefCompare, kMpResrefCompareNew, sizeof(kMpResrefCompareNew), "resref compare (NULL-safe)");
  ok += Rewrite(sym::kRvaMpResrefCopy, kMpResrefCopyNew, sizeof(kMpResrefCopyNew), "resref copy (NULL-safe)");
  ok += SiteAndCave(sym::kRvaMpAnimColorsSite, kMpAnimColorsSiteNew, sizeof(kMpAnimColorsSiteNew), sym::kRvaMpCaveColors,
                    kMpAnimColorsCave, sizeof(kMpAnimColorsCave), "animation colours on rebuild");
  ok += SiteAndCave(sym::kRvaMpBarkQueue, kMpBarkQueueNew, sizeof(kMpBarkQueueNew), sym::kRvaMpCaveBark, kMpBarkCave,
                    sizeof(kMpBarkCave), "chat barks at once");
  return ok;
}
#endif

std::wstring GameDir() {
  return plat::GameDir().wstring();
}

bool ReadAll(const std::wstring& path, std::string* out) {
  std::ifstream f(plat::Local(path), std::ios::binary);
  if (!f) return false;
  std::ostringstream ss;
  ss << f.rdbuf();
  *out = ss.str();
  return true;
}

// <home>\\mpsave\\default: a joining client saves the host's game there and the engine does not make missing folders.
void MakeSaveFolder() {
  std::string lua;
  ReadAll(GameDir() + L"\\engine.lua", &lua);
  const std::string name = EngineName(lua);
  const std::filesystem::path home = name.empty() ? std::filesystem::path() : plat::UserDir(name);
  if (home.empty()) {
    Log("mp: no user folder (engine.lua's engine_name): mpsave\\default not made, a joining player may fail to load");
    return;
  }
  const std::filesystem::path folder = home / "mpsave" / "default";
  const bool there = plat::Exists(folder);
  if (!there) plat::MakeDirs(folder);
  Log("mp: %s\\mpsave\\default %s", name.c_str(), there ? "is there" : plat::Exists(folder) ? "made" : "could not be made");
}

std::string Transform(const std::string& ui) {
  if (!g_have_ui) return ui;
  MenuEdit e = EditMenu(ui, true);
  static bool logged = false;  // the debug UI reload runs it again: one report per game
  if (!logged) {
    logged = true;
    for (const auto& d : e.done) Log("mp: UI.MENU: %s", d.c_str());
    for (const auto& d : e.skipped) Log("mp: UI.MENU: skipped %s", d.c_str());
  }
  if (std::string d = FixDeathText(e.text); !d.empty()) e.text = std::move(d);
  else Log("mp: UI.MENU: the game-over text was not found");
  const std::string t = AddPlayersButton(e.text);
  static bool said = false;
  if (!said) said = true, Log("mp: the Players button is %s", t.empty() ? "NOT on the options screen (no such screen)" : "on the options screen");
  return t.empty() ? e.text : t;
}

// PSTF_WeaponGlow([on]) -> "on=1 lit=N": other players' glowing weapons lit alone, not the whole body (engine/weapon_glow.h).
int __cdecl LuaWeaponGlow(engine::LuaState* L) {
  bool on = false;
  uint64_t n = 0;
  engine::WeaponGlow(static_cast<int>(engine::LuaNumberArg(L, 1, -1)), &on, &n);
  engine::LuaPushString(L, ("on=" + std::to_string(on ? 1 : 0) + " lit=" + std::to_string(n)).c_str());
  return 1;
}

// PSTF_ActionSounds([on[, id, count, frame]]) -> "on=1 caught=N": the unset number of action sounds of a new body (engine/engine_fixes.h);
// with an id = a leftover number put there, for the test.
int __cdecl LuaActionSounds(engine::LuaState* L) {
  const auto arg = [L](int i, int none) { return static_cast<int>(engine::LuaNumberArg(L, i, none)); };
  bool on = false;
  uint64_t n = 0;
  engine::ActionSoundFix(arg(1, -1), &on, &n);
  const bool spoiled = arg(2, 0) != 0 && engine::SpoilActionSounds(arg(2, 0), arg(3, 0), arg(4, 0));
  engine::LuaPushString(L, ("on=" + std::to_string(on ? 1 : 0) + " caught=" + std::to_string(n) + (spoiled ? " spoiled" : "")).c_str());
  return 1;
}

// The story with guests (modules/mp/story_rules.h): companions go back to who played them, and the variables a special exit wrote
// on the host's PC reach everybody by the engine's own SetGlobal.
CompanionKeeper g_keeper;
CutsceneTold g_cut_told;
CutsceneHeard g_cut_heard;
int g_taken = 0, g_given = 0;

std::vector<std::pair<std::string, int>> g_tell;  // variables on their way

void HeardCutscene(int32_t from, net::NetReader& r) {
  const bool on = r.U8() != 0;
  if (!r.Ok() || net::Role() != net::NetRole::Guest || !engine::StoryTravel().on) return;
  Log("mp: story: player %d: cutscene %s", from, on ? "on" : "over");
  g_cut_heard.Hear(on);
}

void StoryTick(uint64_t) {
  if (net::Online()) {  // who may act: a guest left in, or out of, a cutscene shows here
    static uint32_t mode = 0;
    if (const uint32_t m = engine::InputMode(); m != mode) Log("mp: story: input mode %X -> %X", mode, m), mode = m;
  }
  for (auto& v : engine::TakeStoryVars())
    if (net::Role() == net::NetRole::Host) g_tell.push_back(std::move(v));
  if (net::Role() != net::NetRole::Host) {
    if (net::Role() == net::NetRole::Alone) g_cut_heard = {};
    if (const int to = g_cut_heard.Step(engine::InputMode()); to >= 0) {
      Log("mp: story: this game had not %s the cutscene: done now", to ? "entered" : "left");
      engine::SetCutscene(to == 1);
    }
    return g_tell.clear(), g_keeper.Clear(), void(g_cut_told = {});
  }
  if (!engine::StoryTravel().on) return;
  static uint64_t last = 0;
  const uint64_t now = plat::TickMs();
  if (now - last < 66) return;  // about one world tick
  last = now;
  if (!g_tell.empty()) {  // one at a time: of several C:Eval in one tick only the first is run
    const auto v = g_tell.front();
    g_tell.erase(g_tell.begin());
    const std::string bcs = "SetGlobal(\"" + v.first + "\",\"GLOBAL\"," + std::to_string(v.second) + ")";
    Log("mp: story: %s = %d for everybody", v.first.c_str(), v.second);
    engine::LuaDoString(("C:Eval(" + engine::LuaQuote(bcs) + ")").c_str());
  }
  if (const int cut = g_cut_told.Step(engine::CutsceneMode()); cut >= 0) {
    Log("mp: story: cutscene %s for everybody", cut ? "on" : "over");
    net::NetWriter w(net::NetMsg::Cutscene);
    w.U8(static_cast<uint32_t>(cut));
    net::Send(w.Bytes());
  }
  std::vector<CompanionKeeper::Member> party;
  for (int i = 0; i < engine::Party().max; ++i) {
    const int32_t id = engine::PartySlotId(i);
    if (id != -1) party.push_back({engine::ScriptName(id), id, net::IdOf(id).player, i});
  }
  const auto o = g_keeper.Step(party, engine::NetLocalPlayer(), &engine::PlayerHere);
  for (const int32_t id : o.take) {
    ++g_taken;
    Log("mp: story: %s left the party: the host's game runs it again", engine::ScriptName(id).c_str());
    engine::TakeControl(id);
  }
  for (const auto& m : o.give) {
    const bool ok = engine::GiveSlot(m.slot, m.player);
    g_given += ok;
    Log("mp: story: %s is back: slot %d %s player %d", m.name.c_str(), m.slot + 1, ok ? "goes to" : "could NOT go to", m.player);
  }
}

// PSTF_StoryFix([on]) -> "on=1 in=1 sent=N arrived=N taken=N given=N waiting=N last=AREA|ENTRY" (0 = the engine's own way, for A/B).
int __cdecl LuaStoryFix(engine::LuaState* L) {
  if (const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1)); on >= 0) engine::StoryTravelOn(on != 0);
  const auto& s = engine::StoryTravel();
  engine::LuaPushString(L, ("on=" + std::to_string(s.on) + " in=" + std::to_string(s.in) + " sent=" + std::to_string(s.sent) + " arrived=" +
                            std::to_string(s.arrived) + " taken=" + std::to_string(g_taken) + " given=" + std::to_string(g_given) +
                            " waiting=" + std::to_string(g_keeper.Waiting()) + " last=" + s.last).c_str());
  return 1;
}

}  // namespace

bool Installed() { return g_installed; }

bool InstallMultiplayer(const IniMap& ini) {
  if (!IniBool(ini, "mp.enabled", false)) {
    Log("mp: multiplayer disabled in ini");
    return false;
  }
  if (!engine::BigParty()) Log("mp: the party has six slots here: a host with a bigger party cannot be joined");
  const int ok = InstallEngineFixes();
  Log("mp: %d of 4 engine fixes in (the area-change guard is engine/floater_owner)", ok);
  engine::InstallWeaponGlow();
  engine::InstallLinuxFixes();
  engine::InstallActionSoundFix();
  dev::AddLuaFunction("PSTF_ActionSounds", &LuaActionSounds);
  if (const sym::Symbol* s = Find(sym::kRvaContainerStopTime); s && CheckSymbol(*s))
    g_stop_time = reinterpret_cast<StopTimeFn>(RedirectCall(*s, reinterpret_cast<void*>(&ContainerStopTime)));
  Log("mp: opening a container %s", g_stop_time ? "no longer stops the world of one player" : "stops the world as before (the bytes differ)");
  dev::AddLuaFunction("PSTF_WeaponGlow", &LuaWeaponGlow);
  Log("mp: two games on this PC %s", engine::ShareEngineFiles() ? "can read the same file at once" : "may crash over a shared file (the bytes differ)");
  if (engine::InstallStoryTravel() && AddTickHandler(&StoryTick, "mp story"))
    Log("mp: special exits lead where they do alone, companions go back to who played them");
  else
    Log("mp: special exits and returning companions: as the engine has them (the bytes differ)");
  net::On(net::NetMsg::Cutscene, &HeardCutscene);
  dev::AddLuaFunction("PSTF_StoryFix", &LuaStoryFix);

  if (ReadAll(GameDir() + L"\\pst_forever\\mp\\mp_ui.menu", &g_ui) && !g_ui.empty()) {
    g_have_ui = true;
    engine::AddMenuTransform(&Transform);
    if (engine::BigParty()) {
      std::string why;
      g_ui = LobbyLayout(g_ui, &why);
      if (why.empty()) Log("mp: the lobby has %d character rows", kLobbyRows);
      else Log("mp: the lobby keeps six character rows: %s", why.c_str());
    }
    HudEdit hud = MoveHud(g_ui);
    if (!hud.why.empty()) Log("mp: the world screen's bar: not changed: %s", hud.why.c_str());
    g_ui = std::move(hud.text);
    engine::AddMenuText(g_ui);
    engine::AddMenuText("`\n" + BarkLua() + HudLua() + "`\n");
    Log("mp: multiplayer screens added (%u bytes)", static_cast<unsigned>(g_ui.size()));
  } else {
    Log("mp: no pst_forever\\mp\\mp_ui.menu: engine fixes only (build it with tools\\mp\\build_mp_menu.ps1)");
  }
  MakeSaveFolder();
  g_installed = true;
  return true;
}

}  // namespace pstf::mp
