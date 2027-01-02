// SPDX-License-Identifier: GPL-2.0-or-later
// Turn-based fights in a multiplayer game (part of tbc_module.cpp, inside its namespace; messages: turn_sync.h).
//
// The host's Director has the order, a guest mirrors it. A creature's turn runs on the PC that runs the creature: orders,
// AI, effects and swings happen there; every other PC shows it (Turn::remote). Nothing here runs with no session.

bool Contains(const std::vector<NetId>& v, const NetId& id) { return std::find(v.begin(), v.end(), id) != v.end(); }

NetSnapshot MakeSnapshot() {
  NetSnapshot s;
  s.turn_based = !NoFights(), s.running = g.running;
  s.fight = g.fights, s.round = g.dir ? g.dir->Round() : 0;
  s.move_feet = static_cast<uint32_t>(g.move_feet), s.effect_ticks = g.effect_round_ticks;
  s.maneuvers = g.maneuvers, s.opportunity = g.opportunity, s.run = g.run;
  s.why = g.net.why;
  if (!g.running) return s;
  for (const Combatant& c : g.dir->All()) {
    if (!c.active) continue;
    NetCombatant n;
    n.id = net::IdOf(c.r.id);
    if (n.id.object == -1) continue;
    n.hostile = c.r.side == Side::Hostile, n.done = c.done_this_round, n.started = c.started, n.player = c.r.player;
    n.roll = c.roll, n.initiative = c.initiative;
    n.own_rounds = c.own_rounds, n.first_round = c.first_round, n.swarm = c.r.swarm;
    s.who.push_back(n);
  }
  for (int32_t id : g.dir->Acting())
    if (const NetId n = net::IdOf(id); n.object != -1) s.acting.push_back(n);
  return s;
}
// Host, every tick: the order when it changed, and again now and then for who joined or missed one.
void SendSnapshot() {
  const uint32_t ms = plat::Ticks32();
  std::string p = MakeSnapshot().Pack();
  if (p == g.net.sent && ms - g.net.sent_at < kSnapshotMs) return;
  if (net::Send(p)) g.net.sent = std::move(p), g.net.sent_at = ms;
}

// The host's rules count while we play in its game; our own values come back afterwards (the ini is never touched).
void TakeHostRules(const NetSnapshot& s) {
  if (!g.net.borrowed) {
    g.net.borrowed = true;
    g.net.own = {g.turn_based, g.maneuvers, g.opportunity, g.run, g.move_feet, g.effect_round_ticks};
    Log("tbc: guest: the host's rules count (turn-based %d, %u ft, %u ticks a round, maneuvers %d, opportunity %d, run %d)",
        s.turn_based, s.move_feet, s.effect_ticks, s.maneuvers, s.opportunity, s.run);
  }
  if (g.turn_based != s.turn_based) {
    g.turn_based = s.turn_based;
    ++g.mode_switches;
    Log("tbc: combat mode: %s (the host's)", s.turn_based ? "turn-based" : "real time with pause");
    if (g.net.mode_click) ModeSound(s.turn_based);
    g.net.mode_click = false;
    Say(s.turn_based ? Tx(T::tbc_mode_turn) : Tx(T::tbc_mode_real));
  }
  g.maneuvers = s.maneuvers && g.net.can_maneuver, g.opportunity = s.opportunity, g.run = s.run;
  g.move_feet = s.move_feet, g.effect_round_ticks = s.effect_ticks;
}
void DropHostRules() {
  if (!g.net.borrowed) return;
  g.net.borrowed = false;
  const auto& o = g.net.own;
  g.turn_based = o.turn_based, g.maneuvers = o.maneuvers, g.opportunity = o.opportunity, g.run = o.run;
  g.move_feet = o.move_feet, g.effect_round_ticks = o.effect_ticks;
}

