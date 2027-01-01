// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/smooth/smooth_module.h"

#include <cstdio>

#include "core/config.h"
#include "core/ini.h"
#include "core/live_options.h"
#include "core/log.h"
#include "engine/frame.h"
#include "engine/input.h"
#include "engine/key_scroll.h"
#include "engine/lua.h"
#include "engine/portraits.h"
#include "modules/dev/lua_bridge.h"

namespace pstf::smooth {
namespace {

// PSTF_SmoothFrames() / PSTF_SmoothTicks() / PSTF_SmoothTickMs() / PSTF_SmoothFps(): counters since
// install, EE's tick interval and EE's fps global. The in-game test compares frames with ticks.
int __cdecl LuaFrames(engine::LuaState* L) {
  engine::LuaPushNumber(L, static_cast<double>(engine::InterpFrames()));
  return 1;
}
int __cdecl LuaTicks(engine::LuaState* L) {
  engine::LuaPushNumber(L, static_cast<double>(engine::InterpTicks()));
  return 1;
}
int __cdecl LuaTickMs(engine::LuaState* L) {
  engine::LuaPushNumber(L, engine::InterpTickMs());
  return 1;
}
int __cdecl LuaEngineFps(engine::LuaState* L) {
  engine::LuaPushNumber(L, engine::InterpEngineFps());
  return 1;
}

// PSTF_SmoothLockFrames(): frames the lock camera followed the shown position.
int __cdecl LuaLockFrames(engine::LuaState* L) {
  engine::LuaPushNumber(L, static_cast<double>(engine::InterpLockFrames()));
  return 1;
}

// PSTF_SmoothState() -> "active=1 frames=.. ticks=.. tick_ms=.. fps=.. alpha=0.34".
int __cdecl LuaState(engine::LuaState* L) {
  char b[160];
  std::snprintf(b, sizeof b, "active=%d frames=%llu ticks=%llu tick_ms=%u fps=%d alpha=%.2f",
                engine::InterpActive() ? 1 : 0, static_cast<unsigned long long>(engine::InterpFrames()),
                static_cast<unsigned long long>(engine::InterpTicks()), engine::InterpTickMs(),
                engine::InterpEngineFps(), engine::InterpAlpha());
  Log("lua: PSTF_SmoothState -> %s", b);
  engine::LuaPushString(L, b);
  return 1;
}

// PSTF_SmoothTrace(id, frames): trace rows in the log ("smooth trace: ...").
int __cdecl LuaTrace(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const int n = static_cast<int>(engine::LuaNumberArg(L, 2, 120));
  engine::InterpTrace(id, n);
  Log("lua: PSTF_SmoothTrace(%X, %d)", static_cast<unsigned>(id), n);
  return 0;
}
// PSTF_SmoothTraceResult() -> done, frames, walk frames, standing-still frames, wobble px, longest hold ms,
// EE tick ms (exact).
int __cdecl LuaTraceResult(engine::LuaState* L) {
  const engine::TraceResult r = engine::InterpTraceResult();
  if (r.done)  // polled every tick by tests: log only the answer
    Log("lua: PSTF_SmoothTraceResult -> frames %d walk %d still %d wobble %d hold %d ms", r.frames, r.walk,
        r.still, r.wobble, r.hold_ms);
  engine::LuaPushNumber(L, r.done ? 1 : 0);
  engine::LuaPushNumber(L, r.frames);
  engine::LuaPushNumber(L, r.walk);
  engine::LuaPushNumber(L, r.still);
  engine::LuaPushNumber(L, r.wobble);
  engine::LuaPushNumber(L, r.hold_ms);
  engine::LuaPushNumber(L, 1000.0 / engine::InterpEngineFps());
  return 7;
}
// PSTF_SmoothShown(id) -> x, y: the pixel creature id is drawn at this frame (its engine position plus the slide),
// -1, -1 when it is not there. smooth_rest.lua: at rest it must be the engine's own position.
int __cdecl LuaShown(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  int x = -1, y = -1;
  if (!engine::InterpDrawPos(id, &x, &y)) x = y = -1;
  engine::LuaPushNumber(L, x);
  engine::LuaPushNumber(L, y);
  return 2;
}

// PSTF_LockCamera(id): the engine's own scroll lock on creature id (-1 = off) -> 1 when set.
int __cdecl LuaLock(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const bool ok = engine::LockCamera(id);
  Log("lua: PSTF_LockCamera(%X) -> %d", static_cast<unsigned>(id), ok ? 1 : 0);
  engine::LuaPushNumber(L, ok ? 1 : 0);
  return 1;
}

// PSTF_KeyScroll([reset[, on]]) -> on, key direction, frames, ms, dx, dy, view x, view y. Frames/ms/dx/dy add up
// every frame the view scrolled by key since the last reset (1 = reset after reading); on = 0|1 switches our rule
// (0 = the engine's own step, the toggle check).
int __cdecl LuaKeyScroll(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 2, -1));
  if (on == 0 || on == 1) engine::SetKeyScrollOn(on == 1);
  const engine::KeyScrollStats s = engine::KeyScrollState(engine::LuaNumberArg(L, 1, 0) != 0);
  Log("lua: PSTF_KeyScroll -> on %d key %d frames %d ms %.0f moved %d,%d view %d,%d", s.on ? 1 : 0, s.key, s.frames,
      s.ms, s.dx, s.dy, s.view_x, s.view_y);
  for (double v : {s.on ? 1.0 : 0.0, double(s.key), double(s.frames), s.ms, double(s.dx), double(s.dy),
                   double(s.view_x), double(s.view_y)})
    engine::LuaPushNumber(L, v);
  return 8;
}

