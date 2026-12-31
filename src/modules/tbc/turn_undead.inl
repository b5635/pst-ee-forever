// SPDX-License-Identifier: GPL-2.0-or-later
// [tbc] turn_undead: the engine side of turn_undead.h, part of tbc_module.cpp (its anonymous namespace).
//
// The priest's PC rolls and says what becomes of whom; the panic and the death are given on the PC that runs the undead creature
// (NetMsg::TurnUndead), which also looks whether they took: a creature can be immune to either.

struct TurnCheck {  // a turning on its way: it took, or it did not within kTurnWait ticks
  int32_t target = -1;
  TurnFate fate = TurnFate::Stands;
  int wait = 0;
};
constexpr int kTurnWait = 15;
struct TurnState {
  bool on = true;  // [tbc] turn_undead
  int force = 0;   // the next d20 (PSTF_TurnUndead, tests), 0 = rolled
  std::vector<TurnCheck> checks;
  std::vector<int32_t> held;  // controlled now
  int tries = 0, turned = 0, destroyed = 0, immune = 0, controlled = 0;  // since install
  std::string last;
} g_tu;

int UndeadLevelOf(int32_t id) {
  return std::max(1, HoverLevel(engine::DerivedStat(id, 34), engine::DerivedStat(id, 68), engine::DerivedStat(id, 69)));  // LEVEL, LEVEL2, LEVEL3
}
bool MayTurnUndeadId(int32_t id) {
  uint8_t c, s;
  return g_tu.on && ClassOf(id, &c, &s) && MayTurnUndead(c, sound::MadeCharacter(engine::ScriptName(id).c_str()));
}
std::vector<UndeadSeen> UndeadInReach(int32_t id) {
  std::vector<UndeadSeen> out;
  engine::SpriteInfo me, o;
  if (!engine::GetSprite(id, &me)) return out;
  for (int32_t u : g.in) {
    if (engine::CreatureGeneral(u) != kTurnGeneralUndead || !Foes(u, id) || !engine::GetSprite(u, &o) || !o.alive || o.area != me.area) continue;
    const double feet = FeetBetween(me.x, me.y, o.x, o.y);
    const int64_t state = engine::SpriteState(u);
    if (feet > kTurnFeet || state < 0 || (state & (sym::kStateDead | kStatePanicBit)) || !engine::SeesPoint(id, me.x, me.y, o.x, o.y)) continue;
    out.push_back({u, UndeadLevelOf(u), feet});
  }
  return out;
}

void GiveTurn(int32_t target, int32_t priest, TurnFate fate) {
  if (fate == TurnFate::Stands) return;
  if (!net::Mine(target)) {
    net::Send(NetPair{net::IdOf(target), net::IdOf(priest), static_cast<uint32_t>(fate)}.Pack(NetMsg::TurnUndead));
    return;
  }
  engine::EffectSpec e;
  if (fate == TurnFate::Destroyed) {
    e.opcode = 13;  // death
    e.param2 = 4;   // an ordinary one
    e.timing = 1;   // at once, for good
  } else if (fate == TurnFate::Controlled) {
    e.opcode = 241;  // control, with TryToTurn's own numbers
    e.param2 = 4;
    e.timing = 0;
    e.duration = kControlSeconds;
  } else {
    e.opcode = 24;  // panic
    e.param2 = 1;   // also for whoever is immune to fear: this is no fear
    e.timing = 0;   // seconds of its own round clock
    e.duration = kTurnedRounds * (g.effect_round_ticks / 15);
  }
  if (fate == TurnFate::Turned) {  // the picture TryToTurn shows on each turned one: SHAIR, BG2:EE's (data/override/SHAIR.BAM)
    engine::EffectSpec look;
    look.opcode = 141;  // visual spell hit, param2 0
    look.timing = 1;
    if (!engine::ApplyEffect(target, priest, look)) CLog("MOVE", Name(target) + ": no picture for Turn Undead");
  }
  if (engine::ApplyEffect(target, priest, e)) g_tu.checks.push_back({target, fate, kTurnWait});
  else CLog("MOVE", Name(target) + ": Turn Undead could not be applied");
}
void OnTurnUndead(int32_t, NetReader& r) {
  NetPair p;
  if (!p.Read(r) || !g.running || p.arg < 1 || p.arg > static_cast<uint32_t>(TurnFate::Controlled)) return;
  const int32_t target = net::Local(p.a), priest = net::Local(p.b);
  if (target == -1 || priest == -1 || !net::Mine(target) || !Foes(target, priest) || engine::CreatureGeneral(target) != kTurnGeneralUndead) return;
  GiveTurn(target, priest, static_cast<TurnFate>(p.arg));
}