void OnNetRole(NetRole now) {
  if (g.running) EndFight("the multiplayer session changed");
  if (now != NetRole::Guest) DropHostRules();
  g.net.have = false, g.net.sent.clear(), g.net.sent_at = 0;
  g.net.stance.clear(), g.net.status.clear(), g.net.status_sent.clear();
  g.aoo = Reaction{}, g.net.aoo_wait = g.net.aoo_for = false;
  g.net.aoo_asked.clear();
}

// A guest's mode button or key: every player may switch.
void OnMode(int32_t from, NetReader& r) {
  const bool on = r.U8() != 0;
  if (net::Role() != NetRole::Host || !r.Done()) return;
  g.mode_request = on ? 1 : 0, g.mode_save = false;
  g.mode_how = "guest " + std::to_string(from);
}

void OnSnapshot(int32_t, NetReader& r) {
  NetSnapshot s;
  if (net::Role() != NetRole::Guest || !s.Read(r)) return;
  g.net.have = true, g.net.snap = std::move(s);
}

// Guest, every tick instead of Scan: our Director and list of combatants follow the host's. A creature this PC does not have
// (yet) is left out until it does.
void FollowHost(uint32_t now) {
  g.party = engine::PartyIds();
  engine::SpriteInfo leader;
  if (g.party.empty() || !engine::GetSprite(g.party[0], &leader)) return;
  g.area = leader.area;
  if (!g.net.have) return;
  const NetSnapshot& s = g.net.snap;
  TakeHostRules(s);
  if (!s.running || (g.running && g.net.fight != s.fight)) {
    if (g.running) EndFight(s.why.empty() ? "the host's fight is over" : s.why.c_str());
    if (!s.running) return;
  }
  std::vector<Combatant> all;
  std::vector<int32_t> ids, acting;
  for (const NetCombatant& n : s.who) {
    const int32_t id = net::Local(n.id);
    engine::SpriteInfo o;
    if (id == -1 || !engine::GetSprite(id, &o) || o.area != g.area) continue;
    Combatant c;
    c.r = {id, n.hostile ? Side::Hostile : Side::Party, 0, 2, 0, n.swarm, n.player};
    c.roll = n.roll, c.initiative = n.initiative;
    c.own_rounds = n.own_rounds, c.first_round = n.first_round;
    c.done_this_round = n.done, c.started = n.started;
    all.push_back(c);
    ids.push_back(id);
    if (Contains(s.acting, n.id)) acting.push_back(id);
  }
  if (ids.size() != g.net.found) {
    g.net.found = ids.size();
    if (ids.size() < s.who.size())
      Log("tbc: guest: %zu of the host's %zu combatants are here", ids.size(), s.who.size());
  }
  if (all.empty() || acting.empty()) {  // another area, or not loaded yet
    if (g.running) EndFight("the host's fight is not where we are");
    return;
  }
  // the host's first in the acting list leads (Director::Acting)
  std::stable_sort(acting.begin(), acting.end(), [&](int32_t a, int32_t b) {
    return (net::IdOf(a) == s.acting[0]) > (net::IdOf(b) == s.acting[0]);
  });
  if (!g.running) {
    g.dir = std::make_unique<Director>(1u, g.round_ticks);
    g.dir->Mirror(all, s.round, acting, true);
    g.net.fight = s.fight;
    RegisterNames(ids);
    OpenFight(ids, now);
    return;
  }
  g.dir->Mirror(all, s.round, acting, true);
  for (int32_t id : g.in)
    if (!Contains(ids, id)) {
      Log("tbc: %s leaves the fight (the host's order)", Who(id).c_str());
      CLog("LEAVE", Name(id) + " left the host's order");
      g.qlen.erase(id);
    }
  std::vector<int32_t> fresh;
  for (int32_t id : ids)
    if (!Contains(g.in, id)) fresh.push_back(id);
  g.in = ids;
  if (fresh.empty()) return;
  RegisterNames(fresh);
  engine::SeedEffectGrace(fresh);  // what they bring along is no new landing (D1)
  for (int32_t id : fresh) {
    if (net::Mine(id)) engine::DropPath(id);
    CLog("JOIN", Name(id) + " hp " + HpText(id) + " (the host's order)");
  }
  ThrowInitiative(fresh, false);
}

