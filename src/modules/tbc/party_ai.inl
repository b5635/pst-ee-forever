// SPDX-License-Identifier: GPL-2.0-or-later
// The party that plays itself, engine side (included by tbc_module.cpp): reads the fight into party_ai.h's View, asks it
// for a plan, checks the way there and gives the order. It plays by the player's rules: one action a turn, spells it has
// memorised, items in its quick slots, the same reach and attacks of opportunity. It never withdraws. docs/PARTY_AI.md.

struct PartyMind {              // the turn at hand
  int32_t id = -1;
  int wait = 0;                 // ticks before it (re)plans
  int tries = 0;
  bool ordered = false;         // an order is out
  bool over = false;            // nothing more to do: the turn ends
  std::string then;             // walks up first: the order once it stands there
  int still = 0, x = 0, y = 0;  // ticks its walk has not moved it
  ai::Kind kind = ai::Kind::Hold;
  int32_t target = -1;
  std::string res;
  std::set<std::string> failed;  // "res" or "res@id" or "attack@id": did not work this turn
};
PartyMind g_mind;
struct PartyFight {             // the fight at hand
  uint32_t fight = 0;
  std::map<int32_t, std::map<std::string, int>> cast;  // whom | what is at work | until which round (their effects name no parent)
  std::map<int32_t, double> gap;  // whose turn | how near its nearest foe was
  int idle = 0;                 // turns in a row in which no foe came nearer
  std::map<int32_t, std::pair<double, std::set<int>>> dealt;  // foe | damage to the party, the rounds it did something in
};
PartyFight g_pfight;
constexpr int kMindThinkTicks = 8;    // half a second to look at the field
constexpr int kMindFailTicks = 14;    // an order that started nothing by then did not work
constexpr int kMindTries = 5;
constexpr int kQuickSlotFirst = 15, kQuickSlotLast = 19;  // SLOTS.IDS: the five quick items

bool SmartParty(int32_t id) {
  return g.auto_party && g.smart_party && PartySlot(id) >= 0 && !g.confused && !EngineDrivesAi(engine::SpriteState(id));
}

ai::Unit UnitOf(int32_t id, const engine::SpriteInfo& me) {
  ai::Unit u;
  engine::SpriteInfo s;
  if (!engine::GetSprite(id, &s)) return u;
  u.id = id, u.x = s.x, u.y = s.y, u.alive = s.alive;
  u.ally = !Foes(id, me.id);
  engine::CombatStats st;
  if (engine::GetCombatStats(id, &st)) u.hp = st.hp, u.max_hp = std::max(1, st.max_hp), u.ac = st.ac, u.thac0 = st.thac0;
  const auto stat = [&](int n, int other) {
    const int32_t v = engine::DerivedStat(id, n);
    return v == INT32_MIN ? other : static_cast<int>(v);
  };
  const int apr = engine::NumAttacksStat(id);
  u.apr = apr >= 0 ? AprHalvesFromStat(static_cast<int16_t>(apr)) / 2.0 : 1.0;
  u.save_death = stat(9, 14), u.save_spell = stat(13, 14), u.resist_magic = stat(18, 0);
  u.resist[static_cast<int>(ai::Element::Magic)] = stat(73, 0);
  u.resist[static_cast<int>(ai::Element::Fire)] = stat(14, 0);
  u.resist[static_cast<int>(ai::Element::Cold)] = stat(15, 0);
  u.resist[static_cast<int>(ai::Element::Electric)] = stat(16, 0);
  u.resist[static_cast<int>(ai::Element::Acid)] = stat(17, 0);
  std::string weapon;
  int ability = 0;
  u.dmg = 3;
  if (g.res && engine::SelectedWeapon(id, &weapon, &ability))
    if (const ItemFacts* f = g.res->Item(weapon); f && ability < static_cast<int>(f->abilities.size())) {
      const ItemAbility& a = f->abilities[static_cast<size_t>(ability)];
      u.dmg = a.dice * (a.sides + 1) / 2.0 + a.bonus;
      u.ranged = a.type == 2;
      u.holds = a.holds;
    }
  u.holds = u.holds || gameplay::HitsParalyze(id);
  const int str = stat(36, 10), extra = stat(37, 0);
  const int from_str = str >= 19 ? str - 12 : str == 18 ? (extra >= 100 ? 6 : extra > 90 ? 5 : extra > 75 ? 4 : extra > 0 ? 3 : 2) : str >= 16 ? 1 : 0;
  u.dmg = std::max(1.0, u.dmg + (u.ranged ? 0 : from_str) + stat(50, 0));
  const int level = std::max(1, stat(34, 1));
  for (const auto& m : engine::MemorizedSpells(id)) {
    if (m.left <= 0) continue;
    const ai::Ability* a = ai::Find(m.res);
    if (a && a->role == ai::Role::Damage) u.spell_dmg = std::max(u.spell_dmg, ai::Amount(*a, level));
    else if (a && a->role == ai::Role::Disable) u.spell_dmg = std::max(u.spell_dmg, 6.0);
  }
  const int64_t state = engine::SpriteState(id);
  u.helpless = LosesTurn(state) || (state & 0x4) != 0 || (g.stance.count(id) && g.stance[id].prone);
  u.hindered = (state & 0x40000) != 0;  // blind
  u.undead = engine::CreatureGeneral(id) == 4;
  const std::string script = engine::ScriptName(id);
  u.master = !u.ally && ai::IsMaster(script);
  u.vital = u.ally && (script == "Nameless" || script == "NAMELESS" || script == "nameless");
  if (const auto it = g_pfight.dealt.find(id); it != g_pfight.dealt.end() && !it->second.second.empty())
    u.dealt = it->second.first / static_cast<double>(it->second.second.size());
  u.gap_ft = FeetBetween(me.x, me.y, s.x, s.y);
  for (const auto& e : engine::ParentEffects(id))
    if (e.parent[0] && !e.delayed) u.active.push_back(e.parent);
  for (const auto& [what, until] : g_pfight.cast[id])
    if (g.dir && static_cast<int>(g.dir->Round()) < until) u.active.push_back(what);
  return u;
}

