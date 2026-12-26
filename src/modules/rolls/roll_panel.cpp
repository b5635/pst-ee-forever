// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/rolls/roll_panel.h"
#include "modules/rolls/roll_menu.h"

#include <cstdio>
#include <random>
#include <string>

#include "core/config.h"
#include "core/ini.h"
#include "core/live_options.h"
#include "core/log.h"
#include "engine/die_draw.h"
#include "engine/lua.h"
#include "engine/menu.h"
#include "modules/dev/lua_bridge.h"
#include "modules/rolls/die3d.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::rolls {
namespace {

struct G {
  bool installed = false, ok = false, use3d = false;
  bool sounding = false;  // this throw has its sound
  int force = 0;  // test: next natural roll (0 = random)
  double throw_t0 = -1;
  die3d::Throw th = die3d::MakeThrow(1);
  std::wstring sound_dir;
  std::mt19937 rng{std::random_device{}()};
} g;

// Test probe: PSTF_RollForce(n): the next roll's natural d20 is n (any panel).
int __cdecl LuaForce(engine::LuaState* L) {
  g.force = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  Log("lua: PSTF_RollForce(%d)", g.force);
  return 0;
}

// PSTF_RollSkipSound(ok): the panel went to its result (roll_menu.cpp pstfDrSkip).
int __cdecl LuaSkipSound(engine::LuaState* L) {
  PlaySkipSound(engine::LuaNumberArg(L, 1, 0) != 0);
  return 0;
}

// PSTF_DieDraw(cx, cy, box, ms, now, nat, total, ok, ui_w, ui_h, t0) -> 1 drawn, 0 (show the BAM).
// Called from the die item's frame expression, so it draws in the menu's own draw order.
int __cdecl LuaDieDraw(engine::LuaState* L) {
  auto n = [L](int i) { return engine::LuaNumberArg(L, i, 0); };
  const double ms = n(4), t0 = n(11);
  if (t0 != g.throw_t0) {  // a new throw: its own spin axes
    g.throw_t0 = t0;
    g.th = die3d::MakeThrow(static_cast<uint32_t>(static_cast<int64_t>(t0) * 2654435761u + 0x51ED));
  }
  const die3d::Frame fr = die3d::At(ms, n(5), static_cast<int>(n(6)), static_cast<int>(n(7)), n(8) != 0, g.th);
  const bool drawn = g.use3d && engine::DrawDie(fr, float(n(1)), float(n(2)), float(n(3)), float(n(9)), float(n(10)));
  engine::LuaPushNumber(L, drawn ? 1 : 0);
  return 1;
}

// Probe: PSTF_DieState([arm]) -> "on|off drawn failed r,g,b why" (r,g,b = the die's centre pixel read
// back by the last armed draw, -1,-1,-1 before one; arm = 1 arms the next draw).
int __cdecl LuaDieState(engine::LuaState* L) {
  if (engine::LuaNumberArg(L, 1, 0) != 0) engine::ArmDieProbe();
  int drawn = 0, failed = 0;
  std::string why;
  engine::DieDrawStats(&drawn, &failed, &why);
  uint8_t rgb[3];
  int c[3] = {-1, -1, -1};
  if (engine::DieProbePixel(rgb)) c[0] = rgb[0], c[1] = rgb[1], c[2] = rgb[2];
  char buf[256];
  std::snprintf(buf, sizeof buf, "%s %d %d %d,%d,%d %s", g.use3d ? "on" : "off", drawn, failed, c[0], c[1], c[2],
                why.c_str());
  Log("lua: PSTF_DieState -> %s", buf);
  engine::LuaPushString(L, buf);
  return 1;
}


}  // namespace

namespace {
void LiveDie3d(std::string_view, int v) {
  g.use3d = v != 0;
  engine::LuaDoString(g.use3d ? "PSTF_DIE3D = true" : "PSTF_DIE3D = false");
  Log("rolls: die_3d = %d from the options panel", v);
}
}  // namespace

bool InstallRollPanel() {
  if (g.installed) return g.ok;
  g.installed = true;
  if (!engine::LuaApiAvailable() || !engine::InstallMenuHook()) {
    Log("rolls: Lua/menu functions differ from the manifest; roll panel off");
    return false;
  }
  const std::wstring game = plat::GameDir().wstring() + L"\\";
  g.sound_dir = game + L"pst_forever\\sounds\\";
  g.use3d = IniBool(Config(), "rolls.die_3d", true);
  engine::SetDieAtlasPath(game + L"pst_forever\\assets\\dice\\d20_numbers.bin");
  engine::AddMenuText(RollPanelMenu(g.use3d));
  dev::AddLuaFunction("PSTF_RollForce", &LuaForce);
  dev::AddLuaFunction("PSTF_RollSkipSound", &LuaSkipSound);
  dev::AddLuaFunction("PSTF_DieDraw", &LuaDieDraw);
  dev::AddLuaFunction("PSTF_DieState", &LuaDieState);
  InstallRollSync();
  g.ok = true;
  RegisterLive("rolls.die_3d", &LiveDie3d);
  Log("rolls: roll panel installed (die %s)", g.use3d ? "3D" : "BAM");
  return true;
}

D20 RollD20(int modifier, int dc) {
  D20 r;
  r.natural = g.force ? g.force : std::uniform_int_distribution<int>(1, 20)(g.rng);
  g.force = 0;
  g.sounding = false;
  r.total = r.natural + modifier;
  r.outcome = Resolve(r.natural, modifier, dc);
  return r;
}

void PlayRollSound(bool ok, const char* what) {
  if (g.sound_dir.empty()) return;
  g.sounding = true;
  const std::wstring f = g.sound_dir + (ok ? L"check_success.wav" : L"check_failed.wav");
  const bool played = plat::PlayWav(plat::Local(f));
  Log("%s: sound %s (%s)", what, ok ? "check_success" : "check_failed", played ? "playing" : "not played");
}

void PlaySkipSound(bool ok) {
  if (!g.sounding) return;
  g.sounding = false;
  const std::wstring f = g.sound_dir + (ok ? L"check_success_skipped.wav" : L"check_failed_skipped.wav");
  const bool played = plat::PlayWav(plat::Local(f));
  Log("rolls: skipped: sound %s (%s)", ok ? "check_success_skipped" : "check_failed_skipped", played ? "playing" : "not played");
}

}  // namespace pstf::rolls