// Its turn is over on the PC that runs it: the host's order moves on, a guest tells the host and holds the creature until it does.
void SayTurnOver(int32_t id) {
  NetEndTurn e;
  e.fight = g.net.fight, e.round = g.dir->Round(), e.id = net::IdOf(id);
  e.walked = g.econ.walked_ft >= 1.0, e.swung = g.econ.swings > 0;
  e.cast = g.cast_feedback && engine::SpellCasts(id) > g.start_casts;
  net::Send(e.Pack());
  g.handed = true, g.handed_at = plat::Ticks32();
}
void OnEndTurn(int32_t from, NetReader& r) {
  NetEndTurn e;
  if (net::Role() != NetRole::Host || !e.Read(r)) return;
  const int32_t id = net::Local(e.id);
  if (e.id.player != from || !EndTurnCounts(e, g.running, g.fights, g.dir ? g.dir->Round() : 0, id != -1 && IsActing(id))) {
    Log("tbc: End Turn from player %d for %d:%d (fight %u, round %u) does not count", from, e.id.player, e.id.object, e.fight, e.round);
    return;
  }
  CLog("END", Name(id) + " ends turn (player " + std::to_string(from) + ")");
  TurnOver(id, e.walked, e.swung, e.cast);
}

// What the creature whose turn it is has left, for the others' movement bar.
void SendBudget(int32_t id) {
  NetBudget b;
  b.id = net::IdOf(id);
  b.move_dft = static_cast<uint32_t>(std::max(0.0, g.econ.move_ft) * 10 + 0.5), b.max_dft = static_cast<uint32_t>(g.econ.max_ft * 10 + 0.5);
  b.action_used = g.econ.action_used, b.acting = g.econ.acting;
  b.want_swings = std::max(0, g.econ.want_swings), b.swings = g.econ.swings;
  const uint32_t ms = plat::Ticks32();
  if (b == g.net_budget || ms - g.net_budget_at < kBudgetMs) return;
  if (net::Send(b.Pack())) g.net_budget = b, g.net_budget_at = ms;
}
void OnBudget(int32_t, NetReader& r) {
  NetBudget b;
  if (!b.Read(r) || !g.running) return;
  const int32_t id = net::Local(b.id);
  if (id == -1 || !IsActing(id) || net::Mine(id)) return;
  const ActAs as(id);
  g.econ.move_ft = b.move_dft / 10.0, g.econ.max_ft = b.max_dft / 10.0;
  g.econ.action_used = b.action_used, g.econ.acting = b.acting;
  g.econ.want_swings = b.want_swings, g.econ.swings = b.swings;
}