ai::View LookAround(int32_t cur, const engine::SpriteInfo& s) {
  ai::View v;
  const int32_t see_inv = engine::DerivedStat(cur, 81), true_sight = engine::DerivedStat(cur, 118);
  const auto add = [&](int32_t id) {
    engine::SpriteInfo o;
    if (!engine::GetSprite(id, &o) || o.area != s.area) return;
    ai::Unit u = UnitOf(id, s);
    if (u.id == -1) return;
    u.seen = u.ally || NudgeTargetSeen(engine::SpriteState(id), see_inv, true_sight, g.nudge_sees);
    if (id == cur) v.me = static_cast<int>(v.units.size());
    v.units.push_back(u);
    v.needs.push_back(u.ally || !u.alive ? 0 : engine::HitNeeds(cur, id));
  };
  for (int32_t id : g.party) add(id);
  for (int32_t id : g.in)
    if (PartySlot(id) < 0) add(id);
  for (ai::Unit& u : v.units)
    if (!Contains(g.in, u.id)) u.ally = PartySlot(u.id) >= 0;  // the fallen are out of the order
  {
    // A blow of the weapon in its hand: the foes' resistance to that kind of damage (STATS.IDS 21..24).
    std::string weapon;
    int ability = 0, stat = 22;
    if (g.res && engine::SelectedWeapon(cur, &weapon, &ability))
      if (const ItemFacts* f = g.res->Item(weapon); f && ability < static_cast<int>(f->abilities.size())) {
        const int t = f->abilities[static_cast<size_t>(ability)].damage_type;
        stat = t == 1 ? 23 : t == 3 ? 21 : t == 4 ? 24 : 22;
      }
    for (ai::Unit& u : v.units)
      if (const int32_t r = engine::DerivedStat(u.id, stat); r != INT32_MIN) u.resist[static_cast<int>(ai::Element::Weapon)] = r;
  }
  v.swings = std::max(1, g.econ.want_swings);
  v.may_trip = g.maneuvers && MayTripId(cur);
  v.may_block = g.maneuvers && MayBlockId(cur);
  v.move_ft = g.econ.move_ft;
  v.idle_rounds = g_pfight.idle > static_cast<int>(g.party.size()) ? 1 : 0;
  const int mage = std::max(1, engine::WizardCasterLevel(cur));
  const int32_t lv = engine::DerivedStat(cur, 34);
  const int level = std::max<int>(1, lv == INT32_MIN ? 1 : lv);
  for (const auto& m : engine::MemorizedSpells(cur)) {
    const ai::Ability* a = ai::Find(m.res);
    if (m.left > 0 && a) v.known.push_back({a, m.res, m.res.rfind("SPWI", 0) == 0 ? mage : level, -1, m.left});
  }
  for (int slot = kQuickSlotFirst; slot <= kQuickSlotLast; ++slot) {
    const std::string res = engine::ItemAt(cur, slot);
    const ItemFacts* f = res.empty() || !g.res ? nullptr : g.res->Item(res);
    if (!f || f->abilities.empty()) continue;
    const ItemAbility& ab = f->abilities[0];
    const ai::Ability* a = ai::Find(res);
    if (!a && !ab.casts.empty()) a = ai::Find(ab.casts);
    if (a) v.known.push_back({a, res, ab.casts_level > 0 ? ab.casts_level : level, slot, 1});
  }
  return v;
}

