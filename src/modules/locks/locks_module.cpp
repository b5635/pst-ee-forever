// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/locks/locks_module.h"

#include <cstdio>
#include <map>
#include <string>
#include <tuple>

#include "core/live_options.h"
#include "core/log.h"
#include "core/text_en.h"
#include "core/tick.h"
#include "engine/containers.h"
#include "engine/locks.h"
#include "engine/lua.h"
#include "engine/menu.h"
#include "engine/sprites.h"
#include "engine/world.h"
#include "modules/dev/lua_bridge.h"
#include "modules/locks/lock_rules.h"
#include "modules/locks/locks_menu.h"
#include "modules/net/net_bus.h"
#include "modules/rolls/roll_panel.h"
#include "modules/rolls/roll_sync.h"

namespace pstf::locks {
namespace {

using engine::LockAct;
using engine::LockStep;
using engine::LockTry;

enum class State { Opening, Open, Rolled, Resolved, Cancelled };

struct Attempt {
  LockAct act = LockAct::Pick;
  int32_t actor = -1, target = -1;
  bool door = false;
  int difficulty = 0, dc = 0, mod = 0;
  int blocked_hours = 0;  // > 0: a failure blocks this try; the panel only says so
  State state = State::Opening;
  rolls::D20 roll;
};

using Key = std::tuple<int, int32_t, int32_t>;  // act, actor, target

struct G {
  bool on = false, sounds = true;
  int retry_hours = 1;
  bool have = false;
  Attempt cur;
  std::map<Key, uint32_t> fails;  // world tick of the last failure
} g;

const char* ActName(LockAct a) { return a == LockAct::Pick ? "pick" : "bash"; }
const char* StateName(State s) {
  switch (s) {
    case State::Opening: return "opening";
    case State::Open: return "open";
    case State::Rolled: return "rolled";
    case State::Resolved: return "resolved";
    case State::Cancelled: return "cancelled";
  }
  return "?";
}

uint32_t Now() {
  uint32_t t = 0;
  engine::WorldTime(&t, nullptr);
  return t;
}

bool InParty(int32_t id) {
  for (int32_t p : engine::PartyIds())
    if (p == id) return true;
  return false;
}

bool Same(const Attempt& a, const LockTry& t) { return a.act == t.act && a.actor == t.actor && a.target == t.target; }

// In a multiplayer game the host's rules count.
bool RollsOn() { return g.on && net::Rule("locks.rolls", 1) != 0; }
int RetryHours() { return net::Rule("locks.retry_hours", g.retry_hours); }

void TellFail(LockAct act, int32_t actor, int32_t target, bool failed) {
  rolls::NetLockFail f;
  f.act = static_cast<uint32_t>(act == LockAct::Pick ? 0 : 1), f.actor = net::IdOf(actor), f.target = net::IdOf(target), f.failed = failed;
  net::Send(f.Pack());
}
void OnLockFail(int32_t from, net::NetReader& r) {
  rolls::NetLockFail f;
  if (!f.Read(r)) return;
  const int32_t actor = net::Local(f.actor), target = net::Local(f.target);
  if (actor == -1 || target == -1) return;
  const LockAct act = f.act == 0 ? LockAct::Pick : LockAct::Bash;
  const Key k{static_cast<int>(act), actor, target};
  if (f.failed) g.fails[k] = Now();
  else g.fails.erase(k);
  Log("locks: player %d: %s of %d by %d %s", from, ActName(act), target, actor, f.failed ? "failed" : "opened it");
}

LockStep OnLock(const LockTry& t) {
  if (!RollsOn() && !g.have) return LockStep::Vanilla;
  {
    // one line per approach (the engine calls every AI tick while the actor walks up)
    static Key last{-1, -1, -1};
    static bool last_range = false;
    const Key k{static_cast<int>(t.act), t.actor, t.target};
    if (k != last || t.in_range != last_range)
      Log("locks: %s of %s %d by %d: %s, %s, difficulty %d", ActName(t.act), t.door ? "door" : "container", t.target,
          t.actor, t.in_range ? "at the lock" : "walking up", t.locked ? "locked" : "not locked", t.difficulty);
    last = k;
    last_range = t.in_range;
  }
  if (!t.in_range || !Rollable(t.locked, t.difficulty) || !InParty(t.actor)) return LockStep::Vanilla;
  if (g.have) {
    if (!Same(g.cur, t)) return LockStep::Wait;  // one panel at a time: this one waits its turn
    switch (g.cur.state) {
      case State::Opening:
      case State::Open:
      case State::Rolled:
        return LockStep::Wait;
      case State::Cancelled:
        g.have = false;
        Log("locks: %s of %d by %d cancelled", ActName(t.act), t.target, t.actor);
        return LockStep::Cancel;
      case State::Resolved: {
        g.have = false;
        const bool ok = rolls::Succeeded(g.cur.roll.outcome);
        const Key k{static_cast<int>(t.act), t.actor, t.target};
        if (ok)
          g.fails.erase(k);
        else
          g.fails[k] = Now();
        TellFail(t.act, t.actor, t.target, !ok);
        Log("locks: %s of %d by %d handed to the engine: %s", ActName(t.act), t.target, t.actor, ok ? "open" : "fail");
        return ok ? LockStep::Succeed : LockStep::Fail;
      }
    }
  }
  Attempt a;
  a.act = t.act;
  a.actor = t.actor;
  a.target = t.target;
  a.door = t.door;
  a.difficulty = t.difficulty;
  if (t.act == LockAct::Pick) {
    a.dc = PickDc(t.difficulty);
    a.mod = PickModifier(t.lockpicking, t.luck);
  } else {
    a.dc = BashDc(t.difficulty);
    a.mod = BashModifier(t.str, t.str_extra, t.luck);
  }
  const auto f = g.fails.find(Key{static_cast<int>(t.act), t.actor, t.target});
  if (f != g.fails.end()) a.blocked_hours = RetryHoursLeft(f->second, Now(), RetryHours());
  g.cur = a;
  g.have = true;
  Log("locks: %s %s %d (difficulty %d) by %d: DC %d, modifier %+d (lockpicking %d, STR %d/%d, luck %d)%s",
      ActName(t.act), t.door ? "door" : "container", t.target, t.difficulty, t.actor, a.dc, a.mod, t.lockpicking, t.str,
      t.str_extra, t.luck, a.blocked_hours ? ", blocked by a failure" : "");
  return LockStep::Wait;
}

// --- Lua ------------------------------------------------------------------------------------------------

bool Live() {
  engine::SpriteInfo info;
  return g.have && engine::GetSprite(g.cur.actor, &info);
}

// PSTF_LockRoll() -> natural, total, outcome (0 fail, 1 success, 2 critical fail, 3 critical success); -1 when
// nothing can be rolled.
int __cdecl LuaRoll(engine::LuaState* L) {
  if (!g.have || g.cur.state != State::Open || g.cur.blocked_hours) {
    engine::LuaPushNumber(L, -1);
    return 1;
  }
  g.cur.roll = rolls::RollD20(g.cur.mod, g.cur.dc);
  g.cur.state = State::Rolled;
  Log("locks: roll %s %d: d20 %d %+d = %d vs DC %d -> %s", ActName(g.cur.act), g.cur.target, g.cur.roll.natural,
      g.cur.mod, g.cur.roll.total, g.cur.dc, rolls::OutcomeName(g.cur.roll.outcome));
  if (g.sounds) rolls::PlayRollSound(rolls::Succeeded(g.cur.roll.outcome), "locks");
  engine::LuaPushNumber(L, g.cur.roll.natural);
  engine::LuaPushNumber(L, g.cur.roll.total);
  engine::LuaPushNumber(L, static_cast<int>(g.cur.roll.outcome));
  return 3;
}

// PSTF_LockDone(): Continue after a roll; the next engine call hands the result over.
int __cdecl LuaDone(engine::LuaState*) {
  if (g.have) g.cur.state = g.cur.state == State::Rolled ? State::Resolved : State::Cancelled;
  return 0;
}

// PSTF_LockBack(): Back before a roll (or no panel): the action ends without a try.
int __cdecl LuaBack(engine::LuaState*) {
  if (g.have && g.cur.state != State::Rolled) g.cur.state = State::Cancelled;
  return 0;
}

int __cdecl LuaAlive(engine::LuaState* L) {
  engine::LuaPushBool(L, Live());
  return 1;
}

// Probe: PSTF_LockState() -> "state=open act=pick actor=.. target=.. difficulty=.. dc=.. mod=.. blocked=.. nat=..
// total=.. outcome=.. fails=N" ("state=none fails=N" without an attempt).
int __cdecl LuaState(engine::LuaState* L) {
  char b[256];
  if (g.have)
    std::snprintf(b, sizeof b, "state=%s act=%s actor=%d target=%d difficulty=%d dc=%d mod=%d blocked=%d nat=%d total=%d outcome=%d fails=%zu",
                  StateName(g.cur.state), ActName(g.cur.act), g.cur.actor, g.cur.target, g.cur.difficulty, g.cur.dc,
                  g.cur.mod, g.cur.blocked_hours, g.cur.roll.natural, g.cur.roll.total,
                  static_cast<int>(g.cur.roll.outcome), g.fails.size());
  else
    std::snprintf(b, sizeof b, "state=none fails=%zu", g.fails.size());
  static std::string last;
  if (last != b) Log("lua: PSTF_LockState -> %s", b);  // tests poll it every frame: log changes only
  last = b;
  engine::LuaPushString(L, b);
  return 1;
}

// Probe: PSTF_Locks(actor, radius px) -> "id:door|box:locked:difficulty:x,y:name;..." near the actor.
int __cdecl LuaLocks(engine::LuaState* L) {
  const std::string s = engine::LockObjects(static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1)),
                                            static_cast<int>(engine::LuaNumberArg(L, 2, 400)));
  Log("lua: PSTF_Locks -> %s", s.c_str());
  engine::LuaPushString(L, s.c_str());
  return 1;
}

