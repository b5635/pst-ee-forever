// SPDX-License-Identifier: GPL-2.0-or-later
// Dev Lua bridge: registers PSTF_* functions in the engine's Lua state so the in-game console
// (Ctrl+Space with "Cheats" or "Debug Mode" on, see docs/TBC_RESEARCH.md §2) and luaAuto.cfg can
// query our probes. Hook: the luaL_loadfilex("luaAuto.cfg") call in CLUAConsole::LuaInit, which
// runs once on the game thread right after the engine's own bindings and `C` exist.
// Every call is also written to pst_forever.log, so an agent can read results without a screen.
#include "modules/dev/lua_bridge.h"

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "engine/engine_fixes.h"
#include "engine/object_ids.h"
#include "engine/floater_owner.h"
#include "engine/lua.h"
#include "engine/screens.h"
#include "engine/symbols.h"
#include "engine/world.h"
#include "modules/tbc/tbc_rules.h"
#include "modules/tbc/tbc_sim.h"
#include "platform/platform.h"

namespace pstf::dev {
namespace {
using engine::LuaState;
using LoadFileFn = int(__fastcall*)(LuaState*, const char*, const char*);
LoadFileFn g_loadfile = nullptr;

std::vector<std::pair<const char*, engine::LuaCFn>>& Extra() {
  static std::vector<std::pair<const char*, engine::LuaCFn>> v;
  return v;
}

int Ret(LuaState* L, const char* fn, double v) {
  Log("lua: %s -> %g", fn, v);
  engine::LuaPushNumber(L, v);
  return 1;
}
int Ret(LuaState* L, const char* fn, const std::string& s) {
  Log("lua: %s -> %s", fn, s.c_str());
  engine::LuaPushString(L, s.c_str());
  return 1;
}

int __cdecl Version(LuaState* L) { return Ret(L, "PSTF_Version", std::string("pst_forever " __DATE__)); }
int __cdecl RoundLength(LuaState* L) {
  return Ret(L, "PSTF_RoundLength", static_cast<double>(engine::RoundLengthTicks()));
}
int __cdecl EngineMode(LuaState* L) { return Ret(L, "PSTF_EngineMode", engine::EngineMode()); }
int __cdecl WorldTime(LuaState* L) {
  uint32_t t = 0;
  bool running = false;
  const bool ok = engine::WorldTime(&t, &running);
  Log("lua: PSTF_WorldTime -> %u running=%d (game %s)", t, running ? 1 : 0, ok ? "yes" : "no");
  engine::LuaPushNumber(L, ok ? t : -1.0);
  engine::LuaPushBool(L, running);
  return 2;
}
int __cdecl Screen(LuaState* L) {
  return Ret(L, "PSTF_Screen", std::string(engine::ScreenName(engine::ActiveScreen())));
}
int __cdecl RoundsForSeconds(LuaState* L) {
  const double s = engine::LuaNumberArg(L, 1, 0);
  const uint32_t rounds =
      tbc::RoundsForSeconds(s > 0 ? static_cast<uint32_t>(s) : 0, engine::RoundLengthTicks());
  return Ret(L, "PSTF_RoundsForSeconds", rounds);
}
int __cdecl TbcSim(LuaState* L) {
  const auto seed = static_cast<uint32_t>(engine::LuaNumberArg(L, 1, 1));
  return Ret(L, "PSTF_TbcSim", tbc::RunSim(seed, engine::RoundLengthTicks()).Summary());
}
// In-process assertions on engine facts the TBC design depends on. "ok" or a list of failures.
int __cdecl SelfTest(LuaState* L) {
  std::string fails;
  auto check = [&](bool c, const char* what) {
    if (!c) fails += std::string(fails.empty() ? "" : "; ") + what;
  };
  check(engine::EngineMode() == 3, "ENGINE_MODE != 3");
  const uint32_t rl = engine::RoundLengthTicks();
  // luaAuto.cfg runs before CInfGame::LoadOptions: ROUND_LENGTH still holds its static 100 then
  // (seen in game 2026-11-21). From the console it must be 51 unless Baldur.lua overrides it.
  check(rl != tbc::kRoundTicksOtherEE, "ROUND_LENGTH=100: LoadOptions not run yet (luaAuto.cfg is too early)");
  check(rl == tbc::kRoundTicksPst || rl == tbc::kRoundTicksOtherEE,
        "ROUND_LENGTH not 51 (Baldur.lua 'Game Options','Round Length' override?)");
  uint32_t t = 0;
  bool running = false;
  check(engine::WorldTime(&t, &running), "no game object");
  check(tbc::RunSim(1, rl ? rl : tbc::kRoundTicksPst).winner == 0, "director sim");
  return Ret(L, "PSTF_SelfTest", fails.empty() ? std::string("ok") : fails);
}

// PSTF_MusicFix([on]) -> on, how often the music had no song file (engine/engine_fixes.h; 0 = the engine's own way, the crash).
int __cdecl MusicFix(engine::LuaState* L) {
  bool on = false;
  uint64_t caught = 0;
  engine::MusicFix(static_cast<int>(engine::LuaNumberArg(L, 1, -1)), &on, &caught);
  engine::LuaPushNumber(L, on ? 1 : 0);
  engine::LuaPushNumber(L, static_cast<double>(caught));
  return 2;
}

// PSTF_ObjectIds([on[, number[, top]]]): engine/object_ids.h, the engine's object numbers and who makes objects.
int __cdecl ObjectIds(engine::LuaState* L) {
  const auto arg = [L](int i) { return static_cast<int>(engine::LuaNumberArg(L, i, -1)); };
  engine::LuaPushString(L, engine::ObjectIdsProbe(arg(1), arg(2), arg(3)).c_str());
  return 1;
}

// PSTF_Patches() -> number of writes into Torment.exe, "rva+len,..." (each distinct site once): what our modules
// changed in the engine (G21: with every feature off, only the dev sites: frame tick, luaAuto call).
int __cdecl Patches(LuaState* L) {
  std::string out;
  std::vector<std::pair<uint32_t, uint32_t>> seen;
  for (const auto& w : ImageWrites()) {
    bool dup = false;
    for (const auto& s : seen) dup = dup || s == w;
    if (dup) continue;
    seen.push_back(w);
    char b[32];
    std::snprintf(b, sizeof b, "%s%X+%u", out.empty() ? "" : ",", w.first, w.second);
    out += b;
  }
  Log("lua: PSTF_Patches -> %zu sites: %s", seen.size(), out.c_str());
  engine::LuaPushNumber(L, static_cast<double>(seen.size()));
  engine::LuaPushString(L, out.c_str());
  return 2;
}

// PSTF_Mem() -> private MB, working set MB, handles, GDI objects of the game process (G22 S176: flat across fights).
int __cdecl Mem(LuaState* L) {
  const plat::ProcessUse u = plat::Usage();
  Log("lua: PSTF_Mem -> private %.1f MB, working set %.1f MB, %lu handles, %lu GDI", u.private_mb, u.working_mb, u.handles, u.gdi);
  for (double v : {u.private_mb, u.working_mb, static_cast<double>(u.handles), static_cast<double>(u.gdi)}) engine::LuaPushNumber(L, v);
  return 4;
}

// PSTF_Note(text): writes text to our log (test scripts; here so it exists with every feature module off).
int __cdecl Note(LuaState* L) {
  Log("lua note: %s", engine::LuaStringArg(L, 1).c_str());
  return 0;
}

// PSTF_FloaterOwners() -> draws of overhead text whose owner is not a creature (engine/floater_owner.h).
int __cdecl FloaterOwners(LuaState* L) {
  return Ret(L, "PSTF_FloaterOwners", static_cast<double>(engine::FloaterOwnersSkipped()));
}

LuaState* g_lua = nullptr;  // the engine's state, once it runs

int __fastcall LuaAutoLoad(LuaState* L, const char* file, const char* mode) {
  struct {
    const char* name;
    engine::LuaCFn fn;
  } const fns[] = {{"PSTF_Version", Version},         {"PSTF_RoundLength", RoundLength},
                   {"PSTF_EngineMode", EngineMode},   {"PSTF_WorldTime", WorldTime},
                   {"PSTF_RoundsForSeconds", RoundsForSeconds},
                   {"PSTF_TbcSim", TbcSim},           {"PSTF_SelfTest", SelfTest},
                   {"PSTF_Screen", Screen},           {"PSTF_Patches", Patches},
                   {"PSTF_MusicFix", MusicFix},
                   {"PSTF_ObjectIds", ObjectIds},
                   {"PSTF_Mem", Mem},                 {"PSTF_Note", Note},
                   {"PSTF_FloaterOwners", FloaterOwners}};
  g_lua = L;
  for (const auto& f : fns) engine::LuaRegister(L, f.name, f.fn);
  for (const auto& f : Extra()) engine::LuaRegister(L, f.first, f.second);
  Log("dev: %zu PSTF_* Lua functions registered (round length %u, engine mode %d)",
      sizeof(fns) / sizeof(fns[0]) + Extra().size(), engine::RoundLengthTicks(), engine::EngineMode());
  return g_loadfile(L, file, mode);
}

}  // namespace

void AddLuaFunction(const char* name, engine::LuaCFn fn) {
  Extra().emplace_back(name, fn);
  if (g_lua) engine::LuaRegister(g_lua, name, fn);  // a module switched on while the game runs
}

bool InstallLuaBridge() {
  if (!engine::LuaApiAvailable() || !engine::WorldApiAvailable()) {
    Log("dev: Lua/world functions differ from the manifest; Lua bridge off");
    return false;
  }
  for (const auto& s : sym::kAll) {
    if (s.rva != sym::kRvaLuaAutoLoadCall) continue;
    const uint64_t original = RedirectCall(s, reinterpret_cast<void*>(&LuaAutoLoad));
    if (original != sym::kVaLuaLoadFileX) {
      Log("dev: luaAuto call site not patched (target %llX); Lua bridge off",
          static_cast<unsigned long long>(original));
      return false;
    }
    g_loadfile = reinterpret_cast<LoadFileFn>(original);
    Log("dev: Lua bridge installed at %llX", static_cast<unsigned long long>(sym::kImageBase + s.rva));
    return true;
  }
  return false;
}

}  // namespace pstf::dev