// PSTF_ScreenFx([on]) -> on, shakes finished, the last one's ticks, draws, steps; menu fades finished, ticks, draws, steps,
// draws of active portals, those that did not count for their sparks.
int __cdecl LuaScreenFx(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on == 0 || on == 1) engine::SetScreenFxOn(on == 1);
  const engine::ScreenFxStats s = engine::ScreenFxState();
  for (int v : {s.on ? 1 : 0, s.shakes, s.shake.ticks, s.shake.draws, s.shake.steps, s.fades, s.fade.ticks, s.fade.draws, s.fade.steps,
                s.portal_draws, s.portal_held})
    engine::LuaPushNumber(L, v);
  return 11;
}

// PSTF_FaceTween([on]) -> installed, on, draws, smooth, between, steps, step_ms: the bottom bar's faces (engine/portraits.h).
int __cdecl LuaFaces(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on == 0 || on == 1) engine::SetFaceTweenOn(on == 1);
  const engine::FaceStats s = engine::FaceTweenState();
  Log("lua: PSTF_FaceTween -> installed %d on %d draws %llu smooth %llu between %llu steps %llu, %.1f ms a step", s.installed ? 1 : 0,
      s.on ? 1 : 0, static_cast<unsigned long long>(s.draws), static_cast<unsigned long long>(s.smooth),
      static_cast<unsigned long long>(s.between), static_cast<unsigned long long>(s.steps), s.step_ms);
  for (double v : {s.installed ? 1.0 : 0.0, s.on ? 1.0 : 0.0, double(s.draws), double(s.smooth), double(s.between), double(s.steps),
                   s.step_ms})
    engine::LuaPushNumber(L, v);
  return 7;
}

// Each of the three switches puts its hooks in the first time it is on (at the start or from the options panel).
bool Faces(bool on) {
  if (on && !engine::InstallFaceTween()) return false;
  static bool probe = false;
  if (on && !probe) probe = true, dev::AddLuaFunction("PSTF_FaceTween", &LuaFaces);
  engine::SetFaceTweenOn(on);
  return true;
}

bool Keys(bool on, bool edge) {
  static bool in = false;
  if (on && !in) {
    if (!engine::InstallKeyScroll(edge)) return false;
    in = true;
    dev::AddLuaFunction("PSTF_KeyScroll", &LuaKeyScroll);
  }
  if (in) engine::InstallKeyScroll(edge), engine::SetKeyScrollOn(on);
  return true;
}

