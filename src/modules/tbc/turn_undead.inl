// SPDX-License-Identifier: GPL-2.0-or-later
// [tbc] turn_undead: the engine side of turn_undead.h, part of tbc_module.cpp (its anonymous namespace).
//
// The priest's PC runs the engine's TryToTurn (its messages reach the PC that runs the undead creature); that PC gives a turned one
// its panic (NetMsg::TurnUndead) and looks whether the engine's effects took.

struct TurnCheck {  // a turning on its way: it took, or it did not within kTurnWait ticks
  int32_t target = -1;
  TurnFate fate = TurnFate::Stands;
  int wait = 0;
};
constexpr int kTurnWait = 15;
struct TurnState {
  bool on = true;  // [tbc] turn_undead
  int force = -1;  // the next attempt's roll for everybody, 0..3 (PSTF_TurnUndead, tests), -1 = the engine's
  std::vector<TurnCheck> checks;
  std::vector<int32_t> held;  // controlled now
  int tries = 0, turned = 0, destroyed = 0, immune = 0, controlled = 0;  // since install
  std::string last;
} g_tu;

// what TryToTurn compares: the first class level, and the priest's turning level (STATS.IDS TURNUNDEADLEVEL)
int UndeadLevelOf(int32_t id) { return engine::DerivedStat(id, 34); }
int TurnLevelOf(int32_t id) { return engine::DerivedStat(id, 55); }
bool MayTurnUndeadId(int32_t id) {
  uint8_t c, s;
  return g_tu.on && ClassOf(id, &c, &s) && MayTurnUndead(c, sound::MadeCharacter(engine::ScriptName(id).c_str()));
}
std::vector<int32_t> UndeadInReach(int32_t id) {
  std::vector<int32_t> out;
  engine::SpriteInfo me, o;
  if (!engine::GetSprite(id, &me)) return out;
  const double reach = engine::TurnReachPx(id) / kPxPerFootX;
  for (int32_t u : g.in) {
    if (engine::CreatureGeneral(u) != kTurnGeneralUndead || !Foes(u, id) || !engine::GetSprite(u, &o) || !o.alive || o.area != me.area) continue;
    const int64_t state = engine::SpriteState(u);
    if (FeetBetween(me.x, me.y, o.x, o.y) > reach || state < 0 || (state & (sym::kStateDead | kStatePanicBit)) || !engine::SeesPoint(id, me.x, me.y, o.x, o.y)) continue;
    out.push_back(u);
  }
  return out;
}

void GiveTurn(int32_t target, int32_t priest, TurnFate fate, int rounds) {
  if (fate == TurnFate::Stands) return;
  if (!net::Mine(target)) {
    net::Send(NetPair{net::IdOf(target), net::IdOf(priest), PackTurn(fate, rounds)}.Pack(NetMsg::TurnUndead));
    return;
  }
  if (fate == TurnFate::Turned) {
    engine::EffectSpec e;
    e.opcode = 24;  // panic
    e.param2 = 1;   // also for whoever is immune to fear: this is no fear
    e.timing = 0;   // seconds of its own round clock
    e.duration = static_cast<uint32_t>(rounds) * (g.effect_round_ticks / 15);
    if (!engine::ApplyEffect(target, priest, e)) CLog("MOVE", Name(target) + ": Turn Undead's panic could not be applied");
  }
  g_tu.checks.push_back({target, fate, kTurnWait});
}
void OnTurnUndead(int32_t, NetReader& r) {
  NetPair p;
  if (!p.Read(r) || !g.running) return;
  const int32_t target = net::Local(p.a), priest = net::Local(p.b);
  if (target == -1 || priest == -1 || !net::Mine(target) || engine::CreatureGeneral(target) != kTurnGeneralUndead) return;
  GiveTurn(target, priest, FateIn(p.arg), RoundsIn(p.arg));
}

// The current creature turns undead. False = not allowed now, or nobody to turn.
bool DoTurnUndead(int32_t id, Stance* st) {
  const std::vector<int32_t> seen = UndeadInReach(id);
  if (!ApplyTurnUndead(&g.econ, st, MayTurnUndeadId(id), static_cast<int>(seen.size()))) return false;
  engine::ClearAI(id);
  engine::DropPath(id);
  const int level = TurnLevelOf(id);
  const bool evil = EvilAlignment(engine::CreatureAlignment(id));
  std::string text = std::string(evil ? "evil, " : "") + "level " + std::to_string(level);
  int took = 0;
  for (int32_t u : seen) {
    static const char* const kFates[] = {"stands", "turned", "destroyed", "controlled"};
    int rand = 0;
    const int undead = UndeadLevelOf(u);
    const bool may = engine::TryToTurn(id, u, g_tu.force < 0 ? -1 : g_tu.force << 13, &rand);  // false = immune
    const TurnFate fate = may ? FateOf(level, undead, TurnRollOf(rand), evil) : TurnFate::Stands;
    took += fate != TurnFate::Stands;
    g_tu.immune += !may;
    text += "; " + Name(u) + " level " + std::to_string(undead) + " + " + std::to_string(TurnRollOf(rand)) + ": " + (may ? kFates[static_cast<int>(fate)] : "immune");
    GiveTurn(u, id, fate, level);
  }
  g_tu.force = -1;
  ++g_tu.tries, g_tu.last = text;
  AddFx(State::FxKind::TurnLight, id);
  if (took) QueueSound("ACT_06");  // as CheckModal: only when it worked. BG2:EE's recording (sounds/turn_undead.ogg)
  SayOver(id, TakedownText(Tx(T::move_turn), took ? TakedownResult::Success : TakedownResult::Failed));
  CLog("MOVE", Name(id) + " turns undead: " + text);
  Log("tbc: %s turns undead: %s", Who(id).c_str(), text.c_str());
  return true;
}