// The number the scripts know a spell by (SPELL.IDS): its kind and its three digits.
int SpellNumber(const std::string& res) {
  if (res.size() != 7) return 0;
  const int n = std::atoi(res.c_str() + 4);
  if (res.rfind("SPPR", 0) == 0) return 1000 + n;
  if (res.rfind("SPWI", 0) == 0) return 2000 + n;
  if (res.rfind("SPIN", 0) == 0) return 3000 + n;
  return 0;
}

ai::Way WayFor(int32_t cur, const engine::SpriteInfo& s, const ai::View& v, const ai::Option& o) {
  ai::Way w;
  if (o.target < 0) return w.reached = w.now = true, w;
  const ai::Unit& t = v.units[static_cast<size_t>(o.target)];
  Want want;
  if (o.kind == ai::Kind::Use) {
    const ai::Known& k = v.known[static_cast<size_t>(o.known)];
    if (t.id == cur) return w.reached = w.now = true, w;
    engine::AimedUse u;
    u.kind = k.slot >= 0 ? engine::AimedUse::Item : engine::AimedUse::Spell;
    u.res = k.res;
    want = UseWant(cur, u, t.id, {t.x, t.y});
    if (!want.on) return w.reached = w.now = true, w;  // no range to it (on itself, unlimited)
  } else {
    want = AttackWant(cur, t.id);
    if (!want.on) return w;
  }
  const Approach a = PlanApproach(cur, s, want);
  w.reached = a.reached;
  w.now = a.reached && !TooFar(a, g.econ.move_ft);
  if (!a.pts.empty()) w.provokes = static_cast<int>(PreviewProvokes(cur, s, a.pts).size());
  return w;
}

const char* KindName(ai::Kind k) {
  static const char* const names[] = {"attacks", "trips", "blocks", "holds", "uses"};
  return names[static_cast<int>(k)];
}
std::string OptionText(const ai::View& v, const ai::Option& o, double value) {
  char b[24];
  std::snprintf(b, sizeof b, " = %.1f", value);
  return std::string(KindName(o.kind)) + (o.known >= 0 ? " " + v.known[static_cast<size_t>(o.known)].res : "") +
         (o.target >= 0 ? " " + Name(v.units[static_cast<size_t>(o.target)].id) : "") + " (" + o.why + ")" + b;
}

// Where the walk to that option ends, {-1, -1} = it can do it from here.
Pt SpotFor(int32_t cur, const engine::SpriteInfo& s, const ai::View& v, const ai::Option& o) {
  const ai::Unit& t = v.units[static_cast<size_t>(o.target)];
  const ai::Known& k = v.known[static_cast<size_t>(o.known)];
  if (t.id == cur) return {-1, -1};
  engine::AimedUse u;
  u.kind = k.slot >= 0 ? engine::AimedUse::Item : engine::AimedUse::Spell;
  u.res = k.res;
  const Want want = UseWant(cur, u, t.id, {t.x, t.y});
  if (!want.on) return {-1, -1};
  const Approach a = PlanApproach(cur, s, want);
  return a.pts.empty() ? Pt{-1, -1} : a.pts.back();
}

void MindOrder(int32_t cur, const std::string& order, int32_t target) {
  engine::ClearAI(cur);
  engine::DropPath(cur);
  const bool ok = engine::OrderAt(cur, order, target);
  engine::SetNoInterrupt(cur);
  g_sw.ordered = true;
  g.nudged = cur;
  Log("tbc: %s: party AI order %s at %s (%s)", Who(cur).c_str(), order.c_str(), Who(target).c_str(), ok ? "ok" : "failed");
}