// The current creature turns undead. False = not allowed now, or nobody to turn.
bool DoTurnUndead(int32_t id, Stance* st) {
  const std::vector<UndeadSeen> seen = UndeadInReach(id);
  if (!ApplyTurnUndead(&g.econ, st, MayTurnUndeadId(id), static_cast<int>(seen.size()))) return false;
  engine::ClearAI(id);
  engine::DropPath(id);
  const auto dice = [](int n, int sides) {
    int sum = 0;
    while (n-- > 0) sum += static_cast<int>(Rand() % static_cast<uint32_t>(sides)) + 1;
    return sum;
  };
  const int d20 = g_tu.force ? g_tu.force : D20(), many = dice(kTurnDice, kTurnSides), more = dice(kTurnMoreDice, kTurnMoreSides);
  g_tu.force = 0;
  const int level = UndeadLevelOf(id);
  const bool evil = EvilAlignment(engine::CreatureAlignment(id));
  const std::vector<UndeadTurned> all = TurnThem(level, seen, d20, many, more, evil);
  std::string text = std::string(evil ? "evil, " : "") + "level " + std::to_string(level) + ", d20 " + std::to_string(d20) + ", up to " + std::to_string(many) + " (+" +
                     std::to_string(more) + ")";
  int took = 0;
  for (const UndeadTurned& t : all) {
    static const char* const kFates[] = {"stands", "turned", "destroyed", "controlled"};
    took += t.fate != TurnFate::Stands;
    text += "; " + Name(t.id) + " level " + std::to_string(t.level) + " needs " +
            (t.needs == kTurnNever ? "never" : t.needs == kTurnSure ? "T" : t.needs == kTurnDestroys ? "D" : t.needs < 0 ? "D*" : std::to_string(t.needs)) +
            ": " + kFates[static_cast<int>(t.fate)];
  }
  ++g_tu.tries, g_tu.last = text;
  AddFx(State::FxKind::TurnLight, id);
  QueueSound("ACT_06");  // the engine's own name for it, BG2:EE's recording (sounds/turn_undead.ogg)
  SayOver(id, TakedownText(Tx(T::move_turn), took ? TakedownResult::Success : TakedownResult::Failed));
  CLog("MOVE", Name(id) + " turns undead: " + text);
  Log("tbc: %s turns undead: %s", Who(id).c_str(), text.c_str());
  for (const UndeadTurned& t : all) GiveTurn(t.id, id, t.fate);
  return true;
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
    if (!took && !dead && --it->wait > 0) {
      ++it;
      continue;
    }
    ++(!took ? g_tu.immune : destroyed ? g_tu.destroyed : controlled ? g_tu.controlled : g_tu.turned);
    if (took && controlled) DropOrders(it->target, "controlled by Turn Undead"), g_tu.held.push_back(it->target);
    // a controlled one says "Charmed" by itself, the game's word ([tbc] conditions)
    if (!(took && controlled) && (took || !dead)) SayOver(it->target, took ? Tx(destroyed ? T::move_turn_destroyed : T::move_turn_turned) : TakedownText(Tx(T::move_turn), TakedownResult::Failed));
    CLog("MOVE", Name(it->target) + (!took ? " is not affected by Turn Undead (immune)" : destroyed ? " is destroyed by Turn Undead" : controlled ? " is controlled by Turn Undead: it fights for the priest" : " is turned: it runs"));
    it = g_tu.checks.erase(it);
  }
}

// PSTF_TurnUndead([id[, d20]]) -> may (0/1), undead in reach, "tries turned destroyed immune controlled" (since install), the last attempt.
// d20 1..20: the next attempt's roll (tests).
int __cdecl LuaTurnUndead(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, g.current));
  if (const int d = static_cast<int>(engine::LuaNumberArg(L, 2, 0)); d >= 1 && d <= 20) g_tu.force = d;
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
