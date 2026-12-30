// SPDX-License-Identifier: GPL-2.0-or-later
// [gameplay] enemy_items. Three jobs on the frame tick, each on the PC that runs the creature:
//   hand out   someone who may carry items (core/foe_items.h) and has come near the party gets them once, through the
//              engine's own CreateItem on that creature; a local variable (PFSTOCK) marks it, so it is saved with the game
//   keep       of each item handed out, a roll decides whether the party may take it if it is left over. If not, the engine's
//              own "undroppable" flag goes onto it
//   use        in real time: UseItem on itself, between two of its own actions. In a turn-based fight the turn asks (TurnUse)
#include "modules/gameplay/foe_items_module.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <vector>

#include "core/foe_items.h"
#include "core/live_options.h"
#include "core/log.h"
#include "core/tick.h"
#include "engine/area_search.h"
#include "engine/combat.h"
#include "engine/containers.h"
#include "engine/dialog_state.h"
#include "engine/lua.h"
#include "engine/party.h"
#include "engine/reach.h"
#include "engine/regions.h"
#include "engine/sprites.h"
#include "engine/world.h"
#include "modules/dev/lua_bridge.h"
#include "modules/net/net_bus.h"
#include "modules/tbc/census.h"
#include "modules/tbc/economy.h"
#include "modules/tbc/round_rules.h"
#include "modules/tbc/tbc_module.h"