// Stances, knock-downs and the unconscious: whoever changes one says so. Creatures only one PC knows about stay there.
NetStance StanceOf(int32_t id) {
  NetStance n;
  n.id = net::IdOf(id);
  const auto it = g.stance.find(id);
  if (it != g.stance.end()) {
    const Stance& s = it->second;
    n.ran = s.ran, n.withdrawn = s.withdrawn, n.prone = s.prone, n.reaction_used = s.reaction_used;
    n.takedown = static_cast<uint32_t>(s.takedown), n.blocks = static_cast<uint32_t>(std::max(0, s.block_stacks));
  }
  n.asleep = g.asleep.count(id) != 0;
  return n;
}
void SendStances() {
  std::set<int32_t> ids(g.in.begin(), g.in.end());
  for (int32_t id : g.asleep) ids.insert(id);
  for (const auto& kv : g.net.stance) ids.insert(kv.first);
  for (int32_t id : ids) {
    const NetStance n = StanceOf(id);
    if (n.id.object == -1) {
      g.net.stance.erase(id);
      continue;
    }
    const auto it = g.net.stance.find(id);
    if (it != g.net.stance.end() ? it->second.Same(n) : NetStance{}.Same(n)) continue;
    g.net.stance[id] = n;
    net::Send(n.Pack());
  }
}
void OnStance(int32_t, NetReader& r) {
  NetStance n;
  if (!n.Read(r)) return;
  const int32_t id = net::Local(n.id);
  if (id == -1) return;
  const bool lay = StanceOf(id).prone || g.asleep.count(id);
  if (g.running) {
    Stance& s = g.stance[id];
    s.ran = n.ran, s.withdrawn = n.withdrawn, s.prone = n.prone, s.reaction_used = n.reaction_used;
    s.takedown = static_cast<Takedown>(n.takedown), s.block_stacks = static_cast<int>(n.blocks);
  }
  if (n.asleep) g.asleep.insert(id);
  else g.asleep.erase(id);
  const bool lies = (g.running && n.prone) || n.asleep;
  if (lies && !lay) g.poses[id].Fall();
  else if (!lies && lay)
    if (const auto it = g.poses.find(id); it != g.poses.end()) it->second.Rise();
  g.net.stance[id] = StanceOf(id);
}

// --- attacks of opportunity and takedowns between two PCs ---
void AskReaction(int32_t reactor, int32_t mover, bool fudge) {
  NetPair p{net::IdOf(reactor), net::IdOf(mover), fudge ? 1u : 0u};
  net::Send(p.Pack(NetMsg::React));
  g.net.aoo_wait = true, g.net.aoo_at = plat::Ticks32();
}
// The mover's PC: true while the other PC's creature still swings.
bool WaitReaction() {
  if (plat::Ticks32() - g.net.aoo_at < kReactWaitMs) return true;
  Log("tbc: %s: no answer about its attack of opportunity: %s goes on", Who(g.aoo.reactor).c_str(), Who(g.aoo.mover).c_str());
  g.net.aoo_wait = false;
  g.aoo = Reaction{};
  return false;
}
void TakeReact(NetPair p) {
  const int32_t reactor = net::Local(p.a), mover = net::Local(p.b);
  if (reactor == -1 || !net::Mine(reactor)) return;
  if (g.running && g.aoo.Active()) {  // two players' creatures move at once: one swing after the other
    g.net.aoo_asked.push_back({p, plat::Ticks32()});
    CLog("AOO", Name(reactor) + " is asked for an attack of opportunity on " + Name(mover) + " while another one runs: it waits");
    return;
  }
  if (!g.running || mover == -1 || !Contains(g.in, reactor)) {
    p.arg = 0;
    net::Send(p.Pack(NetMsg::ReactDone));
    return;
  }
  StartReaction(reactor, mover, p.arg != 0);
  g.aoo_freeze = false;  // the mover waits on its own PC
  g.net.aoo_for = true;
}
void OnReact(int32_t, NetReader& r) {
  NetPair p;
  if (p.Read(r)) TakeReact(p);
}
void OnReactDone(int32_t, NetReader& r) {
  NetPair p;
  if (!p.Read(r) || !g.net.aoo_wait || net::Local(p.a) != g.aoo.reactor || net::Local(p.b) != g.aoo.mover) return;
  if (p.arg) ++g.ms.aoo_swung;
  CLog("AOO", Name(g.aoo.reactor) + (p.arg ? " swung (its player's PC); " : " could not swing (its player's PC); ") + Name(g.aoo.mover) + " walks on");
  g.net.aoo_wait = false;
  g.aoo = Reaction{};
}
// The reactor's PC: one of ours swings at a mover of another PC.
void ReactForOther(uint32_t dt) {
  if (!g.net.aoo_for && !g.aoo.Active() && !g.net.aoo_asked.empty()) {
    const auto [p, at] = g.net.aoo_asked.front();
    g.net.aoo_asked.erase(g.net.aoo_asked.begin());
    if (plat::Ticks32() - at < kReactWaitMs) TakeReact(p);  // later: the mover has walked on
  }
  if (!g.net.aoo_for) return;
  if (g.aoo.Active()) {
    const NetPair p{net::IdOf(g.aoo.reactor), net::IdOf(g.aoo.mover), 0};
    if (ReactionTick(dt)) return;
    NetPair done = p;
    done.arg = g.aoo_did_swing ? 1 : 0;
    net::Send(done.Pack(NetMsg::ReactDone));
  }
  g.net.aoo_for = false;
}
void OnTrip(int32_t, NetReader& r) {
  NetPair p;
  if (!p.Read(r) || !g.running) return;
  const int32_t target = net::Local(p.a), attacker = net::Local(p.b);
  if (target != -1 && net::Mine(target) && p.arg >= 1 && p.arg <= 2) g.trips.push_back({target, attacker, static_cast<Takedown>(p.arg), 0, 0});
}