void MindPlan(int32_t cur, const engine::SpriteInfo& s) {
  const ai::View v = LookAround(cur, s);
  const std::vector<ai::Option> all = ai::Plan(v);
  // The best by its worth before the way, then with it: a later one can win once walking there costs a blow.
  int best = -1;
  double worth = 0;
  std::string seen;
  int shown = 0, looked = 0;
  for (size_t i = 0; i < all.size(); ++i) {
    const ai::Option& o = all[i];
    if (best >= 0 && o.value <= worth) break;
    const int32_t at = o.target >= 0 ? v.units[static_cast<size_t>(o.target)].id : -1;
    const std::string what = o.known >= 0 ? v.known[static_cast<size_t>(o.known)].res : KindName(o.kind);
    if (g_mind.failed.count(what) || g_mind.failed.count(what + "@" + std::to_string(at))) continue;
    if (++looked > 24) break;
    const double val = ai::WithWay(v, o, WayFor(cur, s, v, o));
    if (shown < 5) seen += (shown++ ? "; " : "") + OptionText(v, o, val);
    if (val > worth) best = static_cast<int>(i), worth = val;
  }
  const ai::Reckoning r = ai::Reckon(v);
  char b[96];
  std::snprintf(b, sizeof b, "%.1f rounds to go, danger %.2f, takes %.1f a round", r.rounds, r.danger, r.incoming[static_cast<size_t>(v.me)]);
  CLog("AI", Name(cur) + " thinks: " + b + ". " + (seen.empty() ? "nothing to do" : seen));
  if (best < 0) {
    g_mind.over = true;
    return;
  }
  const ai::Option& o = all[static_cast<size_t>(best)];
  CLog("AI", Name(cur) + " " + OptionText(v, o, worth));
  g_mind.kind = o.kind;
  g_mind.target = o.target >= 0 ? v.units[static_cast<size_t>(o.target)].id : -1;
  g_mind.res = o.known >= 0 ? v.known[static_cast<size_t>(o.known)].res : KindName(o.kind);
  g_mind.ordered = true;
  g_mind.wait = 0;
  switch (o.kind) {
    case ai::Kind::Hold:
      g_mind.over = true;
      break;
    case ai::Kind::Block:
      if (!UseManeuver(cur, AiMove::Block)) g_mind.failed.insert(g_mind.res), g_mind.ordered = false;
      break;
    case ai::Kind::Trip:
      if (g.stance[cur].takedown != Takedown::Trip && !UseManeuver(cur, AiMove::Trip)) {
        g_mind.failed.insert(g_mind.res);
        g_mind.ordered = false;
        break;
      }
      MindOrder(cur, "Attack(NearestEnemyOf(Myself))", g_mind.target);
      break;
    case ai::Kind::Attack:
      if (g.stance[cur].takedown == Takedown::Trip) UseManeuver(cur, AiMove::Trip);  // planned anew: not armed any more
      MindOrder(cur, "Attack(NearestEnemyOf(Myself))", g_mind.target);
      break;
    case ai::Kind::Use: {
      const ai::Known& k = v.known[static_cast<size_t>(o.known)];
      const std::string arg = std::to_string(k.slot >= 0 ? k.slot : SpellNumber(k.res));
      const std::string use = (k.slot >= 0 ? "UseItemSlot(Myself," : "Spell(Myself,") + arg + ")";
      // The engine walks a cast straight at its target and stands still behind the first back in its way: the walk is an
      // order of its own, which goes round people (SmartWalk), then the cast from where it reaches.
      const Pt at = SpotFor(cur, s, v, o);
      if (at.x < 0) {
        MindOrder(cur, use, g_mind.target);
      } else {
        g_mind.then = use;
        MindOrder(cur, "MoveToPoint([" + std::to_string(at.x) + "." + std::to_string(at.y) + "])", cur);
      }
      break;
    }
  }
}

// What it used has gone off: remembered for as long as it lasts (a glow or a statue in the engine names no parent).
void MindDone(int32_t cur) {
  if (g_mind.kind != ai::Kind::Use || !g.dir) return;
  const ItemFacts* f = g.res ? g.res->Item(g_mind.res) : nullptr;
  const ai::Ability* a = ai::Find(g_mind.res);
  if (!a && f && !f->abilities.empty()) a = ai::Find(f->abilities[0].casts);
  if (!a) return;
  const int32_t lv = engine::DerivedStat(cur, 34);
  const int until = static_cast<int>(g.dir->Round() + ai::Rounds(*a, std::max<int>(1, lv == INT32_MIN ? 1 : lv)) + 0.5);
  if (a->role == ai::Role::Damage || a->role == ai::Role::Heal || a->role == ai::Role::Revive || a->role == ai::Role::Disable) return;
  std::vector<int32_t> whom{g_mind.target};
  if (a->who == ai::Who::Allies) whom = g.party;
  if (a->who == ai::Who::Foes)
    for (int32_t id : g.in)
      if (Foes(id, cur)) whom.push_back(id);
  for (int32_t id : whom) g_pfight.cast[id][a->res] = until;
}

