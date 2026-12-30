// SPDX-License-Identifier: GPL-2.0-or-later
// Test probe: real input. PSTF_Input(script) queues mouse/key events (input_queue.h); a tick handler pushes one
// per main-loop iteration into SDL's queue (engine/input.*), where CChitin::ProcessEvents reads them like a hand.
// The tick handler is added on the first PSTF_Input call, so nothing runs in a normal game.
// Log: `input: <event> (window x,y)` per event pushed, `input: script "..." -> N events`.
#include "modules/dev/input_probe.h"

#include <cstdio>
#include <string>

#include "core/log.h"
#include "core/tick.h"
#include "engine/input.h"
#include "engine/lua.h"
#include "engine/sprites.h"
#include "modules/dev/input_queue.h"
#include "modules/dev/lua_bridge.h"
#include "platform/platform.h"

namespace pstf::dev {
namespace {
InputQueue g_q;
bool g_tick = false;
int g_sx = 0, g_sy = 0;  // last mouse point, engine screen px
// The last `world` point: a button event re-resolves it (the follow camera may have moved the view since the move)
// and pushes a motion there in the same frame, so the press lands on that world point.
bool g_world = false;
int g_wx = 0, g_wy = 0;
int g_pushed = 0, g_failed = 0;
std::string g_last;

void PushOne(const InputEvent& e) {
  char what[96] = {};
  bool ok = false;
  int wx = -1, wy = -1;
  switch (e.kind) {
    case InputEvent::Move:
    case InputEvent::World: {
      int sx = e.a, sy = e.b;
      if (e.kind == InputEvent::World && !engine::WorldToUi(e.a, e.b, &sx, &sy)) {
        std::snprintf(what, sizeof what, "world %d,%d: no visible area", e.a, e.b);
        break;
      }
      g_sx = sx, g_sy = sy;
      g_world = e.kind == InputEvent::World;
      g_wx = e.a, g_wy = e.b;
      if (engine::ScreenToWindow(sx, sy, &wx, &wy)) ok = engine::PushMouseMotion(wx, wy);
      std::snprintf(what, sizeof what, "%s %d,%d -> screen %d,%d", e.kind == InputEvent::World ? "world" : "move",
                    e.a, e.b, sx, sy);
      break;
    }
    case InputEvent::Down:
    case InputEvent::Up: {
      int sx = g_sx, sy = g_sy;
      const bool moved = g_world && engine::WorldToUi(g_wx, g_wy, &sx, &sy) && (sx != g_sx || sy != g_sy);
      if (moved && engine::ScreenToWindow(sx, sy, &wx, &wy) && engine::PushMouseMotion(wx, wy)) {
        Log("input: view moved: world %d,%d now at screen %d,%d (was %d,%d)", g_wx, g_wy, sx, sy, g_sx, g_sy);
        g_sx = sx, g_sy = sy;
      }
      if (engine::ScreenToWindow(g_sx, g_sy, &wx, &wy))
        ok = engine::PushMouseButton(e.a, e.kind == InputEvent::Down, e.b, wx, wy);
      std::snprintf(what, sizeof what, "button %d %s (clicks %d) at %d,%d, engine pick %X", e.a,
                    e.kind == InputEvent::Down ? "down" : "up", e.b, g_sx, g_sy,
                    static_cast<unsigned>(engine::PickedId()));
      break;
    }
    case InputEvent::KeyDown:
    case InputEvent::KeyUp:
      ok = engine::PushKey(e.a, ScanCode(e.a), e.b, e.kind == InputEvent::KeyDown);
      std::snprintf(what, sizeof what, "key %X %s mod %X", static_cast<unsigned>(e.a),
                    e.kind == InputEvent::KeyDown ? "down" : "up", static_cast<unsigned>(e.b));
      break;
    case InputEvent::Wait: return;
  }
  ++(ok ? g_pushed : g_failed);
  g_last = what;
  Log("input: %s (window %d,%d)%s", what, wx, wy, ok ? "" : " NOT PUSHED");
}

void OnTick(uint64_t) {
  InputEvent e;
  if (g_q.Next(plat::TickMs(), &e)) PushOne(e);
}

// PSTF_Input(script) -> events queued (-1 bad script, -2 input unavailable). Script: input_queue.h.
int __cdecl LuaInput(engine::LuaState* L) {
  const std::string script = engine::LuaStringArg(L, 1);
  std::string err;
  int n = -1;
  if (!engine::InputAvailable()) {
    n = -2;
    err = "input unavailable (manifest or no CVidMode)";
  } else {
    const size_t before = g_q.q.size();
    if (ParseInput(script, &g_q.q, &err)) n = static_cast<int>(g_q.q.size() - before);
    if (!g_tick && n >= 0) g_tick = AddTickHandler(&OnTick, "dev input");
  }
  Log("input: script \"%s\" -> %d events%s%s", script.c_str(), n, err.empty() ? "" : ": ", err.c_str());
  engine::LuaPushNumber(L, n);
  return 1;
}
// PSTF_InputState() -> pending events (a running wait counts 1), pushed, failed, last mouse screen x, y, last event.
int __cdecl LuaInputState(engine::LuaState* L) {
  for (int v : {static_cast<int>(g_q.Pending(plat::TickMs())), g_pushed, g_failed, g_sx, g_sy})
    engine::LuaPushNumber(L, v);
  engine::LuaPushString(L, g_last.c_str());
  return 6;
}
// PSTF_ScreenToWindow(sx, sy) -> window x, y (-1 none) and back to screen x, y (the round trip check).
int __cdecl LuaScreenToWindow(engine::LuaState* L) {
  const int sx = static_cast<int>(engine::LuaNumberArg(L, 1, 0)), sy = static_cast<int>(engine::LuaNumberArg(L, 2, 0));
  int wx = -1, wy = -1, bx = -1, by = -1;
  if (engine::InputAvailable() && engine::ScreenToWindow(sx, sy, &wx, &wy)) engine::WindowToScreen(wx, wy, &bx, &by);
  Log("lua: PSTF_ScreenToWindow(%d, %d) -> %d,%d back %d,%d", sx, sy, wx, wy, bx, by);
  for (int v : {wx, wy, bx, by}) engine::LuaPushNumber(L, v);
  return 4;
}
// PSTF_WorldToScreen(x, y) -> engine screen x, y of a world point (-1 no visible area).
int __cdecl LuaWorldToScreen(engine::LuaState* L) {
  int sx = -1, sy = -1;
  if (!engine::WorldToUi(static_cast<int>(engine::LuaNumberArg(L, 1, 0)),
                             static_cast<int>(engine::LuaNumberArg(L, 2, 0)), &sx, &sy))
    sx = sy = -1;
  engine::LuaPushNumber(L, sx);
  engine::LuaPushNumber(L, sy);
  return 2;
}
// PSTF_ObjectPoint(id) -> world x, y where the object's own IsOver holds (where a click picks it), -1 none.
int __cdecl LuaObjectPoint(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  int x = -1, y = -1;
  if (!engine::ObjectPointOver(id, &x, &y)) x = y = -1;
  Log("lua: PSTF_ObjectPoint(%X) -> %d,%d", static_cast<unsigned>(id), x, y);
  engine::LuaPushNumber(L, x);
  engine::LuaPushNumber(L, y);
  return 2;
}
// PSTF_ClickObject(id[, x, y]) -> 1 when the object's own click handler ran (OnActionButton at x, y; default the
// PSTF_ObjectPoint point). Injected mouse motion does not make the area pick containers (CGameArea::AIUpdate pick
// stays -1 over them), so a test clicks objects through the handler OnActionButtonUp would call.
int __cdecl LuaClickObject(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  int x = static_cast<int>(engine::LuaNumberArg(L, 2, -1)), y = static_cast<int>(engine::LuaNumberArg(L, 3, -1));
  if (x < 0 && !engine::ObjectPointOver(id, &x, &y)) x = y = -1;
  const bool ok = x >= 0 && engine::ObjectClick(id, x, y);
  Log("input: click object %X at %d,%d -> %s", static_cast<unsigned>(id), x, y, ok ? "its OnActionButton ran" : "no handler");
  engine::LuaPushNumber(L, ok ? 1 : 0);
  return 1;
}
// PSTF_MouseMoves([on]) -> hook in, on, moves folded into a newer one, moves left for the next frame (0 = the engine's way: A/B).
int __cdecl LuaMouseMoves(engine::LuaState* L) {
  const engine::MouseMoveStats s = engine::MouseMoves(static_cast<int>(engine::LuaNumberArg(L, 1, -1)));
  engine::LuaPushNumber(L, s.installed ? 1 : 0);
  engine::LuaPushNumber(L, s.on ? 1 : 0);
  engine::LuaPushNumber(L, double(s.merged));
  engine::LuaPushNumber(L, double(s.waited));
  Log("lua: PSTF_MouseMoves -> installed %d, on %d, %llu merged, %llu left for the next frame", s.installed ? 1 : 0, s.on ? 1 : 0,
      static_cast<unsigned long long>(s.merged), static_cast<unsigned long long>(s.waited));
  return 4;
}
// PSTF_MouseFlood(hz, ms, x0, y0, x1, y1) -> 1: a mouse reporting hz moves a second, to and fro between two screen points.
int __cdecl LuaMouseFlood(engine::LuaState* L) {
  int a[6], x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  for (int i = 0; i < 6; ++i) a[i] = static_cast<int>(engine::LuaNumberArg(L, i + 1, 0));
  const bool ok = engine::ScreenToWindow(a[2], a[3], &x0, &y0) && engine::ScreenToWindow(a[4], a[5], &x1, &y1) &&
                  engine::MouseFlood(a[0], a[1], x0, y0, x1, y1);
  Log("input: mouse flood %d Hz for %d ms, %d,%d to %d,%d%s", a[0], a[1], a[2], a[3], a[4], a[5], ok ? "" : ": NOT started");
  engine::LuaPushNumber(L, ok ? 1 : 0);
  return 1;
}
}  // namespace

void RegisterInputProbe() {
  AddLuaFunction("PSTF_MouseMoves", &LuaMouseMoves);
  AddLuaFunction("PSTF_MouseFlood", &LuaMouseFlood);
  AddLuaFunction("PSTF_Input", &LuaInput);
  AddLuaFunction("PSTF_InputState", &LuaInputState);
  AddLuaFunction("PSTF_ScreenToWindow", &LuaScreenToWindow);
  AddLuaFunction("PSTF_WorldToScreen", &LuaWorldToScreen);
  AddLuaFunction("PSTF_ObjectPoint", &LuaObjectPoint);
  AddLuaFunction("PSTF_ClickObject", &LuaClickObject);
}

}  // namespace pstf::dev