// --- what the player sees and hears ---
void SendFx(State::FxKind kind, int32_t id, int x, int y, bool saved) {
  if (!net::Online() || g.net.showing) return;
  NetFx f;
  f.kind = static_cast<uint32_t>(kind), f.x = x, f.y = y, f.saved = saved;
  if (id != -1) f.id = net::IdOf(id);
  net::Send(f.Pack());
}
void OnFx(int32_t, NetReader& r) {
  NetFx f;
  if (!f.Read(r) || !KnownFx(f.kind)) return;
  const int32_t id = f.id.object == -1 ? -1 : net::Local(f.id);
  if (f.id.object != -1 && id == -1) return;
  g.net.showing = true;
  AddFx(static_cast<State::FxKind>(f.kind), id, f.x, f.y, f.saved);
  g.net.showing = false;
}
void SendShot(int32_t actor, int32_t target, int x, int y) {
  if (!net::Online()) return;
  NetShot m;
  m.actor = net::IdOf(actor), m.x = x, m.y = y;
  m.target = target != -1 ? net::IdOf(target) : NetId{0, -1};
  net::Send(m.Pack());
}
void OnShot(int32_t, NetReader& r) {
  NetShot m;
  if (!m.Read(r) || !g.running) return;
  const int32_t actor = net::Local(m.actor), target = m.target.object == -1 ? -1 : net::Local(m.target);
  if (actor == -1 || actor != g.focus || net::Mine(actor) || (m.target.object != -1 && target == -1)) return;
  FrameShot(actor, target, m.x, m.y, target != -1);
}
void SendSound(const std::string& res) {
  if (!net::Online()) return;
  NetWriter w(NetMsg::Sound);
  w.Str(res);
  net::Send(w.Bytes());
}
void OnSound(int32_t, NetReader& r) {
  const std::string res = r.Str();
  if (r.Done() && NetSoundName(res)) g.sounds.push_back(res);
}
void SendText(int32_t id, CtKind kind, const CtSeg& s) {
  if (!net::Online() || g.net.showing) return;
  NetText t;
  t.id = net::IdOf(id), t.kind = static_cast<uint32_t>(kind), t.color = s.color, t.value = s.value, t.weapon = s.weapon, t.text = s.text;
  net::Send(t.Pack());
}
void OnText(int32_t, NetReader& r) {
  NetText t;
  if (!t.Read(r) || t.kind > static_cast<uint32_t>(CtKind::StatusOff)) return;
  const int32_t id = net::Local(t.id);
  if (id == -1) return;
  ++g.net.texts;
  g.net.showing = true;
  if (g.ctext) CtAdd(id, static_cast<CtKind>(t.kind), {t.text, t.color, t.value, t.weapon});
  else FloatText(id, t.text);
  g.net.showing = false;
}
void SendRoll(const engine::RollEvent& e, bool quiet) {
  if (!net::Online()) return;
  NetRoll n;
  n.actor = net::IdOf(e.actor), n.target = net::IdOf(e.target);
  n.save = e.kind == engine::RollEvent::Save, n.success = e.success, n.crit = e.crit, n.sure = e.sure, n.helpless = e.helpless;
  n.quiet = quiet, n.extra = e.extra;
  n.roll = e.roll, n.total = e.total, n.needs = e.needs, n.save_type = e.save_type, n.outcome = e.outcome;
  net::Send(n.Pack());
}
void OnRoll(int32_t, NetReader& r) {
  NetRoll n;
  if (!n.Read(r) || n.save_type < 0 || n.save_type > engine::kHideRoll) return;
  engine::RollEvent e;
  e.kind = n.save ? engine::RollEvent::Save : engine::RollEvent::Attack;
  e.actor = net::Local(n.actor), e.target = net::Local(n.target);
  e.success = n.success, e.crit = n.crit, e.sure = n.sure, e.helpless = n.helpless, e.extra = n.extra;
  e.roll = n.roll, e.total = n.total, e.needs = n.needs, e.save_type = n.save_type, e.outcome = static_cast<uint8_t>(n.outcome);
  if (e.actor == -1) return;
  ++g.net.rolls;
  if (n.quiet && e.target != -1) g.ct_no_miss[e.target] = plat::Ticks32();
  ShowRoll(e, Name(e.actor) + " (another PC)");
}

