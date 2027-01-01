// SPDX-License-Identifier: GPL-2.0-or-later
// [gameplay] ghoul_paralysis (rules: ghoul_touch.h). A landed melee hit is noted inside the engine's swing; on the next frame
// the hold goes onto the victim as an ordinary effect, so the save, immunities and feedback are the engine's own.
// [gameplay] rogue_stealth (rules: rogue_stealth.h): as a fight starts each rogue of the party runs the engine's own Hide once.
#include "modules/gameplay/gameplay_module.h"

#include <algorithm>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "core/live_options.h"
#include "core/log.h"
#include "core/tick.h"
#include "engine/area_search.h"
#include "engine/combat.h"
#include "engine/lua.h"
#include "engine/party.h"
#include "engine/sprites.h"
#include "engine/stealth.h"
#include "engine/world.h"
#include "modules/dev/lua_bridge.h"
#include "modules/gameplay/ghoul_touch.h"
#include "modules/gameplay/rogue_stealth.h"
#include "modules/net/net_bus.h"
#include "modules/tbc/round_rules.h"
#include "modules/tbc/tbc_module.h"
#include "modules/tbc/turn_control.h"

namespace pstf::gameplay {
namespace {

struct Hit {
  int32_t ghoul = -1, victim = -1;
};
struct Check {  // did it hold? read once the engine has gone through the victim's effects
  Hit hit;
  int before = 0, wait = 0;
};
constexpr int kCheckFrames = 4;

struct State {
  bool on = false, hooked = false;
  int chance = kGhoulChance;  // PSTF_GhoulTouch changes it for a test
  std::vector<Hit> hits;
  std::vector<Check> checks;
  int seen = 0, asked = 0, held = 0;  // ghoul hits that could paralyze, those that asked for the save, those that held
  std::mt19937 rng{std::random_device{}()};

