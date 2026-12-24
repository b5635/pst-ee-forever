// SPDX-License-Identifier: GPL-2.0-or-later
// Remote control for tests that need the start screen or two running games (docs/MULTIPLAYER_PLAN.md, tools\mp).
//   PSTF_CMD_DIR=<dir>   once the start menu is up, <dir>\cmd.lua is run in the engine's Lua state as soon as it is there,
//                        then deleted (write it under another name and rename it). Log: `dev: cmd N: ok | <error>`.
//                        The movies before the start screen are skipped, as with autoload.
//   Lua PSTF_Shot(path[, 1])  a picture of the next finished frame, menus included, on any screen (1 = full size).
// Without the variable nothing here runs.
#include "modules/dev/remote.h"

#include <windows.h>

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

#include "core/log.h"
#include "core/shot.h"
#include "core/tick.h"
#include "engine/lua.h"
#include "engine/screens.h"
#include "modules/dev/lua_bridge.h"

namespace pstf::dev {
namespace {
constexpr uint64_t kPollMs = 50;
std::string g_file, g_shot;
bool g_shot_full = false, g_started = false;
uint64_t g_next = 0;
int g_n = 0;
engine::Screen g_last = engine::Screen::None;

bool BeforeStart() { return !g_started; }

void OnTick(uint64_t frame) {
  const engine::Screen s = engine::ActiveScreen();
  if (s != g_last) {
    Log("dev: screen %s -> %s (frame %llu)", engine::ScreenName(g_last), engine::ScreenName(s), static_cast<unsigned long long>(frame));
    g_last = s;
  }
  if (!g_shot.empty()) {
    const std::string err = SaveScreenshot(g_shot, g_shot_full);
    Log("dev: shot %s %s", g_shot.c_str(), err.empty() ? "ok" : err.c_str());
    g_shot.clear();
  }
  const uint64_t now = GetTickCount64();
  if (now < g_next) return;
  g_next = now + kPollMs;
  // The start screen's engine is active while the intro movies play: only its menu says they are over.
  if (!g_started && s != engine::Screen::None)
    engine::LuaDoString("if mpOnStack and mpOnStack('START_MAIN') or Infinity_IsMenuOnStack and Infinity_IsMenuOnStack('START_MAIN') then PSTF_RemoteReady() end");
  if (!g_started) return;
  if (GetFileAttributesA(g_file.c_str()) == INVALID_FILE_ATTRIBUTES) return;
  std::string code;
  {
    std::ifstream f(g_file, std::ios::binary);
    if (!f) return;  // still being renamed: next time
    code.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  }
  if (!DeleteFileA(g_file.c_str())) return;  // else it would run again and again
  const int n = ++g_n;
  const std::string err = engine::LuaDoString(code.c_str());
  Log("dev: cmd %d: %s", n, err.empty() ? "ok" : err.c_str());
}

int __cdecl LuaReady(engine::LuaState*) {
  if (!g_started) Log("dev: start menu up");
  g_started = true;
  return 0;
}

int __cdecl LuaShot(engine::LuaState* L) {
  g_shot = engine::LuaStringArg(L, 1);
  g_shot_full = engine::LuaNumberArg(L, 2, 0) != 0;
  return 0;
}
}  // namespace

bool InstallRemote() {
  char* v = nullptr;
  size_t n = 0;
  std::string dir;
  if (_dupenv_s(&v, &n, "PSTF_CMD_DIR") == 0 && v) dir = v;
  free(v);
  if (dir.empty()) return false;
  if (!engine::ScreensAvailable() || !engine::LuaApiAvailable()) {
    Log("dev: remote: screen/Lua functions differ from the manifest; off");
    return false;
  }
  g_file = dir + "\\cmd.lua";
  if (!AddTickHandler(&OnTick, "dev remote")) return false;
  if (!engine::InstallMovieSkip(&BeforeStart)) Log("dev: remote: CBaldurProjector::PlayMovie differs: the intro movies play");
  AddLuaFunction("PSTF_Shot", &LuaShot);
  AddLuaFunction("PSTF_RemoteReady", &LuaReady);
  Log("dev: remote on (%s)", g_file.c_str());
  return true;
}

}  // namespace pstf::dev