// Test probe: PSTF_SetLock(id, locked 0|1, difficulty) -> true when written.
int __cdecl LuaSetLock(engine::LuaState* L) {
  const int32_t id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const bool locked = engine::LuaNumberArg(L, 2, 1) != 0;
  const int diff = static_cast<int>(engine::LuaNumberArg(L, 3, 0));
  const bool ok = engine::SetLock(id, locked, diff);
  Log("lua: PSTF_SetLock(%d, %d, %d) -> %s", id, locked ? 1 : 0, diff, ok ? "ok" : "no such door/container");
  engine::LuaPushBool(L, ok);
  return 1;
}

// Test probe: PSTF_LockForget(): no failure blocks a retry.
int __cdecl LuaForget(engine::LuaState*) {
  g.fails.clear();
  return 0;
}

// --- container outline colours ([locks] container_colors) ---
bool g_colors = false;
std::map<int32_t, bool> g_color_logged;  // container id -> outlined grey: one line per container and change

// The 'Empty' hint: the DLL sets pstfCtnEmpty while the real cursor is over an empty container (the engine's own
// pick, compared in containers.cpp); the PSTF_REVEAL menu's label puts it beside the cursor (reveal_menu.h).
int32_t g_hint_id = -1;
bool g_hint_stale = false;  // the colours went off (LiveColors, PSTF_ContainerColors(0)): any hint up is
                            // cleared by the next tick, or it would stick on screen with the colours off