// frame_rate: 0 = the display's refresh rate; otherwise a fixed rate (the adapter keeps it >= the tick rate).
uint32_t Rate(int fps) { return static_cast<uint32_t>(fps < 0 ? 0 : fps > 240 ? 240 : fps); }

bool Interpolation(bool on, const IniMap& ini) {
  if (!on) {
    engine::StopFrameInterpolation();
    return true;
  }
  if (!engine::InstallFrameInterpolation(Rate(IniInt(ini, "smooth.frame_rate", 0)), IniBool(ini, "smooth.lock_camera", true),
                                         IniBool(ini, "smooth.screen_effects", false)))
    return false;
  static bool probes = false;
  if (probes) return true;
  probes = true;
  dev::AddLuaFunction("PSTF_ScreenFx", &LuaScreenFx);
  dev::AddLuaFunction("PSTF_SmoothState", &LuaState);
  dev::AddLuaFunction("PSTF_SmoothFrames", &LuaFrames);
  dev::AddLuaFunction("PSTF_SmoothTicks", &LuaTicks);
  dev::AddLuaFunction("PSTF_SmoothTickMs", &LuaTickMs);
  dev::AddLuaFunction("PSTF_SmoothFps", &LuaEngineFps);
  dev::AddLuaFunction("PSTF_SmoothTrace", &LuaTrace);
  dev::AddLuaFunction("PSTF_SmoothTraceResult", &LuaTraceResult);
  dev::AddLuaFunction("PSTF_SmoothLockFrames", &LuaLockFrames);
  dev::AddLuaFunction("PSTF_LockCamera", &LuaLock);
  dev::AddLuaFunction("PSTF_SmoothShown", &LuaShown);
  return true;
}

void LiveSmooth(std::string_view id, int v) {
  const bool on = v != 0;
  bool ok = true;
  if (id == "smooth.interpolation") ok = Interpolation(on, ConfigOnDisk());
  if (id == "smooth.interpolation" && on) engine::InstallMouseMoves();
  else if (id == "smooth.portraits") ok = Faces(on);
  else if (id == "smooth.key_scroll") ok = Keys(on, IniBool(ConfigOnDisk(), "smooth.edge_scroll", false));
  else if (id == "smooth.edge_scroll") ok = Keys(IniBool(ConfigOnDisk(), "smooth.key_scroll", false), on);
  else if (!engine::InterpActive()) return;  // read from the ini when the interpolation is switched on
  else if (id == "smooth.frame_rate") engine::SetFrameRate(Rate(v));
  else if (id == "smooth.lock_camera") engine::SetLockFollow(on);
  else if (id == "smooth.screen_effects") engine::SetScreenFxOn(on);
  if (!ok) LiveFailed();
}

}  // namespace

void InstallSmooth(const IniMap& ini) {
  if (!IniBool(ini, "smooth.portraits", false)) Log("smooth: portrait in-between frames disabled in ini");
  else if (Faces(true)) Log("smooth: HD portrait faces are drawn with their in-between frames");
  // Keyboard camera: independent of the interpolation.
  if (!IniBool(ini, "smooth.key_scroll", false)) Log("key scroll: disabled in ini (the engine's keyboard scrolling)");
  else Keys(true, IniBool(ini, "smooth.edge_scroll", false));
  if (!IniBool(ini, "smooth.interpolation", false)) Log("smooth: interpolation disabled in ini");
  else Interpolation(true, ini);
  // With the fight HUD or the faster loop a mouse move costs the most; with both off the engine reads its events as ever.
  if (IniBool(ini, "smooth.interpolation", false) || IniBool(ini, "tbc.enabled", false)) engine::InstallMouseMoves();
  for (const char* id : {"smooth.interpolation", "smooth.frame_rate", "smooth.lock_camera", "smooth.screen_effects", "smooth.key_scroll",
                         "smooth.edge_scroll", "smooth.portraits"})
    RegisterLive(id, &LiveSmooth);
}

}  // namespace pstf::smooth
