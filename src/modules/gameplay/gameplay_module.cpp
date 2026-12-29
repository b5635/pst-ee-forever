// SPDX-License-Identifier: GPL-2.0-or-later
// [gameplay] ghoul_paralysis (rules: ghoul_touch.h). A landed melee hit is noted inside the engine's swing; on the next frame
// the hold goes onto the victim as an ordinary effect, so the save, immunities and feedback are the engine's own.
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
#include "engine/sprites.h"
#include "modules/dev/lua_bridge.h"
#include "modules/gameplay/ghoul_touch.h"
#include "modules/net/net_bus.h"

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

void InstallGameplay(const IniMap& ini) {
  const bool on = IniBool(ini, "gameplay.ghoul_paralysis", false);
  dev::AddLuaFunction("PSTF_GhoulTouch", &LuaGhoulTouch);
  RegisterLive("gameplay.ghoul_paralysis", &LiveGhouls);
  net::On(net::NetMsg::GhoulTouch, &OnGhoulTouch);
  g.on = on && Hook();
  Log("gameplay: ghouls' hits %s", g.on ? "can paralyze (25%, save vs death, 30 s)"
                                 : on  ? "do NOT paralyze: the engine's bytes differ"
                                       : "do not paralyze (off in ini)");
}

}  // namespace pstf::gameplay
