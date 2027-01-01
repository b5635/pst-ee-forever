// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/frame.h"
#include "engine/combat.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>
#include "platform/platform.h"

#include "core/log.h"
#include "core/patch.h"
#include "core/perf.h"
#include "engine/gl_world.h"
#include "engine/render.h"
#include "engine/sprites.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"
#include "modules/lighting/lighting_logic.h"
#include "modules/smooth/smooth_logic.h"

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace pstf::engine {
namespace {

template <class T>
T R(uint64_t va) {
  return *reinterpret_cast<const volatile T*>(va);
}

// Snap distances (GemRB: actors 64, projectiles 256 map units). A jump past these is a teleport or an
// area change and draws at its real position instead of sliding there.
constexpr float kSnapSprite = 64.0f;
constexpr float kSnapObject = 256.0f;

using AsyncFn = void(__fastcall*)(void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
using GameSyncFn = void(__fastcall*)(void*);
using DelayFn = void(__cdecl*)(uint32_t);
using Render3Fn = void(__fastcall*)(void*, void*, void*);
using Render2Fn = void(__fastcall*)(void*, void*);
using ScrollDestFn = void(__fastcall*)(void*, const int32_t*);

AsyncFn g_async = nullptr;             // CBaldurChitin::AsynchronousUpdate, the world update
GameSyncFn g_game_sync = nullptr;      // CInfGame::SynchronousUpdate, called inside the draw pass
DelayFn g_delay = nullptr;             // SDL_Delay, EE's frame cap
ScrollDestFn g_scroll_dest = nullptr;  // CInfinity::SetScrollDest (the lock camera's call)
uint64_t g_sprite_render = 0;          // trampolines: CGameSprite::Render / HealthBar / Markers
uint64_t g_bar_render = 0;
uint64_t g_marker_render = 0;
uint64_t g_temporal_render = 0;        // CGameTemporal::Render: projectiles

smooth::TickPacer g_pacer;             // accumulated real time, spent one tick_ms per world update
std::vector<smooth::Track> g_tracks;   // one per object-array index (id >> 16)
uint32_t g_serial = 0;                 // world updates since install (0 = none yet)
float g_alpha = 0.0f;                  // this iteration's fraction into the current tick (one per frame)
double g_next_ms = 0.0;                // nominal start of the next iteration (fixed-timestep pacing)
double g_frame_ms = 16.0;              // iteration interval
uint64_t g_frames = 0;
uint64_t g_ticks = 0;
bool g_tick_frame = false;             // this iteration ran the world update
bool g_on = false;
bool g_lockstep = false;               // a multiplayer screen is up: no draw-only iterations
bool g_timer = false;                  // the system can wait parts of a millisecond, else SDL_Delay

// The lock camera's dest as the engine computed it on the latest tick (raw, before SetScrollDest clamps).
struct LockDest {
  uint64_t inf = 0;       // compare only; re-read from the visible area before use
  int32_t raw_x = 0, raw_y = 0;
  int32_t pos_x = 0, pos_y = 0;  // the creature's integer position the raw dest was computed from
  int32_t id = -1;
  uint32_t serial = 0;    // tick it was set on
} g_lock;
bool g_lock_on = false;
uint64_t g_lock_frames = 0;  // frames the view followed the shown position (probe)

// Trace probe (PSTF_SmoothTrace): one row per loop iteration for one creature.
struct TraceRow {
  double t_ms;
  int tick, sx, sy, dx, dy, vx, vy;
  float alpha, ex, ey;
};
int32_t g_trace_id = -1;
int g_trace_left = 0;
std::vector<TraceRow> g_trace;
TraceRow g_row{};
bool g_row_open = false;
TraceResult g_trace_result;

using plat::NowMs;

int EngineFps() {
  int fps = R<int32_t>(sym::kVaEngineFps);
  if (fps < 1 || fps > 240) fps = 40;  // CChitin::InitInstance clamps to 10..90, else 40
  return fps;
}

// EE's own tick interval as the engine counts it (whole ms), and the exact one we pace at.
uint32_t TickMs() {
  const uint32_t ms = 1000u / static_cast<uint32_t>(EngineFps());
  return ms ? ms : 1u;
}
double TickMsExact() { return 1000.0 / double(EngineFps()); }

uint64_t ViewAreaPtr() {
  const uint64_t g = GameObject();
  if (!g) return 0;
  const uint64_t a = R<uint64_t>(g + sym::kOffGameAreas + 8ull * R<uint8_t>(g + sym::kOffGameVisibleIdx));
  return PlausiblePtr(a) ? a : 0;
}

smooth::Track* TrackOf(int32_t id) {
  const int idx = (id >> 16) & 0x7FFF;
  if (idx >= static_cast<int>(g_tracks.size())) g_tracks.resize(static_cast<size_t>(idx) + 1);
  return &g_tracks[static_cast<size_t>(idx)];
}

// Where this mover is shown this frame (exact, world pixels). False when there is nothing to slide
// (not observed on the latest tick: a fresh object, a new area).
bool ShownAt(int32_t id, float* x, float* y) {
  if (!g_on) return false;
  const smooth::Track* t = TrackOf(id);
  if (!t->Current(id, g_serial)) return false;
  t->At(g_serial, g_alpha, x, y);
  return true;
}

// The shown position as an integer shift from where the engine draws the object.
bool ShiftOf(int32_t id, const MoveState& m, int* dx, int* dy) {
  *dx = *dy = 0;
  float x = 0.0f, y = 0.0f;
  if (!ShownAt(id, &x, &y)) return false;
  *dx = smooth::Pixel(x) - m.draw_x;
  *dy = smooth::Pixel(y) - m.draw_y;
  return *dx != 0 || *dy != 0;
}

// Every mover of the current area reports where the world update left it.
void Observe() {
  const uint32_t serial = g_serial;
  for (const auto& s : AllSprites()) {
    MoveState m;
    if (SpriteMoveState(s.id, &m)) TrackOf(s.id)->Observe(s.id, m.x, m.y, serial, kSnapSprite);
  }
  for (const auto& o : AllObjects()) {
    MoveState m;
    if (ObjectMoveState(o.id, &m)) TrackOf(o.id)->Observe(o.id, m.x, m.y, serial, kSnapObject);
  }
}

// --- trace probe ---------------------------------------------------------------------------------
void TraceView(int* vx, int* vy) {
  *vx = *vy = -1;
  const uint64_t a = ViewAreaPtr();
  if (!a) return;
  *vx = R<int32_t>(a + sym::kOffAreaInfinity + sym::kOffInfView);
  *vy = R<int32_t>(a + sym::kOffAreaInfinity + sym::kOffInfView + 4);
}

void TraceClose() {
  if (!g_row_open) return;
  g_row_open = false;
  TraceView(&g_row.vx, &g_row.vy);
  g_trace.push_back(g_row);
  if (--g_trace_left > 0) return;
  Log("smooth trace: %zu rows for %X (t_ms tick alpha engine exact shift view)", g_trace.size(),
      static_cast<unsigned>(g_trace_id));
  for (const auto& r : g_trace)
    Log("smooth trace: %.2f %d %.2f %d,%d %.2f,%.2f %d,%d %d,%d", r.t_ms, r.tick, r.alpha, r.sx, r.sy, r.ex, r.ey,
        r.dx, r.dy, r.vx, r.vy);
  Log("smooth trace: end");
  // Summary for PSTF_SmoothTraceResult: frames drawn, frames inside the walk where the shown position
  // did not move, and the largest wobble of the creature against the view (screen = shown - view).
  TraceResult res;
  std::vector<const TraceRow*> drawn;
  for (const auto& r : g_trace)
    if (r.dx != -9999) drawn.push_back(&r);
  res.frames = static_cast<int>(drawn.size());
  int first = -1, last = -1;
  for (size_t i = 1; i < drawn.size(); ++i) {
    const bool moved = drawn[i]->sx + drawn[i]->dx != drawn[i - 1]->sx + drawn[i - 1]->dx ||
                       drawn[i]->sy + drawn[i]->dy != drawn[i - 1]->sy + drawn[i - 1]->dy;
    if (moved) {
      if (first < 0) first = static_cast<int>(i);
      last = static_cast<int>(i);
    }
  }
  double moved_at = first > 0 ? drawn[static_cast<size_t>(first)]->t_ms : 0.0;
  for (int i = first; first > 0 && i <= last; ++i) {
    const auto* a = drawn[static_cast<size_t>(i) - 1];
    const auto* b = drawn[static_cast<size_t>(i)];
    if (a->sx + a->dx == b->sx + b->dx && a->sy + a->dy == b->sy + b->dy) {
      ++res.still;
    } else {
      // How long the shown position stood still before this frame moved it.
      res.hold_ms = std::max(res.hold_ms, static_cast<int>(b->t_ms - moved_at + 0.5));
      moved_at = b->t_ms;
    }
    ++res.walk;
  }
  if (!drawn.empty()) {
    const int x0 = drawn[0]->sx + drawn[0]->dx - drawn[0]->vx, y0 = drawn[0]->sy + drawn[0]->dy - drawn[0]->vy;
    for (const auto* r : drawn) {
      const int ex = std::abs(r->sx + r->dx - r->vx - x0), ey = std::abs(r->sy + r->dy - r->vy - y0);
      res.wobble = std::max(res.wobble, std::max(ex, ey));
    }
  }
  res.done = true;
  g_trace_result = res;
  Log("smooth trace: summary frames %d, walk frames %d, standing still %d, longest hold %d ms, wobble %d px",
      res.frames, res.walk, res.still, res.hold_ms, res.wobble);
  g_trace.clear();
  g_trace_id = -1;
}

void TraceOpen(bool tick) {
  if (g_trace_id == -1 || g_trace_left <= 0) return;
  g_row = TraceRow{};
  g_row.t_ms = NowMs();
  g_row.tick = tick ? 1 : 0;
  g_row.alpha = g_alpha;
  g_row.dx = g_row.dy = -9999;
  g_row_open = true;
}

bool ScreenFxHold();  // below

// Deathbolt's lightning stays until the next tick: the engine takes it away after one draw (symbols.h kRvaDeathBoltRender).
uint64_t g_bolt_render = 0;  // trampoline
uint64_t g_bolt_flash = 0;   // the flash picture we kept on (valid until the world updates: only AI removes it)
uint64_t g_bolt_flashes = 0;

void EndBoltFlash() {
  if (g_bolt_flash) *reinterpret_cast<volatile int32_t*>(g_bolt_flash + sym::kOffProjShown) = 0;
  g_bolt_flash = 0;
}

void __fastcall BoltRender(void* self, void* area, void* vid) {
  const uint64_t flash = R<uint64_t>(reinterpret_cast<uint64_t>(self) + sym::kOffDeathBoltFlash);
  const bool shown = PlausiblePtr(flash) && R<int32_t>(flash + sym::kOffProjShown) != 0;
  reinterpret_cast<Render3Fn>(g_bolt_render)(self, area, vid);
  if (!shown || !ScreenFxHold()) return;
  if (g_bolt_flash != flash && g_bolt_flashes++ < 5) Log("smooth: Deathbolt's lightning stays on for its tick");
  *reinterpret_cast<volatile int32_t*>(flash + sym::kOffProjShown) = 1;
  g_bolt_flash = flash;
}

// --- loop ----------------------------------------------------------------------------------------
// The connection screen and the multiplayer lobby work in two halves, one in the update and one in the draw pass
// (TimerAsynchronousUpdate / TimerSynchronousUpdate), and count on them taking turns. A draw-only iteration between them made
// the host open its session before the network type it had just picked was set: a crash in the engine's dead online lobby.
// So these screens run exactly as without us: one update per iteration at the engine's own frame rate.
bool LockstepScreen(void* chitin) {
  const uint64_t e = R<uint64_t>(reinterpret_cast<uint64_t>(chitin) + sym::kOffChitinActiveEngine);
  if (!PlausiblePtr(e)) return false;
  const uint64_t async = R<uint64_t>(R<uint64_t>(e) + sym::kOffEngineVtAsync);
  return async == sym::kImageBase + sym::kRvaConnectionAsync || async == sym::kImageBase + sym::kRvaLobbyAsync;
}

void __fastcall AsyncDetour(void* chitin, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e) {
  ++g_frames;
  TraceClose();
  if (!g_on) {
    g_async(chitin, a, b, c, d, e);
    return;
  }
  const bool lockstep = LockstepScreen(chitin);
  if (lockstep != g_lockstep) {
    g_lockstep = lockstep;
    g_pacer = {};
    Log("smooth: %s", lockstep ? "multiplayer screen: one update per frame, as the engine does it" : "in-between frames again");
  }
  const double tick = TickMsExact();
  if (lockstep || g_pacer.Due(NowMs(), tick)) {
    g_tick_frame = true;
    ++g_ticks;
    EndBoltFlash();
    {
      perf::Scope timed("(world update)");
      g_async(chitin, a, b, c, d, e);
    }
    if (++g_serial == 0) ++g_serial;  // 0 stays reserved for "never observed"
    Observe();
  } else {
    // Draw-only iteration: the world does not advance, and neither does the logic the draw pass runs.
    g_tick_frame = false;
  }
  // One alpha for the whole frame, so every mover (and the camera) is shown at the same instant.
  g_alpha = g_pacer.Alpha(tick);
  TraceOpen(g_tick_frame);
}

void __fastcall GameSyncDetour(void* game) {
  if (g_on && !g_tick_frame) return;
  g_game_sync(game);
}

// Waits until the given instant: a high-resolution timer when there is one (no busy loop), else
// SDL_Delay in whole ms (timeBeginPeriod(1) is set).
double g_spare_ms = -1.0;

void WaitUntil(double target) {
  const double now = NowMs();
  if (target <= now) return;
  const double wait = target - now;
  {
    perf::Scope waited("(smooth pacing wait)");
    if (!g_timer || !plat::WaitPrecise(wait)) g_delay(static_cast<uint32_t>(wait));
  }
  if (const double late = NowMs() - target; late > 0.05) perf::Add("(woken late)", late);
}

// Timing only: tells the buffer swap (the driver can wait there) from the engine's drawing in the perf lines.
using SwapFn = void(__fastcall*)(void* window);
SwapFn g_swap = nullptr;
void __fastcall TimedSwap(void* window) {
  perf::Scope timed("(swap)");
  g_swap(window);
}

void __fastcall DelayDetour(uint32_t engine_ms) {
  if (!g_on || g_lockstep) {
    g_next_ms = 0.0;
    g_spare_ms = -1.0;
    g_delay(engine_ms);
    return;
  }
  // Pacing on a nominal grid: the grid advances by the frame interval from the previous nominal
  // instant, so a wake-up that overshoots is absorbed by a shorter wait instead of shifting every frame.
  const double now = NowMs();
  // Never slower than the tick rate (EE's fps can change at runtime: Baldur.lua, the options screen),
  // or the world could not take its ticks one per iteration and would fall behind.
  const double frame = g_frame_ms < TickMsExact() ? g_frame_ms : TickMsExact();
  if (g_next_ms == 0.0) g_next_ms = now;
  double nominal = g_next_ms + frame;
  if (now > nominal + frame) nominal = now;  // fell behind by more than a frame: resync
  g_next_ms = nominal;
  g_spare_ms = nominal > now ? nominal - now : 0.0;
  WaitUntil(nominal);
}

// --- per-draw steps of the engine (screen shake, menu fade) -----------------------------------------------------------
using ShakeFn = void(__fastcall*)(void*);
using DrawTopFn = char(__fastcall*)(void*);
ShakeFn g_shake = nullptr;
DrawTopFn g_draw_top = nullptr;
bool g_fx_on = false;
bool ScreenFxHold() { return g_on && g_fx_on; }
ScreenFxStats g_fx;

// One shake or fade: ticks from its first draw to its last, draws, and the steps the engine took.
struct FxRun {
  uint64_t tick0 = 0;
  int draws = 0, steps = 0;
  void Draw(bool step) {
    if (!draws++) tick0 = g_ticks;
    steps += step ? 1 : 0;
  }
  ScreenFxRun End() {
    const ScreenFxRun r{static_cast<int>(g_ticks - tick0), draws, steps};
    draws = steps = 0;
    return r;
  }
} g_shake_run, g_fade_run;

template <class T>
void W(uint64_t va, T v) {
  *reinterpret_cast<volatile T*>(va) = v;
}

void __fastcall ShakeDetour(void* inf) {
  const uint64_t s = reinterpret_cast<uint64_t>(inf) + sym::kOffInfShake;
  if (!R<int32_t>(s)) {
    if (g_shake_run.draws) {
      g_fx.shake = g_shake_run.End();
      ++g_fx.shakes;
      Log("smooth: screen shake over: %d ticks, %d draws, %d steps", g_fx.shake.ticks, g_fx.shake.draws, g_fx.shake.steps);
    }
    g_shake(inf);
    return;
  }
  const bool hold = g_fx_on && g_on && !g_tick_frame;
  int32_t v[5];
  for (int i = 0; i < 5; ++i) v[i] = R<int32_t>(s + 4ull * i);
  // A shake that does not end names itself: offsets and steps at its start and every 150 ticks after.
  if (!g_shake_run.draws || (g_tick_frame && (g_ticks - g_shake_run.tick0) % 150 == 149))
    Log("smooth: screen shake %s: offset %d,%d step %d,%d", g_shake_run.draws ? "still running" : "starts", v[1], v[2], v[3], v[4]);
  g_shake(inf);
  if (hold)
    for (int i = 0; i < 5; ++i) W<int32_t>(s + 4ull * i, v[i]);
  bool stepped = false;
  for (int i = 1; i < 3; ++i) stepped |= R<int32_t>(s + 4ull * i) != v[i];
  if (stepped || g_shake_run.draws) g_shake_run.Draw(stepped);  // no step: the game is paused or not shown
}

// An active portal counts its draws and asks for a spark every 6th: between two ticks the count and what it asked for stay.
using TriggerRenderFn = uint64_t(__fastcall*)(void*, void*, void*);
TriggerRenderFn g_trigger_render = nullptr;
uint64_t __fastcall TriggerRenderDetour(void* trigger, void* area, void* vid) {
  const uint64_t t = reinterpret_cast<uint64_t>(trigger);
  const auto count = R<uint8_t>(t + sym::kOffTriggerPortalCount);
  const auto piece = R<int32_t>(t + sym::kOffTriggerPortalPiece), spark = R<int32_t>(t + sym::kOffTriggerPortalSpark);
  const uint64_t r = g_trigger_render(trigger, area, vid);
  if (R<uint8_t>(t + sym::kOffTriggerPortalCount) == count) return r;  // no active portal
  ++g_fx.portal_draws;
  if (!g_fx_on || !g_on || g_tick_frame) return r;
  ++g_fx.portal_held;
  W<uint8_t>(t + sym::kOffTriggerPortalCount, count);
  W<int32_t>(t + sym::kOffTriggerPortalPiece, piece);
  W<int32_t>(t + sym::kOffTriggerPortalSpark, spark);
  return r;
}

char __fastcall DrawTopDetour(void* rect) {
  const uint64_t f = sym::kVaMenuFade;
  const smooth::MenuFade now{R<int32_t>(f), R<int32_t>(f + 4)};
  if (now.state <= 0) return g_draw_top(rect);
  const bool hold = g_fx_on && g_on && !g_tick_frame;
  if (hold) {
    const smooth::MenuFade held = smooth::HeldMenuFade(now);
    W<int32_t>(f, held.state);
    W<int32_t>(f + 4, held.alpha);
  }
  const char r = g_draw_top(rect);
  if (hold) {
    W<int32_t>(f, now.state);
    W<int32_t>(f + 4, now.alpha);
  }
  g_fade_run.Draw(!hold);
  if (R<int32_t>(f) > 0) return r;
  g_fx.fade = g_fade_run.End();
  ++g_fx.fades;
  Log("smooth: menu fade over: %d ticks, %d draws, %d steps", g_fx.fade.ticks, g_fx.fade.draws, g_fx.fade.steps);
  return r;
}

// --- draw shifts ---------------------------------------------------------------------------------
// Shift this object's drawn position for the duration of one engine draw call; the caller restores it.
bool ApplyShift(void* self, bool creature, int32_t* id, int* ox, int* oy) {
  const uint64_t p = reinterpret_cast<uint64_t>(self);
  if (!g_on || !PlausiblePtr(p)) return false;
  const int32_t i = SpriteIdOf(self);
  *id = i;
  MoveState m;
  if (!(creature ? SpriteMoveState(i, &m) : ObjectMoveState(i, &m))) return false;
  int dx = 0, dy = 0;
  const bool moved = ShiftOf(i, m, &dx, &dy);
  if (creature && g_row_open && i == g_trace_id && g_row.dx == -9999) {
    g_row.sx = m.draw_x;
    g_row.sy = m.draw_y;
    g_row.ex = m.x;
    g_row.ey = m.y;
    g_row.dx = dx;
    g_row.dy = dy;
  }
  if (!moved) return false;
  return creature ? ShiftSpritePos(i, dx, dy, ox, oy) : ShiftObjectPos(i, dx, dy, ox, oy);
}

void RevertShift(int32_t id, bool creature, int x, int y) {
  if (creature)
    RestoreSpritePos(id, x, y);
  else
    RestoreObjectPos(id, x, y);
}

int32_t g_rendering = -1;  // RenderingSprite
PoseFn g_pose = nullptr;

// Creatures held back from the engine's back list (SetKeepPlace), drawn before the first one that stands in front of them.
struct Held {
  void *self, *area, *vid;
  int y;
};
std::vector<Held> g_held;
KeepPlaceFn g_keep = nullptr;
bool g_putting = false;
int g_kept = 0;
void __fastcall SpriteRender(void* self, void* area, void* vid);

void PutHeld(int up_to_y) {
  if (g_held.empty() || g_putting) return;
  g_putting = true;
  std::stable_sort(g_held.begin(), g_held.end(), [](const Held& a, const Held& b) { return a.y < b.y; });
  size_t n = 0;
  for (; n < g_held.size() && g_held[n].y <= up_to_y; ++n) {
    SpriteRender(g_held[n].self, g_held[n].area, g_held[n].vid);
    ++g_kept;
  }
  g_held.erase(g_held.begin(), g_held.begin() + static_cast<std::ptrdiff_t>(n));
  g_putting = false;
}
void PutAllHeld() { PutHeld(INT32_MAX); }

// True = it is drawn later.
bool HoldBack(void* self, void* area, void* vid) {
  const uint64_t p = reinterpret_cast<uint64_t>(self);
  if (!g_keep || g_putting || !PlausiblePtr(p) || WorldPassArea() != reinterpret_cast<uint64_t>(area)) return false;
  const int y = R<int32_t>(p + sym::kOffSpritePosY);
  if (R<uint8_t>(p + sym::kOffObjectVertList) != R<uint8_t>(sym::kVaListBack)) {
    PutHeld(y);
    return false;
  }
  if (!g_keep(SpriteIdOf(self))) return false;
  g_held.push_back({self, area, vid, y});
  return true;
}

void __fastcall SpriteRender(void* self, void* area, void* vid) {
  if (HoldBack(self, area, vid)) return;
  int32_t id = -1, ox = 0, oy = 0;
  const bool shifted = ApplyShift(self, true, &id, &ox, &oy);
  const int32_t keep = g_rendering;
  g_rendering = PlausiblePtr(reinterpret_cast<uint64_t>(self)) ? SpriteIdOf(self) : -1;
  const int frame = g_pose && g_rendering != -1 ? g_pose(g_rendering) : -1;
  const int was = frame >= 0 ? SwapAnimFrame(g_rendering, frame) : -1;
  reinterpret_cast<Render3Fn>(g_sprite_render)(self, area, vid);
  if (was >= 0) SwapAnimFrame(g_rendering, was);
  g_rendering = keep;
  if (shifted) RevertShift(id, true, ox, oy);
}

void __fastcall BarRender(void* self, void* vid) {
  int32_t id = -1, ox = 0, oy = 0;
  const bool shifted = ApplyShift(self, true, &id, &ox, &oy);
  reinterpret_cast<Render2Fn>(g_bar_render)(self, vid);
  if (shifted) RevertShift(id, true, ox, oy);
}

// Also the lighting's UI marks (gl_world.h UiMarkBegin): the circles this draws land in the world before the composite, so
// what they change is kept and shown unlit. The rect is round the feet where it is drawn (shifted above).
void __fastcall MarkerRender(void* self, void* vid) {
  int32_t id = -1, ox = 0, oy = 0;
  const bool shifted = ApplyShift(self, true, &id, &ox, &oy);
  bool mark = false;
  const uint64_t p = reinterpret_cast<uint64_t>(self);
  if (PlausiblePtr(p)) {
    const float x = float(R<int32_t>(p + sym::kOffSpritePosX)), y = float(R<int32_t>(p + sym::kOffSpritePosY));
    const float r[4] = {x - lighting::kMarkHalfW, y - lighting::kMarkUp, x + lighting::kMarkHalfW, y + lighting::kMarkDown};
    mark = UiMarkBegin(r);
  }
  reinterpret_cast<Render2Fn>(g_marker_render)(self, vid);
  if (mark) UiMarkEnd();
  if (shifted) RevertShift(id, true, ox, oy);
}

void __fastcall TemporalRender(void* self, void* area, void* vid) {
  int32_t id = -1, ox = 0, oy = 0;
  const bool shifted = ApplyShift(self, false, &id, &ox, &oy);
  reinterpret_cast<Render3Fn>(g_temporal_render)(self, area, vid);
  if (shifted) RevertShift(id, false, ox, oy);
}

// --- lock camera ---------------------------------------------------------------------------------
// The engine's lock camera, once per tick: remember the dest it asked for and the position it used.
void __fastcall LockScrollDest(void* inf, const int32_t* pt) {
  g_scroll_dest(inf, pt);
  if (!g_on || !pt) return;
  const uint64_t c = R<uint64_t>(sym::kVaBaldurChitin);
  const uint64_t w = c ? R<uint64_t>(c + sym::kOffChitinWorldScreen) : 0;
  const int32_t id = PlausiblePtr(w) ? R<int32_t>(w + sym::kOffWorldScrollLock) : -1;
  MoveState m;
  if (id == -1 || !SpriteMoveState(id, &m)) return;
  g_lock.inf = reinterpret_cast<uint64_t>(inf);
  g_lock.raw_x = pt[0];
  g_lock.raw_y = pt[1];
  g_lock.pos_x = m.draw_x;
  g_lock.pos_y = m.draw_y;
  g_lock.id = id;
  g_lock.serial = g_serial + 1;  // the world update in progress; g_serial counts it once it returns
}

// Before each world draw: the locked view follows where the creature is SHOWN, by the same shift the
// draw hook gives it, so the creature stays still on screen and the world glides under it. Only while
// the engine itself set the dest on the latest tick (lock on, same area, world screen): otherwise the
// view is the engine's.
void LockFollow() {
  if (!g_on || !g_lock_on || g_lock.serial != g_serial || g_lock.id == -1) return;
  const uint64_t area = ViewAreaPtr();
  if (!area || area + sym::kOffAreaInfinity != g_lock.inf) return;
  int x = 0, y = 0;
  if (!InterpDrawPos(g_lock.id, &x, &y)) return;
  // raw was computed from pos; the shown pixel differs from it by the slide (and by any step the
  // creature took later in the same world update).
  const int32_t pt[2] = {g_lock.raw_x + (x - g_lock.pos_x), g_lock.raw_y + (y - g_lock.pos_y)};
  g_scroll_dest(reinterpret_cast<void*>(g_lock.inf), pt);
  *reinterpret_cast<volatile int16_t*>(area + sym::kOffAreaScrollSpeed) = 0;
  ++g_lock_frames;
}

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

const sym::Symbol* FindData(uint32_t rva) {
  for (const auto& s : sym::kData)
    if (s.rva == rva) return &s;
  return nullptr;
}

uint32_t DisplayHz() {
#ifdef PSTF_LINUX_GAME  // X11 or Wayland: the game's own SDL knows
  struct {
    uint32_t format;
    int w, h, hz;
    void* data;
  } mode{};
  const bool known = reinterpret_cast<int (*)(int, void*)>(sym::kVaSdlDisplayMode)(0, &mode) == 0;
  const uint32_t hz = known && mode.hz > 0 ? static_cast<uint32_t>(mode.hz) : 0;
#else
  const uint32_t hz = plat::DisplayHz();
#endif
  return hz > 1 ? hz : 60;
}

int g_fx_sites = 0;

// Shake and menu fade at tick rate: optional, each call site on its own.
void InstallScreenFx() {
  const struct {
    uint32_t rva;
    void* to;
    uint64_t want;
    const char* what;
  } sites[] = {{sym::kRvaShakeCall, reinterpret_cast<void*>(&ShakeDetour), sym::kVaShakeDisplace, "screen shake"},
               {sym::kRvaDrawTopCall, reinterpret_cast<void*>(&DrawTopDetour), sym::kVaDrawTop, "menu fade"}};
  g_shake = reinterpret_cast<ShakeFn>(sym::kVaShakeDisplace);
  g_draw_top = reinterpret_cast<DrawTopFn>(sym::kVaDrawTop);
  int& n = g_fx_sites;
  for (const auto& s : sites) {
    const sym::Symbol* m = Find(s.rva);
    if (!m || !CheckSymbol(*m) || RedirectCall(*m, s.to) != s.want) {
      Log("smooth: %s: the call differs; it runs at the draw rate", s.what);
      continue;
    }
    ++n;
  }
  if (const sym::Symbol* p = FindData(sym::kRvaSlotTriggerRender); p && CheckSymbol(*p)) {
    g_trigger_render = reinterpret_cast<TriggerRenderFn>(R<uint64_t>(reinterpret_cast<uint64_t>(Va(p->rva))));
    if (!ReplacePointer(*p, reinterpret_cast<void*>(&TriggerRenderDetour))) g_trigger_render = nullptr;
  }
  if (!g_trigger_render) Log("smooth: portals: their draw differs; they throw sparks at the draw rate");
  const sym::Symbol* bolt = Find(sym::kRvaDeathBoltRender);
  const sym::Symbol* off = Find(sym::kRvaDeathBoltFlashOff);
  if (n && bolt && off && CheckSymbol(*off))
    g_bolt_render = InlineHook(*bolt, sizeof sym::kDeathBoltRenderBytes, reinterpret_cast<void*>(&BoltRender));
  if (!g_bolt_render) Log("smooth: Deathbolt's lightning: its draw differs; it shows for one drawn frame");
  if (n) Log("smooth: screen shakes and menu fades keep their length (%d of 2 sites)", n);
}

// The lock follow: optional. Without it the lock camera is the engine's (it jumps per tick).
void InstallLockFollow() {
  const uint32_t need[] = {sym::kRvaLockScrollDestCall, sym::kRvaLockIdRead, sym::kRvaLockSpeedStore,
                           sym::kRvaAreaDestRead, sym::kRvaAreaSpeedRead};
  for (uint32_t r : need) {
    const sym::Symbol* s = Find(r);
    if (!s || !CheckSymbol(*s)) {
      Log("smooth: lock camera bytes differ; the lock camera keeps the engine's tick-rate steps");
      return;
    }
  }
  if (!InstallWorldPreDraw(&LockFollow)) {
    Log("smooth: no pre-draw hook; the lock camera keeps the engine's tick-rate steps");
    return;
  }
  const uint64_t dest = RedirectCall(*Find(sym::kRvaLockScrollDestCall), reinterpret_cast<void*>(&LockScrollDest));
  if (dest != sym::kVaSetScrollDest) {
    Log("smooth: lock camera call not patched (target %llX)", static_cast<unsigned long long>(dest));
    return;
  }
  g_scroll_dest = reinterpret_cast<ScrollDestFn>(dest);
}

bool g_installed = false;

bool InstallMarkers() {
  if (g_marker_render) return true;
  const sym::Symbol* s = Find(sym::kRvaMarkersRender);
  if (!s || !CheckSymbol(*s)) return false;
  g_marker_render = InlineHook(*s, sizeof(sym::kMarkersRenderBytes), reinterpret_cast<void*>(&MarkerRender));
  return g_marker_render != 0;
}

// The same for CGameSprite::Render: whose picture is being drawn (RenderingSprite), with or without the interpolation.
bool InstallSprites() {
  if (g_sprite_render) return true;
  const sym::Symbol* s = Find(sym::kRvaSpriteRender);
  if (!s || !CheckSymbol(*s)) return false;
  g_sprite_render = InlineHook(*s, sizeof(sym::kSpriteRenderBytes), reinterpret_cast<void*>(&SpriteRender));
  return g_sprite_render != 0;
}

bool Install() {
  const uint32_t need[] = {sym::kRvaDelayCall, sym::kRvaGameSyncCall, sym::kRvaFpsRead,
                           sym::kRvaSpriteRender, sym::kRvaHealthBarRender, sym::kRvaMarkersRender,
                           sym::kRvaTemporalRender, sym::kRvaWalkStepXRead, sym::kRvaWalkAccXRead,
                           sym::kRvaWalkAccYAdd, sym::kRvaWalkPosX, sym::kRvaWalkPosY};
  int ok = 0;
  for (uint32_t r : need) {
    if ((r == sym::kRvaMarkersRender && g_marker_render) ||  // in already: InstallMarkerHook, InstallSpriteDrawHook
        (r == sym::kRvaSpriteRender && g_sprite_render)) {
      ++ok;
      continue;
    }
    if (const sym::Symbol* s = Find(r)) ok += CheckSymbol(*s) ? 1 : 0;
  }
  const sym::Symbol* slot = FindData(sym::kRvaSlotChitinAsync);
  if (!slot || ok != static_cast<int>(sizeof(need) / sizeof(need[0])) || !CheckSymbol(*slot)) {
    Log("smooth: hook bytes do not match this Torment.exe (%d/%zu); interpolation off", ok,
        sizeof(need) / sizeof(need[0]));
    return false;
  }

  const uint64_t async = ReplacePointer(*slot, reinterpret_cast<void*>(&AsyncDetour));
  if (async != sym::kVaChitinAsyncUpdate) {
    Log("smooth: tick gate not patched (target %llX); interpolation off",
        static_cast<unsigned long long>(async));
    return false;
  }
  g_async = reinterpret_cast<AsyncFn>(async);

  const sym::Symbol& cap = *Find(sym::kRvaDelayCall);  // a call on Windows, a jump at the end of the function on Linux
  void* const paced = reinterpret_cast<void*>(&DelayDetour);
  const uint64_t delay = cap.bytes[0] == 0xE9 ? RedirectJump(cap, paced) : RedirectCall(cap, paced);
  if (delay != sym::kVaSDLDelay) {
    Log("smooth: frame cap not patched (target %llX); interpolation off",
        static_cast<unsigned long long>(delay));
    return false;
  }
  g_delay = reinterpret_cast<DelayFn>(delay);

  if (const sym::Symbol* flip = Find(sym::kRvaSwapCall); flip && CheckSymbol(*flip)) {
    g_swap = reinterpret_cast<SwapFn>(static_cast<uintptr_t>(sym::kVaSwapWindow));
    RedirectCall(*flip, reinterpret_cast<void*>(&TimedSwap));
  }

  const uint64_t sync = RedirectCall(*Find(sym::kRvaGameSyncCall), reinterpret_cast<void*>(&GameSyncDetour));
  if (sync != sym::kVaGameSyncUpdate) {
    Log("smooth: draw-pass logic gate not patched (target %llX); interpolation off",
        static_cast<unsigned long long>(sync));
    return false;
  }
  g_game_sync = reinterpret_cast<GameSyncFn>(sync);

  if (!g_sprite_render)
    g_sprite_render = InlineHook(*Find(sym::kRvaSpriteRender), sizeof(sym::kSpriteRenderBytes),
                                 reinterpret_cast<void*>(&SpriteRender));
  g_bar_render = InlineHook(*Find(sym::kRvaHealthBarRender), sizeof(sym::kHealthBarRenderBytes),
                            reinterpret_cast<void*>(&BarRender));
  if (!g_marker_render)
    g_marker_render = InlineHook(*Find(sym::kRvaMarkersRender), sizeof(sym::kMarkersRenderBytes),
                                 reinterpret_cast<void*>(&MarkerRender));
  g_temporal_render = InlineHook(*Find(sym::kRvaTemporalRender), sizeof(sym::kTemporalRenderBytes),
                                 reinterpret_cast<void*>(&TemporalRender));
  if (!g_sprite_render || !g_bar_render || !g_marker_render || !g_temporal_render) {
    // The loop hooks are in, so keep them: with g_on false they pass straight through (vanilla).
    Log("smooth: draw hooks not installed; interpolation off");
    return false;
  }

  g_installed = true;
  return true;
}

// frame_rate 0 = the display's refresh rate; never below the tick rate (one iteration per tick at
// least, or the world would fall behind).
uint32_t SetRate(uint32_t frame_fps) {
  uint32_t hz = frame_fps ? frame_fps : DisplayHz();
  if (hz > 240) hz = 240;
  if (hz < 10) hz = 10;
  g_frame_ms = 1000.0 / double(hz);
  g_next_ms = 0.0;
  return hz;
}

}  // namespace

void SetDrawPose(PoseFn fn) { g_pose = fn; }
void SetKeepPlace(KeepPlaceFn fn) {
  g_keep = fn;
  SetBeforeComposite(&PutAllHeld);
}
int KeptPlaces() { return g_kept; }

bool InstallMarkerHook() { return InstallMarkers(); }
bool InstallSpriteDrawHook() { return InstallSprites(); }

void SetScreenFxOn(bool on) {
  static bool tried = false;
  if (on && !tried) tried = true, InstallScreenFx();
  g_fx_on = on && g_fx_sites > 0;
}

void SetLockFollow(bool on) {
  static bool tried = false;
  if (on && !tried) tried = true, InstallLockFollow();
  g_lock_on = on && g_scroll_dest;
}

namespace {

void Start(uint32_t frame_fps, bool lock_follow, bool screen_fx) {
  const uint32_t hz = SetRate(frame_fps);
  // A high-resolution timer waits to within ~0.5 ms without a busy loop; else short SDL_Delay waits
  // need the 1 ms system timer, or every wait rounds up to 15.6 ms and the tick rate drifts down.
  g_timer = plat::PreciseWaits();
  // From here on the pacer decides which iteration is a tick; what was seen before a switch off is no track.
  g_pacer = {};
  g_tick_frame = true;
  if (++g_serial == 0) ++g_serial;
  g_on = true;
  SetLockFollow(lock_follow);
  SetScreenFxOn(screen_fx);
  Log("smooth: interpolation installed, %.2f ms iterations (~%u draws/s), EE tick %.2f ms = %d ticks/s, "
      "%s timer, lock camera %s",
      g_frame_ms, hz, TickMsExact(), EngineFps(), g_timer ? "high-resolution" : "sleep",
      g_lock_on ? "follows the shown position" : "engine");
}

}  // namespace

bool InstallFrameInterpolation(uint32_t frame_fps, bool lock_follow, bool screen_fx) {
  if (g_on) return true;
  if (!g_installed) {
    static bool failed = false;  // half in: the detours pass through, a second try would find our own bytes
    if (failed || !Install()) return !(failed = true);
  }
  Start(frame_fps, lock_follow, screen_fx);
  return true;
}

void StopFrameInterpolation() {
  if (!g_on) return;
  g_on = false;
  g_tick_frame = true;
  Log("smooth: interpolation off, one draw per world tick as the engine does it");
}

void SetFrameRate(uint32_t frame_fps) {
  if (!g_on) return;
  const uint32_t hz = SetRate(frame_fps);
  Log("smooth: %.2f ms iterations (~%u draws/s)", g_frame_ms, hz);
}

ScreenFxStats ScreenFxState() {
  ScreenFxStats s = g_fx;
  s.on = g_fx_on;
  return s;
}

int32_t RenderingSprite(bool* known) {
  *known = g_sprite_render != 0;
  return g_rendering;
}

bool InterpDrawPos(int32_t id, int* x, int* y) {
  if (!x || !y) return false;
  MoveState m;
  if (!SpriteMoveState(id, &m)) return false;
  int dx = 0, dy = 0;
  ShiftOf(id, m, &dx, &dy);
  *x = m.draw_x + dx;
  *y = m.draw_y + dy;
  return true;
}

TraceResult InterpTraceResult() { return g_trace_result; }

void InterpTrace(int32_t id, int frames) {
  g_trace_result = TraceResult{};
  g_trace.clear();
  g_row_open = false;
  g_trace_id = id;
  g_trace_left = frames;
}

bool LockCamera(int32_t id) {
  const uint64_t c = R<uint64_t>(sym::kVaBaldurChitin);
  const uint64_t w = c ? R<uint64_t>(c + sym::kOffChitinWorldScreen) : 0;
  if (!PlausiblePtr(w)) return false;
  *reinterpret_cast<volatile int32_t*>(w + sym::kOffWorldScrollLock) = id;
  return true;
}

bool InterpActive() { return g_on; }
double InterpSpareMs() { return g_spare_ms; }
bool InterpTickFrame() { return !g_on || g_tick_frame; }
uint64_t InterpFrames() { return g_frames; }
uint64_t InterpTicks() { return g_ticks; }
uint64_t InterpLockFrames() { return g_lock_frames; }
uint32_t InterpTickMs() { return TickMs(); }
float InterpAlpha() { return g_alpha; }
int InterpEngineFps() { return R<int32_t>(sym::kVaEngineFps); }

}  // namespace pstf::engine