// Effects live on the owner's PC only; the others show icons, conditions and names from this list.
void SendStatuses() {
  const uint32_t ms = plat::Ticks32();
  if (ms - g.net.status_at < 500) return;
  g.net.status_at = ms;
  std::set<int32_t> ids(g.in.begin(), g.in.end());
  for (int32_t id : engine::PartyIds()) ids.insert(id);
  // Everybody else with a condition, or with one the others still show (real time: a guest holds a creature of the host's).
  for (const engine::SpriteInfo& s : engine::AllSprites()) {
    if (ids.count(s.id) || !net::Mine(s.id)) continue;
    const auto was = g.net.status_sent.find(s.id);
    bool any = was != g.net.status_sent.end() && !was->second.empty();
    for (const ConditionEffect& c : ConditionEffects(s.id)) any = any || ConditionOpcode(c.opcode);
    if (any) ids.insert(s.id);
  }
  const bool again = ms - g.net.status_all_at >= kStatusAgainMs;  // who joined later has them too
  if (again) g.net.status_all_at = ms;
  for (int32_t id : ids) {
    engine::SpriteInfo o;
    if (!net::Mine(id) || !engine::GetSprite(id, &o)) continue;
    NetStatus n;
    n.id = net::IdOf(id);
    std::vector<StatusEffect> fx = StatusSources(id);
    uint32_t now = 0;
    engine::WorldTime(&now, nullptr);
    AttributeOrphans(id, &fx, now, &g.orphans);
    for (const StatusEffect& e : fx)
      if (e.timed && e.left > 0 && !e.parent.empty()) n.fx.push_back({e.parent_type, e.parent, e.parent_flags, e.left, e.delayed, e.opcode});
    for (const ConditionEffect& c : ConditionEffects(id))
      if (ConditionOpcode(c.opcode)) n.conditions.push_back({c.opcode, c.type, c.left, c.parent});
    const std::string key = n.Key(g.effect_round_ticks);
    std::string& was = g.net.status_sent[id];
    if (key == was && !(again && !key.empty())) continue;
    was = key;
    net::Send(n.Pack());
  }
}
void OnStatus(int32_t, NetReader& r) {
  NetStatus n;
  if (!n.Read(r)) return;
  const int32_t id = net::Local(n.id);
  if (id != -1 && !net::Mine(id)) g.net.status[id] = std::move(n);
}