void ContainerHint() {
  if (!g_colors) {
    // Colours off (or never on): no hint may stay up. The flag covers a pstfCtnEmpty set outside this module's
    // knowledge; g_hint_id != -1 is a hint that showed while the colours were on. The drain empties the
    // per-frame hover (the outline hook sets it even with the colours off): a stale one must not flash
    // 'Empty' when the colours come back on.
    engine::TakeHoveredContainer(nullptr, nullptr);
    if (g_hint_id != -1 || g_hint_stale) {
      g_hint_id = -1;
      g_hint_stale = false;
      engine::LuaDoString("pstfCtnEmpty = nil");
      Log("locks: container colours off: Empty hint off");
    }
    return;
  }
  int32_t id = -1;
  int items = -1;
  if (engine::TakeHoveredContainer(&id, &items) && items == 0) {
    int wx = 0, wy = 0;
    if (engine::CursorWorld(&wx, &wy)) {
      int ux = 0, uy = 0;
      if (engine::WorldToUi(wx, wy, &ux, &uy)) {
        if (g_hint_id != id) {
          g_hint_id = id;
          Log("locks: container %X empty under the cursor: Empty hint by it", static_cast<unsigned>(id));
        }
        char b[96];
        std::snprintf(b, sizeof b, "pstfCtnEmpty = {on = 1, x = %d, y = %d}", ux, uy);
        engine::LuaDoString(b);
        return;
      }
    }
  }
  if (g_hint_id != -1) {
    g_hint_id = -1;
    engine::LuaDoString("pstfCtnEmpty = nil");
    Log("locks: the cursor left the empty container: Empty hint off");
  }
}