// A blow landed: what each foe really deals in a round.
void MindSaw(int32_t victim, int damage) {
  if (g_pfight.fight != static_cast<uint32_t>(g.fights)) g_pfight = PartyFight{}, g_pfight.fight = static_cast<uint32_t>(g.fights);
  if (g.current == -1 || !g.mates.empty() || PartySlot(victim) < 0 || PartySlot(g.current) >= 0) return;
  auto& d = g_pfight.dealt[g.current];
  d.first += damage;
  if (g.dir) d.second.insert(static_cast<int>(g.dir->Round()));
}

// Its nearest foe's distance since its last turn: a fight in which nobody comes is one it has to carry to them.
void MindWatchFoes(int32_t cur, const engine::SpriteInfo& s) {
  double near = 1e9;
  engine::SpriteInfo o;
  for (int32_t id : g.in)
    if (Foes(id, cur) && engine::GetSprite(id, &o) && o.alive) near = std::min(near, FeetBetween(s.x, s.y, o.x, o.y));
  const auto it = g_pfight.gap.find(cur);
  if (it != g_pfight.gap.end()) g_pfight.idle = near < it->second - 3 || near < 6 ? 0 : g_pfight.idle + 1;
  g_pfight.gap[cur] = near;
}

// Once per tick of its turn, before the economy sees its action.
void PartyMindTick(int32_t cur, const engine::SpriteInfo& s, uint32_t dt) {
  if (g_pfight.fight != static_cast<uint32_t>(g.fights)) g_pfight = PartyFight{}, g_pfight.fight = static_cast<uint32_t>(g.fights);
  if (g_mind.id != cur || g.econ.total == 0) {
    g_mind = PartyMind{};
    g_mind.id = cur;
    MindWatchFoes(cur, s);
  }
  g.econ.nudged = true;  // it finds its own work: no "attack the nearest"
  if (g_mind.over) {
    if (!g.econ.acting && !s.has_path) g.end_requested = true;
    return;
  }
  // A cast or item that wants to walk and cannot: off with it, the action is still there. A walk with nowhere to go has no
  // path: the engine puts a SmallWait before it and tries again without end.
  const bool stands = s.x == g_mind.x && s.y == g_mind.y;
  g_mind.x = s.x, g_mind.y = s.y;
  g_mind.still = g_mind.ordered && g_mind.kind == ai::Kind::Use && stands &&
                         (s.has_path || !g_mind.then.empty() || IsWaitAction(s.action)) && !AooHolds(cur) ? g_mind.still + 1 : 0;
  if (g_mind.still > 25 && engine::SpellCasts(cur) == g.start_casts) {
    CLog("AI", Name(cur) + " does not get through with " + g_mind.res + ": thinks again");
    engine::ClearAI(cur);
    engine::DropPath(cur);
    engine::DropSearch(cur);
    g.econ.Refund();
    g.econ.nudged = true;
    g_mind.failed.insert(g_mind.res + "@" + std::to_string(g_mind.target));
    g_mind.ordered = false, g_mind.then.clear(), g_mind.still = 0;
    g_sw.ordered = true;
    return;
  }
  if (g.econ.action_used || g.econ.acting) {
    if (g_mind.ordered && !g_mind.over && !g.econ.acting && g.econ.action_used) MindDone(cur), g_mind.over = true;
    if (g_mind.over && g.stance[cur].takedown != Takedown::None && !g.takedown_swung) g.stance[cur].takedown = Takedown::None;
    return;
  }
  g_mind.wait += static_cast<int>(dt);
  g.econ.idle = 0;  // still thinking, or its order is on its way
  if (!g_mind.ordered) {
    if (g_mind.wait < kMindThinkTicks && !g_mind.tries) return;
    if (g_mind.tries++ >= kMindTries) {
      g_mind.over = true;
      return;
    }
    return MindPlan(cur, s);
  }
  const bool busy = !IsIdleAction(s.action) || s.has_path || engine::PathPending(cur) || g_sw.detour.Active(cur) || AooHolds(cur);
  if (busy) {
    g_mind.wait = 0;
    return;
  }
  if (!g_mind.then.empty() && g_mind.wait >= 2) {
    const std::string use = g_mind.then;
    g_mind.then.clear();
    g_mind.wait = 0;
    return MindOrder(cur, use, g_mind.target);
  }
  if (g_mind.wait < kMindFailTicks) return;
  CLog("AI", Name(cur) + " got nowhere with " + g_mind.res + ": thinks again");
  g_mind.failed.insert(g_mind.res + "@" + std::to_string(g_mind.target));
  g_mind.ordered = false;
}