namespace pstf::foe {
namespace {

constexpr uint32_t kLook = 8;            // world ticks (15 a second) between two looks round
constexpr uint32_t kRetry = 45;          // an order the creature's own script threw away is given again after this
constexpr uint32_t kUseGap = 90;         // real time: one item a round (6 s)
constexpr uint32_t kUseWait = 90;        // an item still there after this was not used
constexpr uint32_t kMissWait = 360;      // whom it could not reach (someone in the way) it leaves to others this long
constexpr uint32_t kLanding = 30;        // from an item's going to the hit points it gives
constexpr int kTries = 4;
constexpr double kStockFeet = 80;        // from the nearest party member: about a screen
constexpr const char* kMark = "PFSTOCK"; // a local variable of the creature (six letters of scope go in front of it)

enum class Stage : uint8_t { New, Giving, Marking, Done, Never };
struct Give {
  int item = -1;
  bool here = false;
};
struct Foe {
  std::string who;       // script name: a new creature can come under an old id
  Stage stage = Stage::New;
  std::vector<Give> gives;
  int tries = 0;
  uint32_t next = 0;     // world tick of the next step
  int using_ = -1, before = 0, fails = 0;  // the item ordered, how many it had
  uint32_t used_at = 0, next_use = 0;
  int32_t on = -1;       // whom the item ordered last is for
  int healing = 0;       // hit points on their way to `on` until heal_until: nobody else spends an item on the same wound
  uint32_t heal_until = 0;
  int32_t missed = -1;   // whom it could not reach with an item: left to others until missed_until
  uint32_t missed_until = 0;
  bool attack_again = false;
  uint32_t until[static_cast<int>(Group::Count)] = {};  // its effect counts as running
};

struct State {
  bool on = false, ticking = false;
  int chance = 100, recover = kDefaultRecover;
  std::map<int32_t, Foe> foes;
  std::map<int32_t, std::map<int, uint32_t>> gifts;  // creature -> item it was given the effect of -> world tick we count on it till
  std::map<int32_t, std::pair<uint32_t, uint32_t>> has;  // creature -> world tick looked at, GiftsOf
  uint32_t now = 0, looked = 0;
  uint64_t area = 0;
  std::mt19937 rng{std::random_device{}()};
  int stocked = 0, given = 0, lootable = 0, used = 0, failed = 0;  // since the start (probe)
} g;

int D100() { return std::uniform_int_distribution<int>(1, 100)(g.rng); }

std::string Who(int32_t id) {
  char b[16];
  std::snprintf(b, sizeof b, " (%X)", static_cast<unsigned>(id));
  return engine::ScriptName(id) + b;
}

Person PersonOf(const engine::SpriteInfo& s, bool party) {
  Person p;
  p.general = engine::CreatureGeneral(s.id), p.race = engine::CreatureRace(s.id), p.anim = engine::SpriteAnimId(s.id);
  uint8_t cls = 0, specific = 0;
  p.cls = engine::SpriteClass(s.id, &cls, &specific) ? cls : -1;
  p.faction = engine::CreatureFaction(s.id);
  p.ea = s.ea, p.max_hp = s.max_hp, p.alive = s.alive, p.party = party;
  const int32_t level = engine::DerivedStat(s.id, 34);  // STATS.IDS LEVEL
  p.level = std::clamp<int32_t>(level, 1, 50);
  return p;
}

struct Pockets {
  int held[kItemCount] = {};
  int slot[kItemCount];
};
Pockets Look(int32_t id) {
  Pockets p;
  std::fill(std::begin(p.slot), std::end(p.slot), -1);
  for (const engine::Carried& c : engine::CarriedItems(id))
    if (const int i = FindItem(c.res); i >= 0) p.held[i] += std::max(1, c.uses), p.slot[i] = c.slot;
  return p;
}
bool HasOfGroup(const Pockets& p, Group gr) {
  for (int i = 0; i < kItemCount; ++i)
    if (kItems[i].group == gr && p.held[i] > 0) return true;
  return false;
}

// The mark, read the way a script's Global("PFSTOCK","LOCALS",1) is: 1 set, 0 not, -1 unreadable.
int Marked(int32_t id) { return engine::EvalTrigger(id, 0x400F, 1, "", (std::string("LOCALS") + kMark).c_str()); }

bool Queued(int32_t id, uint16_t action) {
  const std::vector<uint16_t> q = engine::ActionQueue(id);
  return std::find(q.begin(), q.end(), action) != q.end();
}

constexpr size_t kFullPockets = 16;  // a merchant's or a hoarder's: a CreateItem without a free slot lands on the ground

// What it gets, rolled once. Someone who carries a thing of that kind already (the game gave it some) gets no more of it.
void Roll(int32_t id, const Person& p, Foe* f) {
  const Pockets have = Look(id);
  if (engine::CarriedItems(id).size() >= kFullPockets) return;
  const int band = BandOf(p.level);
  for (int gr = 0; gr < static_cast<int>(Group::Count); ++gr) {
    const Group group = static_cast<Group>(gr);
    if (!GroupAllows(group, p) || HasOfGroup(have, group)) continue;
    if (const int i = RollItem(group, band, g.chance, D100()); i >= 0) f->gives.push_back({i, false});
  }
  std::string t;
  for (const Give& v : f->gives) t += std::string(t.empty() ? "" : ", ") + kItems[v.item].res;
  Log("enemy items: %s, level %d, class %d: gets %s", Who(id).c_str(), p.level, p.cls, t.empty() ? "nothing" : t.c_str());
}

void Hand(int32_t id, Foe* f) {
  for (const Give& v : f->gives)
    if (!v.here && !engine::EvalAs(id, std::string("CreateItem(\"") + kItems[v.item].res + "\",1,0,0)"))
      Log("enemy items: %s: CreateItem was refused", Who(id).c_str());
}

// One step of the hand-out: the mark first, then the items, so nobody who has items can be without the mark and roll again on a
// later visit. True = it ordered something. The orders wait in the creature's own queue, so each is looked for before it is given again.
bool StockStep(int32_t id, Foe* f) {
  if (g.now < f->next) return false;
  f->next = g.now + 2;
  if (f->stage == Stage::Marking) {
    if (Marked(id) == 1) {
      f->tries = 0, f->used_at = g.now;
      if (f->gives.empty()) {
        f->stage = Stage::Done, f->used_at = 0;
        ++g.stocked;
        return false;
      }
      f->stage = Stage::Giving;
      Hand(id, f);
      return true;
    }
    if (Queued(id, 30) || (f->tries && g.now < f->used_at + kRetry)) return false;  // 30 = SetGlobal
    if (f->tries++ >= kTries) {
      Log("enemy items: %s: the mark can't be read back, so it gets no items", Who(id).c_str());
      f->stage = Stage::Never;
      return false;
    }
    f->used_at = g.now;
    engine::EvalAs(id, std::string("SetGlobal(\"") + kMark + "\",\"LOCALS\",1)");
    return true;
  }
  if (f->stage != Stage::Giving) return false;
  const Pockets p = Look(id);
  bool all = true;
  for (Give& v : f->gives) {
    if (v.here) continue;
    if (p.held[v.item] <= 0) {
      all = false;
      continue;
    }
    v.here = true;
    ++g.given;
    const bool left = CanRecover(D100(), g.recover);
    const bool ok = left || engine::KeepItem(id, p.slot[v.item], kItems[v.item].res, 1);
    if (left) ++g.lootable;
    Log("enemy items: %s has a %s in slot %d; %s", Who(id).c_str(), kItems[v.item].res, p.slot[v.item],
        left ? "the party can take it if it's left over"
        : ok ? "lost with its owner"
             : "its fields don't read as expected, so it can be taken after all");
  }
  if (all) {
    f->stage = Stage::Done, f->used_at = 0;
    ++g.stocked;
  } else if (!Queued(id, 82) && g.now >= f->used_at + kRetry) {  // 82 = CreateItem
    if (++f->tries >= kTries) {
      Log("enemy items: %s: its script never let the items through", Who(id).c_str());
      f->stage = Stage::Never;
      return false;
    }
    f->used_at = g.now;
    Hand(id, f);
    return true;
  }
  return false;
}

void Begin(int32_t id, const Person& p, Foe* f) {
  if (Marked(id) == 1) {  // it had its roll on an earlier visit, whatever came of it
    f->stage = Stage::Done;
    return;
  }
  Roll(id, p, f);
  f->tries = 0;
  f->next = g.now;
  f->stage = Stage::Marking;
  StockStep(id, f);
}

Foe* FoeOf(int32_t id) {
  Foe& f = g.foes[id];
  const std::string who = engine::ScriptName(id);
  if (f.who != who) f = Foe{}, f.who = who;
  return &f;
}

// "Thug uses: Clot Charm" in the game's message log; the creature's name comes from dialog.tlk.
void Tell(int32_t id, int item) {
  engine::SpriteInfo s;
  if (!engine::GetSprite(id, &s)) return;
  const std::string own = s.name_ref < 0 ? engine::OwnName(id) : "";
  if (s.name_ref < 0 && own.empty()) return;
  const std::string name = s.name_ref < 0 ? engine::LuaQuote(own) : "Infinity_FetchString(" + std::to_string(s.name_ref) + ")";
  const std::string line = engine::LuaQuote(Txf(T::foe_uses, {"\1", Tx(kItems[item].name)}));
  engine::LuaDoString(("local n = " + name + " Infinity_DisplayString((string.gsub(" + line + ", '\\1', function() return n end)))").c_str());
}

// The items whose effect it has already: what the engine says runs on it, and what we saw it being given.
uint32_t HasOf(int32_t id) {
  auto& [at, mask] = g.has[id];
  if (at == g.now && at) return mask;
  std::vector<std::string> running = tbc::RunningSpells(id);
  for (const auto& e : engine::ParentEffects(id))
    if (*e.parent) running.push_back(e.parent);
  if (const auto it = g.gifts.find(id); it != g.gifts.end())
    for (const auto& [item, until] : it->second)
      if (until > g.now) running.push_back(kItems[item].res);
  at = g.now;
  return mask = GiftsOf(running);
}
// Strength, Armor and Protection from Evil leave effects without a name, which only the turn-based part can tell apart: those are
// remembered as long as a buff of its own. The others are the engine's to say, once they have had time to land.
uint32_t GiftTicks(int item) {
  const std::string_view s = kItems[item].gives;
  return s == "SPWI211" || s == "SPWI102" || s == "SPPR106" ? kActiveSeconds * 15 : kUseWait;
}
int HealingFor(int32_t id) {
  int n = 0;
  for (const auto& [who, f] : g.foes)
    if (f.on == id && f.heal_until > g.now) n += f.healing;
  return n;
}
int HpSoon(const engine::SpriteInfo& s) {
  return s.hp <= 0 ? s.hp : std::min<int>(std::max<int>(s.hp, s.max_hp), s.hp + HealingFor(s.id));
}

foe::Need NeedOf(int32_t id, const engine::SpriteInfo& s, const Foe& f, bool foe_near) {
  foe::Need n;
  n.hp = HpSoon(s), n.max_hp = std::max<int>(1, s.max_hp), n.foe_near = foe_near;
  n.x = s.x, n.y = s.y;
  const Person me = PersonOf(s, false);
  n.calling = CallingOf(me.cls);
  for (int i = 0; i < static_cast<int>(Group::Count); ++i)
    if (f.until[i] > g.now) n.active |= 1u << i;
  const Pockets p = Look(id);
  std::copy(std::begin(p.held), std::end(p.held), n.held);
  bool gifts = false;  // only then is it worth asking what runs on whom
  for (int i = 0; i < kItemCount; ++i) gifts = gifts || (p.held[i] > 0 && *kItems[i].gives && kItems[i].use != Use::None);
  if (gifts) n.has = HasOf(id);
  const int32_t missed = f.missed_until > g.now ? f.missed : -1;
  const std::vector<int32_t> party = engine::PartyIds();
  const int32_t see_inv = engine::DerivedStat(id, 81), true_sight = engine::DerivedStat(id, 118);
  for (const int32_t pid : party) {
    engine::SpriteInfo m;
    if (missed == pid || !engine::GetSprite(pid, &m) || !m.alive || m.area != s.area) continue;
    foe::Target t;
    t.id = pid, t.hp = m.hp, t.max_hp = std::max<int>(1, m.max_hp), t.x = m.x, t.y = m.y;
    t.feet = tbc::FeetBetween(s.x, s.y, m.x, m.y);
    t.undead = engine::CreatureGeneral(pid) == 4;
    t.seen = tbc::NudgeTargetSeen(engine::SpriteState(pid), see_inv, true_sight, true) &&
             engine::SeesPoint(id, s.x, s.y, m.x, m.y);
    if (gifts) t.has = HasOf(pid);
    n.foes.push_back(t);
  }
  for (const engine::SpriteInfo& a : engine::AllSprites()) {
    if (a.id == id || a.id == missed || !a.alive || !a.renderable || a.area != s.area) continue;
    if (std::find(party.begin(), party.end(), a.id) != party.end()) continue;
    const bool seen = tbc::NudgeTargetSeen(engine::SpriteState(a.id), see_inv, true_sight, true) &&
                      engine::SeesPoint(id, s.x, s.y, a.x, a.y);
    const bool undead = engine::CreatureGeneral(a.id) == 4;
    const double ft = tbc::FeetBetween(s.x, s.y, a.x, a.y);
    if (undead && a.ea > kEaFriendly) {
      foe::Target t;
      t.id = a.id, t.hp = a.hp, t.max_hp = std::max<int>(1, a.max_hp), t.x = a.x, t.y = a.y, t.feet = ft;
      t.undead = true, t.seen = seen;
      if (gifts) t.has = HasOf(a.id);
      n.undead.push_back(t);
    }
    if (a.ea >= kEaHostile) {
      const Person ap = PersonOf(a, false);
      foe::Target t;
      t.id = a.id, t.hp = HpSoon(a), t.max_hp = std::max<int>(1, a.max_hp), t.x = a.x, t.y = a.y, t.feet = ft;
      if (gifts) t.has = HasOf(a.id);
      t.undead = undead, t.seen = seen, t.calling = CallingOf(ap.cls);
      n.allies.push_back(t);
    }
  }
  return n;
}

// The order came to nothing: nobody counts on it any more.
void Drop(Foe* f, int item) {
  f->using_ = -1, f->heal_until = 0;
  if (const auto it = g.gifts.find(f->on); it != g.gifts.end()) it->second.erase(item);
}

// Did the item it was told to use go?
// Its own script may not break into the order (SetNoInterrupt), so an order given up on has to go, or it would stand there
// with it for good. In a turn-based fight the end of its turn clears it.
void CallOff(int32_t id, const engine::SpriteInfo& s) {
  if (tbc::FightRunning() || !tbc::IsUseItemAction(s.action)) return;
  engine::ClearAI(id);
  engine::DropPath(id);
}
void WatchUse(int32_t id, Foe* f) {
  if (f->using_ < 0) return;
  const int i = f->using_;
  engine::SpriteInfo s;
  if (!engine::GetSprite(id, &s) || !s.alive) {  // it fell with the item in its hand
    Drop(f, i);
    return;
  }
  if (Look(id).held[i] < f->before) {
    ++g.used;
    f->fails = 0, f->using_ = -1;
    f->heal_until = std::min(f->heal_until, g.now + kLanding);
    if (f->on == id) f->until[static_cast<int>(kItems[i].group)] = g.now + kActiveSeconds * 15;
    if (*kItems[i].gives) g.gifts[f->on][i] = g.now + GiftTicks(i);
    Log("enemy items: %s used its %s", Who(id).c_str(), kItems[i].res);
    Tell(id, i);
  } else if (engine::SpriteInfo to; f->on != id && (!engine::GetSprite(f->on, &to) || !to.alive)) {
    Log("enemy items: %s keeps its %s: the one it was for is dead", Who(id).c_str(), kItems[i].res);
    Drop(f, i);
    f->next_use = g.now;
    CallOff(id, s);
  } else if (g.now > f->used_at + kUseWait) {
    ++g.failed, ++f->fails;
    if (f->on != id) f->missed = f->on, f->missed_until = g.now + kMissWait;
    Drop(f, i);
    Log("enemy items: %s did not get to use its %s", Who(id).c_str(), kItems[i].res);
    CallOff(id, s);
  }
}

bool Able(int32_t id) {
  const int64_t st = engine::SpriteState(id);
  return !tbc::LosesTurn(st) && !tbc::EngineDrivesAi(st) && !tbc::IsConfused(st);
}

// Real time. Only between its own plain actions: never into a spell, an item or something its script still has to set.
void RealTimeUse(const engine::SpriteInfo& s, Foe* f, const std::vector<engine::SpriteInfo>& party) {
  if (tbc::FightRunning()) return;  // in a turn-based fight only the turn asks (TurnUse)
  if (f->attack_again && f->using_ < 0) {
    if (s.action == 0 && !s.busy) {
      engine::EvalAs(s.id, "Attack(NearestEnemyOf(Myself))");  // it was fighting: many scripts order their attack only once
      f->attack_again = false;
    } else if (tbc::IsAttackAction(s.action) || g.now > f->used_at + kUseGap) {
      f->attack_again = false;
    }
  }
  if (f->using_ >= 0 || f->fails >= 2 || g.now < f->next_use || !Able(s.id)) return;
  const bool fighting = tbc::IsAttackAction(s.action);
  if (!fighting && !tbc::IsIdleAction(s.action) && !tbc::IsWaitAction(s.action) && !tbc::IsMoveAction(s.action)) return;
  bool near = false, around = false;
  for (const engine::SpriteInfo& m : party) {
    if (!m.alive || m.area != s.area) continue;
    const double ft = tbc::FeetBetween(s.x, s.y, m.x, m.y);
    around = around || ft <= kStockFeet;
    near = near || (ft <= kBuffFeet &&
                    tbc::NudgeTargetSeen(engine::SpriteState(m.id), engine::DerivedStat(s.id, 81), engine::DerivedStat(s.id, 118), true) &&
                    engine::SeesPoint(s.id, s.x, s.y, m.x, m.y));
  }
  if (!around) return;
  const Plan plan = Select(NeedOf(s.id, s, *f, near));
  if (plan.item < 0) return;
  const int i = plan.item;
  const std::vector<uint16_t> q = engine::ActionQueue(s.id);
  if (tbc::QueueHoldsScriptState(q.data(), static_cast<int>(q.size()))) return;
  engine::ClearAI(s.id);
  engine::DropPath(s.id);
  const bool aimed = plan.target >= 0 && plan.target != s.id;
  const std::string order = std::string("UseItem(\"") + kItems[i].res + "\",Myself)";
  const bool ok = aimed ? engine::OrderAt(s.id, order, plan.target) : engine::EvalAs(s.id, order);
  engine::SetNoInterrupt(s.id);  // its script must not replace it; the engine lifts this when its queue is empty
  if (aimed)
    Log("enemy items: %s (%d of %d hp) uses its %s on %s%s", Who(s.id).c_str(), s.hp, s.max_hp, kItems[i].res,
        Who(plan.target).c_str(), ok ? "" : ": refused");
  else
    Log("enemy items: %s (%d of %d hp) uses its %s%s", Who(s.id).c_str(), s.hp, s.max_hp, kItems[i].res, ok ? "" : ": refused");
  Ordered(s.id, kItems[i].res, plan.target);
  f->attack_again = fighting;
}

bool Hands() {  // nobody is in the middle of a scene
  return engine::DialogSprite() == 0 && !engine::CutsceneMode();
}

void Tick(uint64_t) {
  uint32_t now = 0;
  bool running = false;
  if (!g.on || !engine::WorldTime(&now, &running) || !running) return;
  if (now < g.now || engine::VisibleAreaKey() != g.area) {  // another area, or a game was loaded
    g.foes.clear(), g.gifts.clear(), g.has.clear();
    g.area = engine::VisibleAreaKey();
    g.looked = 0;
  }
  g.now = now;
  bool ordered = false;  // one creature a tick: the engine compiles each order, and a street full of people took 3 to 9 ms at once
  for (auto it = g.foes.begin(); it != g.foes.end(); ++it) {
    if (!ordered && (it->second.stage == Stage::Giving || it->second.stage == Stage::Marking)) {
      engine::SpriteInfo s;
      if (engine::GetSprite(it->first, &s) && s.alive) ordered = StockStep(it->first, &it->second);
    }
    WatchUse(it->first, &it->second);
  }
  if (g.looked && now < g.looked + kLook) return;
  g.looked = now;
  if (!Hands()) return;
  std::vector<engine::SpriteInfo> party;
  for (int32_t id : engine::PartyIds())
    if (engine::SpriteInfo s; engine::GetSprite(id, &s)) party.push_back(s);
  if (party.empty()) return;
  const bool turns = tbc::FightRunning();
  for (const engine::SpriteInfo& s : engine::AllSprites()) {
    if (!s.alive || !s.renderable || s.area != party[0].area || !net::Mine(s.id)) continue;
    const bool ours = std::any_of(party.begin(), party.end(), [&](const engine::SpriteInfo& m) { return m.id == s.id; });
    if (ours || s.ea <= kEaFriendly) continue;
    const bool close = std::any_of(party.begin(), party.end(), [&](const engine::SpriteInfo& m) {
      return m.area == s.area && tbc::FeetBetween(s.x, s.y, m.x, m.y) <= kStockFeet;
    });
    if (!close) continue;
    const Person p = PersonOf(s, false);
    if (!CanCarry(p)) continue;
    Foe* f = FoeOf(s.id);
    if (turns) continue;  // in a turn-based fight each asks on its own turn
    if (f->stage == Stage::New && MayStock(p)) Begin(s.id, p, f);
    if (IsHostile(p) && f->stage != Stage::Giving && f->stage != Stage::Marking) RealTimeUse(s, f, party);
  }
}

bool Start() {
  if (g.ticking) return true;
  if (!engine::ReachAvailable() || !engine::HudAvailable() || !AddTickHandler(&Tick, "enemy items")) return false;
  return g.ticking = true;
}

void Live(std::string_view id, int v) {
  if (id == kKeyChance) g.chance = v;
  else if (id == kKeyRecover) g.recover = v;
  else {
    const bool ok = !v || Start();
    g.on = v && ok;
    g.foes.clear();
    if (!ok) LiveFailed();
  }
  Log("enemy items: %s = %d from the options panel", std::string(id).c_str(), v);
}

// PSTF_FoeItems([on[, chance[, recover]]]) (0 or 1 for on also forgets everyone, as a load does) -> on, chance, recover, people stocked, items given, of them the party can take,
// used, not used in time.
int __cdecl LuaFoeItems(engine::LuaState* L) {
  if (const double on = engine::LuaNumberArg(L, 1, -1); on >= 0) g.on = on != 0 && Start(), g.foes.clear();
  if (const double c = engine::LuaNumberArg(L, 2, -1); c >= 0) g.chance = static_cast<int>(c);
  if (const double r = engine::LuaNumberArg(L, 3, -1); r >= 0) g.recover = static_cast<int>(r);
  for (const int v : {g.on ? 1 : 0, g.chance, g.recover, g.stocked, g.given, g.lootable, g.used, g.failed}) engine::LuaPushNumber(L, v);
  return 8;
}
// PSTF_FoeStock(id) -> stage (0 new, 1 being given, 2 being marked, 3 done, 4 never), the mark (1 set, 0 not, -1 unreadable),
// may carry (1/0), "RES:slot:uses:flags ..." of what it holds from the table.
int __cdecl LuaFoeStock(engine::LuaState* L) {
  const int32_t id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  engine::SpriteInfo s;
  const bool ok = engine::GetSprite(id, &s);
  const auto it = g.foes.find(id);
  std::string t;
  if (ok)
    for (const engine::Carried& c : engine::CarriedItems(id))
      if (FindItem(c.res) >= 0)
        t += (t.empty() ? "" : " ") + c.res + ":" + std::to_string(c.slot) + ":" + std::to_string(c.uses) + ":" + std::to_string(c.flags);
  engine::LuaPushNumber(L, it == g.foes.end() ? 0 : static_cast<int>(it->second.stage));
  engine::LuaPushNumber(L, ok ? Marked(id) : -1);
  engine::LuaPushNumber(L, ok && CanCarry(PersonOf(s, false)) ? 1 : 0);
  engine::LuaPushString(L, t.c_str());
  return 4;
}

// PSTF_GroundItems() -> the ITMs in the area's ground piles, "RES RES ...": what the fallen left.
int __cdecl LuaGroundItems(engine::LuaState* L) {
  engine::LuaPushString(L, engine::GroundItems().c_str());
  return 1;
}

}  // namespace

bool StockForTurn(int32_t id) {
  if (!g.on) return false;
  engine::SpriteInfo s;
  if (!engine::GetSprite(id, &s)) return false;
  const Person p = PersonOf(s, false);
  if (!CanCarry(p) || !IsHostile(p)) return false;
  Foe* f = FoeOf(id);
  if (f->stage == Stage::New) Begin(id, p, f);
  return f->stage == Stage::Giving || f->stage == Stage::Marking;
}

Order TurnUse(int32_t id, bool foe_near) {
  if (!g.on) return {};
  engine::SpriteInfo s;
  if (!engine::GetSprite(id, &s)) return {};
  const Person p = PersonOf(s, false);
  if (!CanCarry(p) || !IsHostile(p) || !Able(id)) return {};
  Foe* f = FoeOf(id);
  if (f->fails >= 2 || f->using_ >= 0) return {};
  const Plan plan = Select(NeedOf(id, s, *f, foe_near));
  if (plan.item < 0) return {};
  return {kItems[plan.item].res, plan.target};
}

void Ordered(int32_t id, const std::string& res, int32_t target) {
  Foe* f = FoeOf(id);
  const int i = FindItem(res);
  if (i < 0) return;
  f->using_ = i, f->before = Look(id).held[i];
  f->used_at = g.now, f->next_use = g.now + kUseGap;
  f->attack_again = false;
  f->on = target >= 0 ? target : id;
  f->healing = kItems[i].use == Use::Heal ? kItems[i].amount : 0;
  f->heal_until = f->healing ? g.now + kUseWait : 0;
  if (*kItems[i].gives) g.gifts[f->on][i] = g.now + kUseWait;
  g.has.clear();  // looked at before this order
}

void InstallFoeItems(const IniMap& ini) {
  const bool on = IniBool(ini, kKeyOn, false);
  g.chance = IniInt(ini, kKeyChance, 100), g.recover = IniInt(ini, kKeyRecover, kDefaultRecover);
  dev::AddLuaFunction("PSTF_FoeItems", &LuaFoeItems);
  dev::AddLuaFunction("PSTF_FoeStock", &LuaFoeStock);
  dev::AddLuaFunction("PSTF_GroundItems", &LuaGroundItems);
  for (const char* id : {kKeyOn, kKeyChance, kKeyRecover}) RegisterLive(id, &Live);
  g.on = on && Start();
  if (g.on) Log("enemy items: on (chances x%d%%, %d%% of the leftovers can be taken)", g.chance, g.recover);
  else Log("enemy items: %s", on ? "NOT on: the engine's bytes differ" : "off in ini");
}

}  // namespace pstf::foe