// PSTF_TurnHover(x, y, size): the hotbar button's place, told every frame it is shown. With the mouse on it, its reach and whom it may
// affect are drawn as a spell's area (tbc::TurnUndeadAim).
uint32_t g_turn_hover = 0;
int __cdecl LuaTurnHover(engine::LuaState* L) {
  const int x = static_cast<int>(engine::LuaNumberArg(L, 1, 0)), y = static_cast<int>(engine::LuaNumberArg(L, 2, 0)), size = static_cast<int>(engine::LuaNumberArg(L, 3, 0));
  int mx = 0, my = 0;
  if (engine::MouseUi(&mx, &my) && mx >= x && mx < x + size && my >= y && my < y + size) g_turn_hover = plat::Ticks32() | 1;
  return 0;
}
bool TurnHovered() {
  return g_turn_hover && static_cast<int32_t>(plat::Ticks32() - g_turn_hover) < 150 && g.running && PartyTurn() && !g.econ.action_used && OrdersOk() && MayTurnUndeadId(g.current);
}

// A controlled undead creature drops the orders from before (it still went for the priest), and once it is free again those it had
// while controlled.
void DropOrders(int32_t id, const char* why) {
  engine::ClearAI(id);
  engine::DropPath(id);
  CLog("MOVE", Name(id) + " drops its orders: " + why);
}
void TurnUndeadTick() {
  for (auto it = g_tu.held.begin(); it != g_tu.held.end();) {
    engine::SpriteInfo s;
    const bool there = engine::GetSprite(*it, &s) && s.alive;
    if (there && SideOfEa(s.ea) == 1) {
      ++it;
      continue;
    }
    if (there) DropOrders(*it, "Turn Undead's control is over");
    it = g_tu.held.erase(it);
  }
  for (auto it = g_tu.checks.begin(); it != g_tu.checks.end();) {
    const int64_t state = engine::SpriteState(it->target);
    engine::SpriteInfo s;
    const bool dead = !engine::GetSprite(it->target, &s) || !s.alive || state < 0 || (state & sym::kStateDead);
    const bool destroyed = it->fate == TurnFate::Destroyed, controlled = it->fate == TurnFate::Controlled;
    const bool took = destroyed ? dead : !dead && (controlled ? SideOfEa(s.ea) == 1 : (state & kStatePanicBit) != 0);
    if (--it->wait > (took || dead ? kTurnWait - 4 : 0)) {  // not before the engine's messages have arrived
      ++it;
      continue;
    }
    ++(!took ? g_tu.immune : destroyed ? g_tu.destroyed : controlled ? g_tu.controlled : g_tu.turned);
    if (took && controlled) DropOrders(it->target, "controlled by Turn Undead"), g_tu.held.push_back(it->target);
    else if (took && !destroyed) DropOrders(it->target, "turned: its panic moves it");  // TryToTurn's own flight, counted in its AI's ticks
    // a controlled one says "Charmed" by itself, the game's word ([tbc] conditions)
    if (!(took && controlled) && (took || !dead)) SayOver(it->target, took ? Tx(destroyed ? T::move_turn_destroyed : T::move_turn_turned) : TakedownText(Tx(T::move_turn), TakedownResult::Failed));
    CLog("MOVE", Name(it->target) + (!took ? " is not affected by Turn Undead (immune)" : destroyed ? " is destroyed by Turn Undead" : controlled ? " is controlled by Turn Undead: it fights for the priest" : " is turned: it runs"));
    it = g_tu.checks.erase(it);
  }
}

// PSTF_TurnUndead([id[, roll]]) -> may (0/1), undead in reach, "tries turned destroyed immune controlled" (since install), the last attempt.
// roll 0..3: what the next attempt's roll adds to every undead's level (tests).
int __cdecl LuaTurnUndead(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, g.current));
  if (const int d = static_cast<int>(engine::LuaNumberArg(L, 2, -1)); d >= 0 && d <= 3) g_tu.force = d;
  const bool may = MayTurnUndeadId(id);
  const int n = static_cast<int>(UndeadInReach(id).size());
  const std::string count = std::to_string(g_tu.tries) + " " + std::to_string(g_tu.turned) + " " + std::to_string(g_tu.destroyed) + " " +
                            std::to_string(g_tu.immune) + " " + std::to_string(g_tu.controlled);
  Log("lua: PSTF_TurnUndead(%s) -> may %d, %d in reach, %s; %s", Who(id).c_str(), may ? 1 : 0, n, count.c_str(), g_tu.last.c_str());
  engine::LuaPushNumber(L, may ? 1 : 0);
  engine::LuaPushNumber(L, n);
  engine::LuaPushString(L, count.c_str());
  engine::LuaPushString(L, g_tu.last.c_str());
  return 4;
}