  bool stealth = false, stealth_ticks = false;
  FightWatch fight;
  uint32_t now = 0;
  uint64_t area = 0;
  int fights = 0, tries = 0, hidden = 0;  // fights begun with it on, rogues that tried, that hid
} g;

std::string Who(int32_t id) {
  char b[16];
  std::snprintf(b, sizeof b, "%X", static_cast<unsigned>(id));
  return b;
}

int Holds(int32_t id) {
  int n = 0;
  for (const engine::EffectEntry& e : engine::EffectEntries(id)) n += e.opcode == kOpParalyze;
  return n;
}

// The victim is this PC's: its save is rolled here.
void Paralyze(const Hit& h) {
  engine::EffectSpec e;
  e.opcode = kOpParalyze;
  e.param2 = kParalyzeWhom;
  e.timing = 0;  // duration in seconds
  e.duration = kParalyzeSeconds;
  e.save_type = kSaveVsDeath;
  const int before = Holds(h.victim);
  const bool ok = engine::ApplyEffect(h.victim, h.ghoul, e);
  Log("gameplay: ghoul %s hits %s: save vs death or paralyzed for %u s%s", Who(h.ghoul).c_str(), Who(h.victim).c_str(),
      kParalyzeSeconds, ok ? "" : " (the effect could not be applied)");
  if (ok) g.checks.push_back({h, before, kCheckFrames});
}

// Inside CGameSprite::Swing, before the damage: nothing may change here.
void OnMeleeHit(int32_t attacker, int32_t target) {
  if (g.on && attacker != -1 && target != -1 && g.hits.size() < 64) g.hits.push_back({attacker, target});
}

Touch TouchOf(const Hit& h) {
  Touch t;
  t.race = engine::CreatureRace(h.ghoul);
  t.anim = engine::SpriteAnimId(h.ghoul);
  if (!IsGhoul(t.race, t.anim)) return t;
  const std::vector<int32_t> party = engine::PartyIds();
  t.attacker_party = std::find(party.begin(), party.end(), h.ghoul) != party.end();
  t.victim_general = engine::CreatureGeneral(h.victim);
  engine::SpriteInfo s;
  t.victim_alive = engine::GetSprite(h.victim, &s) && s.alive;
  return t;
}

void Tick(uint64_t) {
  for (auto it = g.checks.begin(); it != g.checks.end();) {
    if (--it->wait > 0) {
      ++it;
      continue;
    }
    const bool held = Holds(it->hit.victim) > it->before;
    g.held += held;
    Log("gameplay: %s %s", Who(it->hit.victim).c_str(), held ? "is paralyzed" : "is not paralyzed (saved, immune or gone)");
    it = g.checks.erase(it);
  }
  if (g.hits.empty()) return;
  std::vector<Hit> hits;
  hits.swap(g.hits);
  if (!g.on) return;
  for (const Hit& h : hits) {
    if (!CanParalyze(TouchOf(h))) continue;
    ++g.seen;
    const int d100 = std::uniform_int_distribution<int>(1, 100)(g.rng);
    if (!AsksForSave(d100, g.chance)) continue;
    ++g.asked;
    if (net::Mine(h.victim)) {
      Paralyze(h);
    } else {  // another player's character: the save is rolled on the PC that runs it
      net::NetWriter w(net::NetMsg::GhoulTouch);
      w.Id(net::IdOf(h.ghoul)), w.Id(net::IdOf(h.victim));
      net::Send(w.Bytes());
    }
  }
}

// The PC that runs the ghoul has decided: this one only rolls the save.
void OnGhoulTouch(int32_t, net::NetReader& r) {
  const net::NetId ghoul = r.Id(), victim = r.Id();
  if (!r.Ok()) return;
  const Hit h{net::Local(ghoul), net::Local(victim)};
  if (h.victim != -1 && net::Mine(h.victim)) Paralyze(h);
}

// One try each. A creature another player runs hides on that PC, which sees the same fight begin.
void RoguesHide(const char* how) {
  ++g.fights;
  for (const int32_t id : engine::PartyIds()) {
    if (!net::Mine(id)) continue;
    Sneak s;
    engine::SpriteInfo info;
    uint8_t cls = 0, specific = 0;
    if (!engine::GetSprite(id, &info) || !engine::SpriteClass(id, &cls, &specific)) continue;
    const int64_t state = engine::SpriteState(id);
    s.cls = cls, s.alive = info.alive, s.here = engine::VisibleAreaKey() == info.area;
    s.able = !tbc::LosesTurn(state) && !tbc::EngineDrivesAi(state) && !tbc::IsConfused(state);
    s.state = static_cast<uint32_t>(state), s.modal = engine::ModalState(id);
    const char* why = WhyNotHide(s);
    if (why && !*why) continue;
    std::string said = why ? std::string("does not hide: ") + why : "";
    if (!why) {
      switch (engine::HideUnseen(id)) {
        case engine::HideResult::Hidden: ++g.tries, ++g.hidden, said = "hides"; break;
        case engine::HideResult::Failed: ++g.tries, said = "fails to hide"; break;
        case engine::HideResult::Barred: said = "does not hide: its stealth is disabled"; break;
        case engine::HideResult::Busy: said = "does not hide: the player is aiming something"; break;
        case engine::HideResult::Gone: said = "does not hide: not found"; break;
      }
    }
    Log("gameplay: %s fight starts: %s (%s, class %d, stealth %d) %s", how, engine::ScriptName(id).c_str(), Who(id).c_str(), s.cls,
        engine::DerivedStat(id, 27), said.c_str());  // STATS.IDS 27 STEALTH
  }
}

void StealthTick(uint64_t) {
  uint32_t now = 0;
  bool running = false;
  if (!g.stealth || !engine::WorldTime(&now, &running) || !running) return;
  FightWatch::Now n;
  const uint64_t area = engine::VisibleAreaKey();
  n.new_world = tbc::ClockSaysLoaded(g.now, now) || area != g.area;
  g.now = now, g.area = area;
  n.turn_based = tbc::TurnBasedMode(), n.running = tbc::FightRunning(), n.battle = engine::VisibleBattleCounter();
  if (g.fight.Step(n)) RoguesHide("a real-time");
}

bool HookStealth() {
  if (g.stealth_ticks) return true;
  if (!engine::InstallStealth() || !AddTickHandler(&StealthTick, "rogues hide")) return false;
  return g.stealth_ticks = true;
}

void LiveStealth(std::string_view, int v) {
  const bool ok = !v || HookStealth();
  g.stealth = v && ok;
  g.fight = {};
  Log("gameplay: rogue_stealth = %d from the options panel%s", v, ok ? "" : ": Hide differs from the manifest");
  if (!ok) LiveFailed();
}

// PSTF_RogueStealth([on]) -> on, fights that began with it on, tries, rogues that hid.
int __cdecl LuaRogueStealth(engine::LuaState* L) {
  if (const double on = engine::LuaNumberArg(L, 1, -1); on >= 0) g.stealth = on != 0 && HookStealth(), g.fight = {};
  for (const int v : {g.stealth ? 1 : 0, g.fights, g.tries, g.hidden}) engine::LuaPushNumber(L, v);
  return 4;
}
// PSTF_Modal(id) -> the creature's modal state (3 = stealth).
int __cdecl LuaModal(engine::LuaState* L) {
  engine::LuaPushNumber(L, engine::ModalState(static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1))));
  return 1;
}