// One world tick of a creature another PC plays: we only show it. The host does not wait for a player who is gone.
void RemoteTurnTick(int32_t cur) {
  engine::SpriteInfo s;
  if (engine::GetSprite(cur, &s)) {
    if (s.x != g.last_x || s.y != g.last_y) g.net.walkers.insert(cur);
    else g.net.walkers.erase(cur);
    g.last_x = s.x, g.last_y = s.y;
  }
  if (net::Role() != NetRole::Host) return;
  const int32_t player = net::IdOf(cur).player;
  if (net::PeerHere(player) || plat::Ticks32() - g.turn_ms < kNoPeerMs) return;
  Log("tbc: %s: player %d does not answer: its turn is passed over", Who(cur).c_str(), player);
  Say(Txf(T::tbc_silent, {WhoShown(cur)}));
  TurnOver(cur, false, false, false);
}

// The other PCs' news and ours, once per world tick (also with no fight: an unconscious creature lies on every PC).
void NetTick() {
  if (!net::Online()) return;
  if (net::Role() == NetRole::Host) SendSnapshot();
  SendStances();
  SendStatuses();
}

void InstallTbcNet() {
  net::On(NetMsg::Snapshot, &OnSnapshot);
  net::On(NetMsg::EndTurn, &OnEndTurn);
  net::On(NetMsg::Mode, &OnMode);
  net::On(NetMsg::Budget, &OnBudget);
  net::On(NetMsg::Stance, &OnStance);
  net::On(NetMsg::React, &OnReact);
  net::On(NetMsg::ReactDone, &OnReactDone);
  net::On(NetMsg::Trip, &OnTrip);
  net::On(NetMsg::WeaponAct, &OnWeaponAct);
  net::On(NetMsg::TurnUndead, &OnTurnUndead);
  net::On(NetMsg::Text, &OnText);
  net::On(NetMsg::Roll, &OnRoll);
  net::On(NetMsg::Fx, &OnFx);
  net::On(NetMsg::Sound, &OnSound);
  net::On(NetMsg::Shot, &OnShot);
  net::On(NetMsg::Status, &OnStatus);
  net::OnRole(&OnNetRole);
}

// (order: the running fight's combatants by their network names, x = had its turn, * = acting)
// PSTF_TbcNet([quiet]) -> "role fight running mine remote handed combatants texts rolls aoo_wait aoo_for borrowed" of this PC.
int __cdecl LuaTbcNet(engine::LuaState* L) {
  char b[192];
  std::snprintf(b, sizeof b, "role=%d fight=%u running=%d cur=%d:%d mine=%d remote=%d handed=%d in=%zu texts=%d rolls=%d wait=%d for=%d host_rules=%d",
                static_cast<int>(net::Role()), net::Role() == NetRole::Guest ? g.net.fight : g.fights, g.running ? 1 : 0,
                net::IdOf(g.current).player, net::IdOf(g.current).object, g.current != -1 && net::Mine(g.current) ? 1 : 0, g.remote ? 1 : 0,
                g.handed ? 1 : 0, g.in.size(), g.net.texts, g.net.rolls, g.net.aoo_wait ? 1 : 0, g.net.aoo_for ? 1 : 0, g.net.borrowed ? 1 : 0);
  std::string t = b;
  t += " round=" + std::to_string(g.dir ? g.dir->Round() : 0) + " order=";
  auto name = [](int32_t id) { return std::to_string(net::IdOf(id).player) + ":" + std::to_string(net::IdOf(id).object); };
  if (g.running)
    for (const Combatant& c : g.dir->All())
      if (c.active) t += name(c.r.id) + (c.done_this_round ? "x" : IsActing(c.r.id) ? "*" : "") + ",";
  if (!engine::LuaNumberArg(L, 1, 0)) Log("lua: PSTF_TbcNet -> %s", t.c_str());
  engine::LuaPushString(L, t.c_str());
  return 1;
}