// The hint's own tick, registered with the container colours (InstallContainerColors), not with the lock rolls:
// with locks.rolls=0 and container_colors=1 the hint still shows, and a hint up is still cleared when the
// colours go off. The rolls' Tick no longer calls ContainerHint, so it runs once.
void HintTick(uint64_t) { ContainerHint(); }

uint32_t ContainerColor(int32_t id, uint32_t engine_color, int items, bool pile) {
  if (!g_colors) return engine_color;
  const uint32_t c = ContainerOutlineColor(engine_color, items, pile);
  const bool empty = c != engine_color;
  const auto it = g_color_logged.find(id);
  if (it == g_color_logged.end() || it->second != empty) {
    if (g_color_logged.size() > 512) g_color_logged.clear();  // ids of areas left behind
    g_color_logged[id] = empty;
    Log("locks: container %X outlined %s (%d item(s)%s)", static_cast<unsigned>(id), empty ? "grey: empty" : "as the engine has it",
        items, pile ? ", a ground pile" : engine_color != kOutlineCyan ? ", thieving cursor colour" : "");
  }
  return c;
}

// PSTF_ContainerColors([on]) -> "on calls changed last_id last_items engine_color color" (hex colours 0xBBGGRR).
int __cdecl LuaColors(engine::LuaState* L) {
  if (engine::LuaTop(L) >= 1) {
    g_colors = engine::LuaNumberArg(L, 1, 1) != 0;
    if (!g_colors) g_hint_stale = true;  // a hint up when the colours go off: the next tick clears it
  }
  const engine::ContainerOutlineStats s = engine::ContainerOutline();
  char b[160];
  std::snprintf(b, sizeof b, "%d %llu %llu %X %d %06X %06X", g_colors ? 1 : 0, static_cast<unsigned long long>(s.calls),
                static_cast<unsigned long long>(s.changed), static_cast<unsigned>(s.last_id), s.last_items, s.last_engine,
                s.last_color);
  Log("lua: PSTF_ContainerColors -> %s", b);
  engine::LuaPushString(L, b);
  return 1;
}

bool ColorsPart() {  // the engine's outline call and the hint's tick, the first time the colours are on
  static bool in = false;
  if (in) return true;
  if (!engine::InstallContainerOutline(&ContainerColor)) return false;
  AddTickHandler(&HintTick, "container hint");  // the hint's tick lives with the colours, not with the rolls
  return in = true;
}

void LiveColors(std::string_view, int v) {
  const bool ok = !v || ColorsPart();
  g_colors = v && ok;
  if (!ok) LiveFailed();
  if (!g_colors) g_hint_stale = true;  // a hint up when the colours go off: the next tick clears it
}

void Tick(uint64_t) {
  // the 'Empty' hint is not here: it has its own tick with the container colours (HintTick), so it runs with
  // locks.rolls=0 too, and only once
  if (!g.have) return;
  if (g.cur.state == State::Opening) {
    const bool pick = g.cur.act == LockAct::Pick;
    std::string note = "nil";
    if (g.cur.blocked_hours) {
      note = engine::LuaQuote(Txf(g.cur.blocked_hours == 1 ? T::lock_retry_hour : T::lock_retry_hours,
                                  {std::to_string(g.cur.blocked_hours)}));
    }
    char c[448];
    std::snprintf(c, sizeof c, "pstfLockOpen{ title = %s, ab = %s, card = %d, mod = %d, dc = %d, note = %s, kind = %d }",
                  engine::LuaQuote(pick ? Tx(T::lock_pick_title) : (g.cur.door ? Tx(T::lock_bash_door) : Tx(T::lock_bash_lock))).c_str(),
                  engine::LuaQuote(pick ? Tx(T::lock_picking) : Tx(T::ab_strength)).c_str(), pick ? rolls::kCardDex : rolls::kCardStr,
                  g.cur.mod, g.cur.dc, note.c_str(),
                  static_cast<int>(pick ? rolls::RollKind::Pick : g.cur.door ? rolls::RollKind::BashDoor : rolls::RollKind::BashLock));
    g.cur.state = State::Open;
    const std::string err = engine::LuaDoString(c);
    if (!err.empty()) {
      Log("locks: panel failed: %s", err.c_str());
      g.cur.state = State::Cancelled;
    }
    return;
  }
  if (g.cur.state == State::Open || g.cur.state == State::Rolled) {
    // The panel went away without Continue/Back (closed by something else): do not leave the actor waiting.
    if (!Live()) {
      g.have = false;
      return;
    }
    engine::LuaDoString("if not pstfDr.open then PSTF_LockBack() end");
  }
}