bool Hook() {
  if (g.hooked) return true;
  if (!engine::EffectsAvailable() || !engine::InstallRollHooks() || !AddTickHandler(&Tick, "gameplay")) return false;
  engine::SetMeleeHitListener(&OnMeleeHit);
  g.hooked = true;
  return true;
}

void LiveGhouls(std::string_view, int v) {
  const bool ok = !v || Hook();
  g.on = v && ok;
  Log("gameplay: ghoul_paralysis = %d from the options panel%s", v, ok ? "" : ": the swing differs from the manifest");
  if (!ok) LiveFailed();
}

// PSTF_GhoulTouch([on[, chance]]) -> on, chance, ghoul hits that could paralyze, saves asked for, victims held.
int __cdecl LuaGhoulTouch(engine::LuaState* L) {
  if (const double on = engine::LuaNumberArg(L, 1, -1); on >= 0) g.on = on != 0 && Hook();
  if (const double c = engine::LuaNumberArg(L, 2, -1); c >= 0) g.chance = static_cast<int>(std::min(c, 100.0));
  for (const int v : {g.on ? 1 : 0, g.chance, g.seen, g.asked, g.held}) engine::LuaPushNumber(L, v);
  return 5;
}

}  // namespace

bool HitsParalyze(int32_t id) { return g.on && IsGhoul(engine::CreatureRace(id), engine::SpriteAnimId(id)); }

void TurnFightOpens() {
  if (g.stealth && g.fight.Opens()) RoguesHide("a turn-based");
}

bool LiesInWait(int32_t id) { return g.stealth && engine::ModalState(id) == engine::kModalStealth; }

void InstallGameplay(const IniMap& ini) {
  const bool stealth = IniBool(ini, "gameplay.rogue_stealth", false);
  dev::AddLuaFunction("PSTF_RogueStealth", &LuaRogueStealth);
  dev::AddLuaFunction("PSTF_Modal", &LuaModal);
  RegisterLive("gameplay.rogue_stealth", &LiveStealth);
  g.stealth = stealth && HookStealth();
  Log("gameplay: the party's rogues %s", g.stealth ? "try to hide as a fight starts"
                                         : stealth ? "do NOT hide as a fight starts: the engine's bytes differ"
                                                   : "don't hide by themselves (off in ini)");
  const bool on = IniBool(ini, "gameplay.ghoul_paralysis", false);
  dev::AddLuaFunction("PSTF_GhoulTouch", &LuaGhoulTouch);
  RegisterLive("gameplay.ghoul_paralysis", &LiveGhouls);
  net::On(net::NetMsg::GhoulTouch, &OnGhoulTouch);
  g.on = on && Hook();
  Log("gameplay: ghouls' hits %s", g.on ? "can paralyze (25%, save vs death, 5 s)"
                                 : on  ? "do NOT paralyze: the engine's bytes differ"
                                       : "do not paralyze (off in ini)");
}

}  // namespace pstf::gameplay