// Off with a roll on screen: that one is finished, the next lock is the engine's.
void LiveRolls(std::string_view, int v) {
  const bool ok = !v || engine::InstallLockHooks(&OnLock);
  g.on = v && ok;
  net::SetRule("locks.rolls", g.on ? 1 : 0);
  Log("locks: rolls = %d from the options panel", v);
  if (!ok) LiveFailed();
}

void LiveRetry(std::string_view, int v) {
  g.retry_hours = v;
  net::SetRule("locks.retry_hours", v);
  Log("locks: retry_hours = %d from the options panel", v);
}

}  // namespace

void InstallContainerColors(const IniMap& ini) {
  const bool on = IniBool(ini, "locks.container_colors", false);
  dev::AddLuaFunction("PSTF_ContainerColors", &LuaColors);
  RegisterLive("locks.container_colors", &LiveColors);
  if (!on) {
    Log("locks: container colours disabled in ini");
    return;
  }
  if (!ColorsPart()) {
    Log("locks: container outline call differs from the manifest; container colours off");
    return;
  }
  g_colors = true;
  Log("locks: container colours on (empty containers outlined grey, 'Empty' hint by the cursor; the ones that hold "
      "something keep the engine's own highlight tint)");
}

void InstallLockRolls(const IniMap& ini) {
  net::SetRule("locks.rolls", 0);  // until they are in
  const bool on = IniBool(ini, "locks.rolls", false);
  if (!on && !IniBool(ini, "menu.ingame_options", false)) {  // with the options panel the menus are made ready
    Log("locks: lock rolls disabled in ini");
    return;
  }
  g.sounds = true;  // the roll sounds come with the rolls (no switch of their own)
  g.retry_hours = IniInt(ini, "locks.retry_hours", 1);
  if (!rolls::InstallRollPanel()) {
    Log("locks: no roll panel; lock rolls off");
    return;
  }
  if (!engine::WorldApiAvailable() || (on && !engine::InstallLockHooks(&OnLock))) {
    Log("locks: lock functions differ from the manifest; lock rolls off");
    return;
  }
  engine::AddMenuText(LockRollLua());
  dev::AddLuaFunction("PSTF_LockRoll", &LuaRoll);
  dev::AddLuaFunction("PSTF_LockDone", &LuaDone);
  dev::AddLuaFunction("PSTF_LockBack", &LuaBack);
  dev::AddLuaFunction("PSTF_LockAlive", &LuaAlive);
  dev::AddLuaFunction("PSTF_LockState", &LuaState);
  dev::AddLuaFunction("PSTF_Locks", &LuaLocks);
  dev::AddLuaFunction("PSTF_SetLock", &LuaSetLock);
  dev::AddLuaFunction("PSTF_LockForget", &LuaForget);
  AddTickHandler(&Tick, "locks");
  RegisterLive("locks.retry_hours", &LiveRetry);
  net::On(net::NetMsg::LockFail, &OnLockFail);
  net::SetRule("locks.rolls", on ? 1 : 0);
  RegisterLive("locks.rolls", &LiveRolls);
  net::SetRule("locks.retry_hours", g.retry_hours);
  g.on = on;
  Log("locks: installed, %s (sounds %s, retry after %d game hour(s))", on ? "on" : "off", g.sounds ? "on" : "off", g.retry_hours);
}

}  // namespace pstf::locks
