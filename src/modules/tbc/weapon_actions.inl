// SPDX-License-Identifier: GPL-2.0-or-later
// [gameplay] weapon_actions: the engine side of weapon_actions.h, part of tbc_module.cpp (its anonymous namespace).
//
// The way of an action: UseAct arms it (Stance::act), ArmedSwingStarts plays its wind-up, the engine's own attack roll comes
// through HitOutcome and SettleAct, inside the engine's Swing: there only notes and queued sounds. ActsTick then does the rest
// on the next world tick: the rolls against the others it hits, saves, wounds. Whatever happens to a creature another PC runs
// happens there (NetMsg::WeaponAct). The number of the engine's own blow is changed as it lands (WeaponDamage): halved for
// Cleave and Piercing Shot, the better of two rolls for Mighty Strike, 1d3 more for Chomp.

struct ActLanding {  // an action's attack roll, waiting for the tick
  int32_t attacker = -1, target = -1;
  WeaponAct act = WeaponAct::None;
  bool hit = false, ranged = false, landed = false;  // landed: the shot reached its target
  std::vector<int32_t> others;
  uint32_t at = 0;
};
struct ActBlow {  // the next blow of `attacker` on `target` is the action's
  int32_t attacker = -1, target = -1;
  WeaponAct act = WeaponAct::None;
  int value = 0;  // Mighty Strike: the second roll; Chomp: the extra damage
  uint32_t at = 0;
};
struct ActCheck {  // a lasting effect that waits for its save
  int32_t attacker = -1, target = -1;
  WeaponAct act = WeaponAct::None;
  int wait = 0, before = 0;
  int saved = -1;  // the save's roll (NoteActSave), -1 = none seen: immune, or the rolls are not watched
};
struct ActStats {  // PSTF_WeaponActs, since install
  int armed = 0, swings = 0, hits = 0, others = 0, other_hits = 0, blows = 0, effects = 0, saved = 0, bleeds = 0, ai = 0, rests = 0;
  int half = 0;  // hit effects shown at half size (the save held)
};
struct ActState {
  bool on = false;       // [gameplay] weapon_actions
  bool blows = false;    // the damage filter is in
  std::vector<ActLanding> landings;
  std::vector<ActBlow> pending;
  std::vector<ActCheck> checks;
  std::map<int32_t, ActUses> uses;       // whoever has used one since the last rest
  std::map<int32_t, Bleeding> bleeding;  // on the victim's PC
  ActMarks marks;                        // the icons, on every PC
  std::map<int32_t, int32_t> saved;      // party member -> the uses its savegame variable holds; missing: not read yet
  std::map<int32_t, std::pair<int, uint32_t>> writes;  // tries and tick of the last one
  int32_t read_id = -1, read_value = 0;  // PSTF_ActUses' answer
  uint32_t clock = 0;                    // world time at the last look, for a rest
  uint64_t area = 0;
  std::string shown;                     // the actions the hotbar shows
  ActStats n;
} g_act;

constexpr uint32_t kActBlowMs = 4000;   // a blow that has not come by then was not the action's
constexpr uint32_t kActShotMs = 1500;   // a shot counts as landed after this at the latest
constexpr int kActSaveTries = 3;
constexpr uint32_t kActSaveWait = 30;   // ticks until the variable is read back

// --- the weapon in hand ---------------------------------------------------------------------------------------------
const ItemAbility* AbilityInHand(int32_t id, const ItemFacts** item = nullptr) {
  std::string res;
  int ability = 0;
  if (!g.res || !engine::SelectedWeapon(id, &res, &ability)) return nullptr;
  const ItemFacts* f = g.res->Item(res);
  if (item) *item = f;
  return f && ability >= 0 && ability < static_cast<int>(f->abilities.size()) ? &f->abilities[static_cast<size_t>(ability)] : nullptr;
}
bool IsShooter(int32_t id) {
  const ItemAbility* a = AbilityInHand(id);
  return a && Shoots(a->type);
}
WeaponKind KindInHand(int32_t id) {
  WeaponSeen w;
  uint8_t cls = 0;
  ClassOf(id, &cls, &w.specific);
  if (!Contains(g.party, id) && w.specific != kSpecificNordom && w.specific != kSpecificIgnus && w.specific != kSpecificMorte)
    w.person = foe::IsPersonGeneral(engine::CreatureGeneral(id)) && foe::IsPersonRace(engine::CreatureRace(id));
  else w.person = true;
  int ability = 0;
  engine::SelectedWeapon(id, &w.res, &ability);
  const ItemFacts* f = nullptr;
  if (const ItemAbility* a = AbilityInHand(id, &f)) w.ranged = Shoots(a->type), w.damage = a->damage_type;
  if (!w.person) w.general = engine::CreatureGeneral(id), w.race = engine::CreatureRace(id), w.anim = engine::SpriteAnimId(id);
  if (f) w.type = f->type;
  return KindOf(w);
}
Blow BlowOf(int32_t id) {
  Blow b;
  const auto stat = [&](int n, int other) {
    const int32_t v = engine::DerivedStat(id, n);
    return v == INT32_MIN ? other : static_cast<int>(v);
  };
  bool ranged = false;
  if (const ItemAbility* a = AbilityInHand(id)) b.dice = a->dice, b.sides = a->sides, b.bonus = a->bonus, ranged = Shoots(a->type);
  b.bonus += stat(50, 0) + (ranged ? 0 : StrengthDamage(stat(36, 10), stat(37, 0)));  // STATS.IDS DAMAGEBONUS, STR, STREXTRA
  return b;
}
uint32_t DamageTypeInHand(int32_t id) {
  const ItemAbility* a = AbilityInHand(id);
  const int t = a ? a->damage_type : 2;
  return t == 1 ? kDamagePiercing : t == 3 ? kDamageSlashing : t == 4 ? kDamageMissile : kDamageCrushing;
}
int RollDie(int sides) { return static_cast<int>(Rand() % static_cast<uint32_t>(std::max(1, sides))) + 1; }

// --- uses, kept in the savegame -----------------------------------------------------------------------------------------
// PSTF_ActUses(id, value): the value ReadUses asked the game's variables for.
int __cdecl LuaActUses(engine::LuaState* L) {
  g_act.read_id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  g_act.read_value = static_cast<int32_t>(engine::LuaNumberArg(L, 2, 0));
  return 0;
}
bool ReadUses(int32_t id, int32_t* value) {
  const std::string var = UsesVariable(engine::ScriptName(id));
  if (var.empty()) return false;
  g_act.read_id = -1;
  const std::string err = engine::LuaDoString(
      ("PSTF_ActUses(" + std::to_string(id) + ", Infinity_GetScriptVarInt('" + var + "') or 0)").c_str());
  if (!err.empty() || g_act.read_id != id) {
    static int told = 0;
    if (told++ < 3) Log("tbc: weapon actions: %s can't be read: %s", var.c_str(), err.c_str());
    return false;
  }
  *value = g_act.read_value;
  return true;
}
ActUses& UsesOf(int32_t id) {
  if (Contains(g.party, id) && !g_act.saved.count(id)) {
    int32_t v = 0;
    ReadUses(id, &v);  // a savegame that can't be asked counts as rested: asked once, never from inside a swing (ActTurnStart)
    g_act.uses[id] = ActUses::Unpack(v), g_act.saved[id] = v;
    if (v) Log("tbc: weapon actions: %s has used %X since the last rest (savegame)", Who(id).c_str(), static_cast<unsigned>(v));
  }
  ActUses& u = g_act.uses[id];
  engine::SpriteInfo s;
  if (!Contains(g.party, id) && engine::GetSprite(id, &s)) u.max = UsesFor(KindInHand(id), s.max_hp);
  return u;
}
// Between fights: every party member's uses go into the savegame (a fight can't be saved), one order a creature.
void SaveUses(uint32_t now) {
  for (int32_t id : engine::PartyIds()) {
    const auto it = g_act.uses.find(id);
    if (it == g_act.uses.end() || !net::Mine(id)) continue;
    const int32_t v = it->second.Pack();
    const auto known = g_act.saved.find(id);
    if (known != g_act.saved.end() ? known->second == v : v == 0) continue;
    auto& [tries, at] = g_act.writes[id];
    if (tries && now - at < kActSaveWait) continue;
    int32_t have = 0;
    if (tries && ReadUses(id, &have) && have == v) {
      g_act.saved[id] = v;
      g_act.writes.erase(id);
      Log("tbc: weapon actions: %s: %X kept in the savegame", Who(id).c_str(), static_cast<unsigned>(v));
      continue;
    }
    const std::string var = UsesVariable(engine::ScriptName(id));
    if (var.empty() || tries >= kActSaveTries) {
      if (tries == kActSaveTries) ++tries, Log("tbc: weapon actions: %s: the uses can't be kept in the savegame", Who(id).c_str());
      continue;
    }
    ++tries, at = now;
    engine::EvalAs(id, "SetGlobal(\"" + var + "\",\"GLOBAL\"," + std::to_string(v) + ")");
  }
}
// On the world screen, in and out of fights: the clock says when the party has rested, and when another game was loaded.
void ActClock(uint32_t now) {
  if (!g_act.on) return;
  const std::vector<int32_t> party = engine::PartyIds();
  engine::SpriteInfo s;
  if (party.empty() || !engine::GetSprite(party[0], &s)) return;
  const uint32_t before = g_act.clock;
  const bool same = g_act.area == s.area;
  g_act.clock = now, g_act.area = s.area;
  if (before && ((!same && !g.running) || now + 60 < before || RestedBetween(before, now, true))) {
    // A rest, a journey, or a savegame: what the variables say decides. The same as before with hours gone by = a rest.
    bool other = now + 60 < before;
    for (const auto& [id, v] : g_act.saved) {
      int32_t have = 0;
      other |= ReadUses(id, &have) && have != v;
    }
    if (other) {
      Log("tbc: weapon actions: another game: the uses come from its savegame");
      g_act.uses.clear(), g_act.saved.clear(), g_act.writes.clear();
    } else if (RestedBetween(before, now, same)) {
      ++g_act.n.rests;
      Log("tbc: weapon actions: %u hours went by at once: a rest, everybody has all uses again", (now - before) / kHourTicks);
      for (auto& kv : g_act.uses) kv.second = ActUses{};
      g_act.writes.clear();
    }
  }
  if (!g.running) SaveUses(now);
}

// --- arming --------------------------------------------------------------------------------------------------------------
// What it holds ready and can still do: a weapon changed after arming takes the action away.
WeaponAct ArmedAct(int32_t id) {
  const auto it = g.stance.find(id);
  if (!g_act.on || it == g.stance.end() || it->second.act == WeaponAct::None) return WeaponAct::None;
  return HasAct(KindInHand(id), it->second.act) && UsesOf(id).Left(it->second.act) > 0 ? it->second.act : WeaponAct::None;
}
bool MayActNow(int32_t id, WeaponAct a) {
  const auto it = g.stance.find(id);
  return g_act.on && CanAct(g.econ, it == g.stance.end() ? Stance{} : it->second, a, HasAct(KindInHand(id), a), UsesOf(id).Left(a));
}
// The current creature arms a weapon action, or gives it up (button, Lua, AI). False = not allowed now.
bool UseAct(int32_t id, WeaponAct a) {
  if (!g_act.on || !MayManeuver(id)) return false;
  Stance& st = g.stance[id];
  if (!ToggleAct(g.econ, &st, a, HasAct(KindInHand(id), a), UsesOf(id).Left(a))) return false;
  const bool on = st.act == a;
  g_act.n.armed += on;
  CLog("MOVE", Name(id) + (on ? " readies " : " gives up ") + ActName(a) + " (" + std::to_string(UsesOf(id).Left(a)) + " uses left)");
  Log("tbc: %s %s %s", Who(id).c_str(), on ? "readies" : "gives up", ActName(a));
  g.bar_t0 = 0;
  return true;
}
// Any armed swing begins, Trip's and the actions' alike: its sound, and the slow wind-up (SpriteUpdate).
void ArmedSwingStarts(int32_t id) {
  Stance& st = g.stance[id];
  if (st.act != WeaponAct::None && ArmedAct(id) == WeaponAct::None) {
    CLog("MOVE", Name(id) + " no longer has the weapon for " + ActName(st.act));
    st.act = WeaponAct::None;
  }
  if (!st.Armed()) return;
  g.trip_pace.Start(id);
  const ActRule* r = RuleOf(st.act);
  QueueSound(r ? r->start : kSoundWindup);
  if (r && OnlyNamed(r->act)) SayOver(id, ActLabel(r->act, KindInHand(id)));
  CLog("MOVE", Name(id) + " " + (r ? r->id : TakedownName(st.takedown)) + " swing starts (slow wind-up)");
}

// --- whom it hits ----------------------------------------------------------------------------------------------------------
// The other foes an action aimed at `target` would strike at.
std::vector<int32_t> OthersFor(int32_t attacker, int32_t target, WeaponAct a) {
  const ActRule* r = RuleOf(a);
  engine::SpriteInfo me, t;
  if (!r || !r->others || !engine::GetSprite(attacker, &me) || !engine::GetSprite(target, &t)) return {};
  std::vector<ActFoe> foes;
  const int ps = PersonalSpace(attacker);
  const auto reach = [ps](int32_t id) { return ReachCells(kMeleeRangeField, ps, PersonalSpace(id)); };
  for (int32_t id : g.in) {
    engine::SpriteInfo o;
    if (id == attacker || id == target || !Foes(id, attacker) || !engine::GetSprite(id, &o) || !o.alive || o.area != me.area) continue;
    foes.push_back({id, o.x, o.y, reach(id)});
  }
  const ActFoe at{target, t.x, t.y, reach(target)};
  return a == WeaponAct::PiercingShot ? PierceOthers(me.x, me.y, at, foes, r->others) : CleaveOthers(me.x, me.y, at, std::move(foes), r->others);
}

// --- what happens to a creature: on its own PC -------------------------------------------------------------------------------
enum class ActMsg : uint32_t { Blow, Hurt, Lasting, Mark, Count };
// Effects of exactly that size: Lacerate's marker is an armour effect of 0, Flare's penalty a smaller one than Concussive Blow's.
int RunningEffects(int32_t id, uint16_t opcode, int param1) {
  int n = 0;
  for (const auto& e : engine::TimedEffects(id)) n += e.opcode == opcode && e.type == 4096 && e.left > 0 && e.param1 == param1;
  return n;
}
bool HasPenalty(int32_t id, uint16_t opcode) {
  for (const auto& e : engine::TimedEffects(id))
    if (e.opcode == opcode && e.type == 4096 && e.left > 0 && e.param1 < 0) return true;
  return false;
}
void TellAct(ActMsg what, int32_t target, int32_t attacker, WeaponAct a, int value, uint32_t type) {
  net::Send(NetAct{net::IdOf(target), net::IdOf(attacker), static_cast<uint32_t>(a), static_cast<uint32_t>(what), value, type}.Pack());
}
void ExpectBlow(int32_t target, int32_t attacker, WeaponAct a, int value) {
  if (!net::Mine(target)) return TellAct(ActMsg::Blow, target, attacker, a, value, 0);
  g_act.pending.push_back({attacker, target, a, value, plat::Ticks32()});
}
// Hit points off at once: the engine's own damage effect, with its resistances, pain and death. A wound (`quiet`) makes no hit sound.
bool g_quiet_wounds = true;  // PSTF_BleedSound
void Hurt(int32_t target, int32_t attacker, WeaponAct a, int amount, uint32_t type, uint32_t save, bool quiet = false) {
  if (amount <= 0) return;
  if (!net::Mine(target)) return TellAct(ActMsg::Hurt, target, attacker, a, amount, type | save);
  engine::EffectSpec e;
  e.opcode = kOpDamage, e.param1 = static_cast<uint32_t>(amount), e.param2 = type;
  e.timing = 1;  // at once, for good
  e.save_type = save;
  e.quiet = quiet && g_quiet_wounds;
  if (save) g_act.checks.push_back({attacker, target, a, 2, 0});
  const bool ok = engine::ApplyEffect(target, attacker, e);
  CLog("MOVE", Name(target) + ": " + ActName(a) + " " + std::to_string(amount) + " damage (type " + std::to_string(type >> 16) +
                   (save ? ", save negates" : "") + (e.quiet ? ", no hit sound)" : ")") + (ok ? "" : ": could not be applied"));
}
void ShowWound(int32_t id, bool open) {
  if (open) OpenWounds().insert(id);
  else OpenWounds().erase(id);
}
// An icon comes, counts down or goes (`rounds` 0), here and on the other PCs, which only show it.
void MarkAct(int32_t id, int32_t attacker, WeaponAct a, int rounds) {
  if (!g_act.marks.Set(id, a, rounds)) return;
  CLog("MOVE", Name(id) + ": " + ActName(a) + " icon, " + std::to_string(rounds) + " rounds left");
  TellAct(ActMsg::Mark, id, attacker, a, rounds, 0);
}
// Rounds left as they are now: the wound's own count, a penalty's by the engine's effect.
void RefreshMarks(int32_t id) {
  const auto it = g_act.marks.on.find(id);
  if (it == g_act.marks.on.end() || !net::Mine(id)) return;
  const std::map<WeaponAct, int> marks = it->second;
  const int round = std::max(1, static_cast<int>(g.effect_round_ticks));
  for (const auto& kv : marks) {
    const ActRule& r = *RuleOf(kv.first);
    int left = 0;
    if (r.bleed) {
      const auto b = g_act.bleeding.find(id);
      if (b != g_act.bleeding.end()) left = b->second.rounds;
    } else {
      for (const auto& e : engine::TimedEffects(id))
        if (e.opcode == r.opcode && e.type == 4096 && e.param1 == r.param1) left = std::max(left, (e.left + round - 1) / round);
    }
    MarkAct(id, -1, kv.first, std::min(left, r.rounds));
  }
}
void Wound(int32_t target, int32_t attacker, const ActRule& r) {
  g_act.bleeding[target].Wound(r.bleed, r.rounds, attacker);
  ++g_act.n.bleeds;
  ShowWound(target, true);
  const Bleeding& b = g_act.bleeding[target];
  if (b.damage == r.bleed) MarkAct(target, attacker, r.act, b.rounds);
  CLog("MOVE", Name(target) + " bleeds: " + std::to_string(r.bleed) + " hit points at the start of its next " + std::to_string(r.rounds) + " rounds");
}
// The action's lasting effect, with the engine's own save against it (its banner shows the roll). A wound is ours, not the
// engine's: an armour bonus of 0 stands for it, so the engine rolls the save the same way.
void Lasting(int32_t target, int32_t attacker, WeaponAct a) {
  const ActRule* r = RuleOf(a);
  if (!r || (!r->param1 && !r->bleed)) return;
  if (!net::Mine(target)) return TellAct(ActMsg::Lasting, target, attacker, a, 0, 0);
  if (r->bleed && !r->save) return Wound(target, attacker, *r);
  engine::EffectSpec e;
  e.opcode = r->opcode;
  e.param1 = static_cast<uint32_t>(r->param1);
  e.timing = 0;  // seconds of its own round clock
  e.duration = static_cast<uint32_t>(r->bleed ? 1 : r->rounds) * (g.effect_round_ticks / 15);
  e.save_type = r->save;
  const int before = RunningEffects(target, r->opcode, r->param1);
  ++g_act.n.effects;
  if (engine::ApplyEffect(target, attacker, e)) g_act.checks.push_back({attacker, target, a, 2, before});
  else CLog("MOVE", Name(target) + ": " + ActName(a) + " effect could not be applied");
}
void OnWeaponAct(int32_t, NetReader& r) {
  NetAct n;
  if (!n.Read(r) || !RuleOf(static_cast<WeaponAct>(n.act)) || n.what >= static_cast<uint32_t>(ActMsg::Count)) return;
  const int32_t target = net::Local(n.target), attacker = net::Local(n.attacker);
  const auto what = static_cast<ActMsg>(n.what);
  const auto act = static_cast<WeaponAct>(n.act);
  if (target == -1) return;
  const ActRule& rule = *RuleOf(act);
  if (what == ActMsg::Mark) {
    g_act.marks.Set(target, act, std::clamp(n.value, 0, 20));
    if (rule.bleed) ShowWound(target, n.value > 0);
    return;
  }
  if (!net::Mine(target)) return;
  // The blow that ended the fight here: no save any more, its picture all the same (the attacker's PC leaves it to us).
  const bool strikes = what == ActMsg::Lasting || (what == ActMsg::Hurt && act == WeaponAct::FireBlast);
  if (!g.running) {
    if (strikes && rule.save) ShowStrike(attacker, target, act);
    return;
  }
  const size_t checks_before = g_act.checks.size();
  if (what == ActMsg::Blow) ExpectBlow(target, attacker, act, n.value);
  if (what == ActMsg::Hurt) Hurt(target, attacker, act, std::clamp(n.value, 0, 500), n.type & 0xFFFF0000u, n.type & 0x1F);
  if (what == ActMsg::Lasting) Lasting(target, attacker, act);
  if (strikes && StrikeShowsNow(rule.save != 0, true, g_act.checks.size() != checks_before)) ShowStrike(attacker, target, act);
}

// engine::WeaponDamageFn: a blow is about to take its hit points.
int WeaponDamage(int32_t target, int32_t source, uint32_t /*bits*/, int amount) {
  const uint32_t ms = plat::Ticks32();
  for (ActLanding& l : g_act.landings)
    if (l.attacker == source && l.target == target) l.landed = true;
  const auto it = std::find_if(g_act.pending.begin(), g_act.pending.end(), [&](const ActBlow& b) {
    return b.attacker == source && b.target == target && ms - b.at < kActBlowMs;
  });
  if (it == g_act.pending.end()) return amount;
  const ActBlow b = *it;
  g_act.pending.erase(it);
  const int to = ActDamage(b.act, amount, b.value, b.value);
  ++g_act.n.blows;
  CLog("MOVE", Name(source) + " " + ActName(b.act) + " on " + Name(target) + ": damage " + std::to_string(amount) + " -> " + std::to_string(to));
  return to;
}

// "Cleave: Missed" over its target, in place of the plain "Miss!".
void SayActResult(int32_t attacker, int32_t target, WeaponAct a, TakedownResult res) {
  if (OnlyNamed(a)) return;
  SayOver(target, TakedownText(ActLabel(a, KindInHand(attacker)), res));
  if (res == TakedownResult::Missed) g.ct_no_miss[target] = plat::Ticks32();
}
// A save was rolled (TakeRolls).
void NoteActSave(int32_t id, bool saved) {
  for (ActCheck& c : g_act.checks)
    if (c.target == id && c.saved < 0) {
      c.saved = saved;
      return;
    }
}

// --- the attack roll, inside the engine's Swing --------------------------------------------------------------------------------
int ActToHit(int32_t attacker) {
  if (g.flurry) return kFlurryThac0;
  return g.takedown_swung ? 0 : ActThac0(ArmedAct(attacker));
}
// The first swing of the round has rolled (`hit`: after a block): what it was, for the tick.
void SettleAct(int32_t attacker, int32_t target, const engine::HitRoll& roll, bool hit) {
  Stance& st = g.stance[attacker];
  const WeaponAct a = ArmedAct(attacker);
  st.act = WeaponAct::None;
  g.takedown_swung = true;
  const ActRule* r = RuleOf(a);
  if (!r) return;
  g.trip_pace.Resolved();  // the rest of the swing plays quicker
  UsesOf(attacker).Spend(a);
  ++g_act.n.swings;
  g_act.n.hits += hit;
  if (*r->loose) QueueSound(r->loose);
  ShowBolt(attacker, target, a);
  if (a == WeaponAct::Flurry) {
    g.flurry = true;
    if (g.econ.want_swings > 0) ++g.econ.want_swings;
  }
  ActLanding l{attacker, target, a, hit, roll.ranged, false, OthersFor(attacker, target, a), plat::Ticks32()};
  TakedownResult said;
  if (ActResultNow(*r, roll.hit, roll.hit && !hit, &said) && !(hit && roll.ranged)) SayActResult(attacker, target, a, said);
  if (hit && !roll.ranged) {
    if (*r->land) QueueSound(r->land);
    if (!r->save) ShowStrike(attacker, target, a);  // with a save, ActsTick shows it once the throw is known
  }
  if (hit && (r->halves || a == WeaponAct::MightyStrike || a == WeaponAct::Chomp))
    ExpectBlow(target, attacker, a, a == WeaponAct::MightyStrike ? RollBlow(BlowOf(attacker), roll.crit, &RollDie) : a == WeaponAct::Chomp ? RollDie(kChompSides) : 0);
  CLog("MOVE", Name(attacker) + " " + r->id + (hit ? " hits " : " misses ") + Name(target) + ", " + std::to_string(l.others.size()) + " more in its way, " +
                   std::to_string(UsesOf(attacker).Left(a)) + " uses left");
  Log("tbc: %s: %s %s %s", Who(attacker).c_str(), r->id, hit ? "hits" : "misses", Who(target).c_str());
  g_act.landings.push_back(std::move(l));
  g.bar_t0 = 0;
}

// --- the tick after ------------------------------------------------------------------------------------------------------------------
void StrikeOther(const ActLanding& l, const ActRule& r, int32_t id) {
  engine::SpriteInfo o;
  if (!engine::GetSprite(id, &o) || !o.alive) return;
  bool hit = false, crit = false;
  ++g_act.n.others;
  if (!engine::ExtraHit(l.attacker, id, l.ranged, &hit, &crit)) {
    CLog("MOVE", Name(l.attacker) + " " + r.id + ": no attack roll could be made against " + Name(id));
    return;
  }
  SayActResult(l.attacker, id, l.act, hit ? TakedownResult::Success : TakedownResult::Missed);
  if (!hit) return;
  ++g_act.n.other_hits;
  if (*r.land) QueueSound(r.land);
  ShowStrike(l.attacker, id, l.act);
  const uint32_t type = DamageTypeInHand(l.attacker);
  engine::PlayArmorHitSound(id, type);
  Hurt(id, l.attacker, l.act, Halved(RollBlow(BlowOf(l.attacker), crit, &RollDie)), type, 0);
}
void ActsTick() {
  const uint32_t ms = plat::Ticks32();
  g_act.pending.erase(std::remove_if(g_act.pending.begin(), g_act.pending.end(), [&](const ActBlow& b) { return ms - b.at >= kActBlowMs; }),
                      g_act.pending.end());
  std::vector<ActLanding> wait, now;
  for (ActLanding& l : g_act.landings) (l.ranged && l.hit && !l.landed && ms - l.at < kActShotMs ? wait : now).push_back(std::move(l));
  g_act.landings = std::move(wait);
  for (const ActLanding& l : now) {
    const ActRule& r = *RuleOf(l.act);
    if (l.hit && l.ranged) {
      if (*r.land) QueueSound(r.land);
      if (!r.save) ShowStrike(l.attacker, l.target, l.act);
      if (!r.save) SayActResult(l.attacker, l.target, l.act, TakedownResult::Success);  // the shot is there
    }
    for (int32_t id : l.others) StrikeOther(l, r, id);
    if (!l.hit) continue;
    const size_t checks_before = g_act.checks.size();
    if (l.act == WeaponAct::FireBlast) Hurt(l.target, l.attacker, l.act, RollDie(kFireBlastSides), kDamageFire, r.save);
    Lasting(l.target, l.attacker, l.act);
    // A hit with a save shows its effect when the throw is known (the check below); with no check (the engine refused
    // the effect) it shows now, full size. Another PC's target: that PC rolls the save and shows it (OnWeaponAct).
    if (StrikeShowsNow(r.save != 0, net::Mine(l.target), g_act.checks.size() != checks_before)) ShowStrike(l.attacker, l.target, l.act);
  }
  for (auto it = g_act.checks.begin(); it != g_act.checks.end();) {
    if (--it->wait > 0) {
      ++it;
      continue;
    }
    const ActRule& r = *RuleOf(it->act);
    // Saved = Failed, whatever else runs on it. Fire Blast leaves no effect to look for: no roll = it is immune.
    const bool took = it->saved != 1 && (it->act == WeaponAct::FireBlast ? it->saved == 0 || !g.rolls
                                                                        : RunningEffects(it->target, r.opcode, r.param1) > it->before);
    g_act.n.saved += !took;
    g_act.n.half += !took;
    ShowStrike(it->attacker, it->target, it->act, !took);
    SayOver(it->target, TakedownText(ActLabel(it->act, KindInHand(it->attacker)), took ? TakedownResult::Success : TakedownResult::Failed));
    CLog("MOVE", Name(it->target) + (took ? " fails its save: " : " saves against ") + r.id + (took ? "" : " (hit effect half size)"));
    if (took && r.bleed) Wound(it->target, it->attacker, r);
    else if (took && r.param1) MarkAct(it->target, it->attacker, r.act, r.rounds);
    it = g_act.checks.erase(it);
  }
}
// Its turn starts, its effects have taken their round off: an open wound takes hit points.
void ActTurnStart(int32_t id) {
  if (!g_act.on) return;
  UsesOf(id);  // read from the savegame here
  RefreshMarks(id);
  const auto it = g_act.bleeding.find(id);
  if (it == g_act.bleeding.end()) return;
  const int32_t from = it->second.source;
  const int lost = it->second.TurnStart();
  if (lost > 0) Hurt(id, from, WeaponAct::Rend, lost, kDamageSlashing, 0, true);
  if (it->second.rounds <= 0) g_act.bleeding.erase(it), ShowWound(id, false);
  RefreshMarks(id);
}
void ActFightEnd() {
  // A check that never resolved or a blow not yet handled still shows its hit (a fight that ends on the hit).
  for (const ActCheck& c : g_act.checks) ShowStrike(c.attacker, c.target, c.act, c.saved == 1);
  for (const ActLanding& l : g_act.landings) {
    const ActRule* r = RuleOf(l.act);
    if (l.hit && !l.ranged && r && r->save) ShowStrike(l.attacker, l.target, l.act);
  }
  g_act.landings.clear(), g_act.pending.clear(), g_act.checks.clear(), g_act.bleeding.clear();
  OpenWounds().clear();
  // the wounds are over, a penalty runs on until its effect ends (RefreshMarks); what other PCs' creatures have is no longer told
  const auto marks = g_act.marks.on;
  for (const auto& [id, acts] : marks)
    for (const auto& kv : acts)
      if (RuleOf(kv.first)->bleed || !net::Mine(id)) g_act.marks.Set(id, kv.first, 0);
  // nobody but the party is remembered: their numbers go with them
  const std::vector<int32_t> party = engine::PartyIds();
  for (auto it = g_act.uses.begin(); it != g_act.uses.end();) it = Contains(party, it->first) ? std::next(it) : g_act.uses.erase(it);
}

// --- the AI's choice ------------------------------------------------------------------------------------------------------------------
ActView ViewAct(int32_t cur, int32_t target, WeaponAct a) {
  ActView v;
  engine::CombatStats st;
  if (engine::GetCombatStats(target, &st)) v.target_hp = std::max(1, st.hp);
  if (const int n = engine::HitNeeds(cur, target)) v.hit = HitChanceNatural(n) / 100.0;
  else if (engine::CombatStats me; engine::GetCombatStats(cur, &me)) v.hit = HitChancePercent(me.thac0, st.ac) / 100.0;
  v.blow = BlowOf(cur).Average();
  v.swings = std::max(1, g.econ.want_swings);
  v.others = static_cast<int>(OthersFor(cur, target, a).size());
  const ActRule* r = RuleOf(a);
  const int32_t save = engine::DerivedStat(target, r && r->save == kSaveSpell ? 13 : 9);  // STATS.IDS SAVEVSSPELL, SAVEVSDEATH
  if (save != INT32_MIN) v.save_fails = SaveFails(static_cast<int>(save));
  v.bleeds = HasOpenWound(target), v.weakened = HasPenalty(target, kOpThac0), v.sundered = HasPenalty(target, kOpAc);
  engine::SpriteInfo t, o;
  if (engine::GetSprite(target, &t))
    for (int32_t id : g.in)
      if (id != cur && Foes(id, target) && engine::GetSprite(id, &o) && o.alive && FeetBetween(t.x, t.y, o.x, o.y) <= kCleaveFeet) ++v.allies_on_it;
  return v;
}
// Its attack on `target` starts from an action if one is worth a use now.
bool ArmBestAct(int32_t cur, int32_t target) {
  if (!g_act.on || target == -1 || g.stance[cur].Armed() || !Foes(cur, target)) return false;
  const WeaponKind k = KindInHand(cur);
  if (k == WeaponKind::None) return false;
  const auto acts = ActsOf(k);
  const std::array<ActView, 2> v{ViewAct(cur, target, acts[0]), ViewAct(cur, target, acts[1])};
  const int keep = static_cast<int>(Rand() % 100);
  const WeaponAct a = ChooseAct(k, UsesOf(cur), v, keep);
  char b[160];
  std::snprintf(b, sizeof b, " (%s) weighs %s %.2f (%d left), %s %.2f (%d left), d100 %d: ", KindName(k), ActName(acts[0]), ActWorth(acts[0], v[0]),
                UsesOf(cur).Left(acts[0]), ActName(acts[1]), ActWorth(acts[1], v[1]), UsesOf(cur).Left(acts[1]), keep);
  CLog("AI", Name(cur) + b + ActName(a));
  if (a == WeaponAct::None || !UseAct(cur, a)) return false;
  ++g_act.n.ai;
  return true;
}

// The debuff icons of the actions' lasting effects: the action's own picture, its name, the rounds left.
void AddActIcons(int32_t id, int box, size_t max_icons, std::vector<StatusIconView>* out) {
  if (!g.res) return;
  RefreshMarks(id);
  const auto it = g_act.marks.on.find(id);
  if (it == g_act.marks.on.end()) return;
  for (const auto& [act, rounds] : it->second) {
    const ActRule& r = *RuleOf(act);
    const auto size = g.res->BamSize(r.icon);
    if (size.first <= 0 || out->size() >= max_icons) continue;
    StatusIcon s;
    s.parent = std::string("#") + r.id;
    s.debuff = true;
    s.rounds = rounds;
    s.share = static_cast<double>(rounds) / r.rounds;
    StatusIconView v = MakeIconView(s, r.icon, -1, size.first, size.second, box);
    v.label = ActLabel(act);
    out->push_back(std::move(v));
  }
}

// --- shown ----------------------------------------------------------------------------------------------------------------------------------
// The rings under whoever the armed Cleave or Piercing Shot would strike at: for the foe under the mouse, else the one it is
// already on its way to. Floor draw point (gl_world.h InstallWorldFloor).
void DrawActRings() {
  if (!g_act.on || !g.running || !PartyTurn() || g.takedown_swung) return;
  const WeaponAct a = ArmedAct(g.current);
  const ActRule* r = RuleOf(a);
  if (!r || !r->others) return;
  const float shown = engine::SceneShown(engine::WorldPassArea());
  if (shown < 0.04f) return;
  int32_t target = engine::CursorOverUi() ? -1 : engine::PickedId();
  engine::SpriteInfo me;
  if (target == -1 || !Foes(target, g.current)) {
    if (!engine::GetSprite(g.current, &me) || !IsAttackAction(me.action) || !Foes(me.target, g.current)) return;
    target = me.target;
  }
  std::vector<engine::PathMarkDraw> marks;
  spellarea::AddFootRing(&marks, target, spellarea::RingTone::Foe, shown);
  for (int32_t id : OthersFor(g.current, target, a)) spellarea::AddFootRing(&marks, id, spellarea::RingTone::Foe, shown);
  spellarea::DrawFootRings(marks, static_cast<float>(plat::Ticks32() % 3600000u) / 1000.0f);
}
// The hotbar's part of pstfMv: `acts` = what its weapon can do, in order; by name whether it can be used now; `left`, `act`.
std::string ActsLua(bool on, int32_t who) {
  if (!g_act.on || who == -1) return "";
  const auto it = g.stance.find(who);
  std::string list, use, left;
  for (WeaponAct a : ActsOf(KindInHand(who))) {
    const ActRule* r = RuleOf(a);
    if (!r) continue;
    list += std::string("'") + r->id + "',";
    left += std::string(r->id) + "=" + std::to_string(UsesOf(who).Left(a)) + ",";
    use += std::string(",") + r->id + "=" + (on && MayActNow(who, a) ? "true" : "false");
  }
  if (list != g_act.shown) g_act.shown = list, g.bar_t0 = 0;  // another weapon: the hotbar is collected again
  return ",acts={" + list + "},left={" + left + "}" + use + ",act='" + ActName(it == g.stance.end() ? WeaponAct::None : it->second.act) + "'";
}

// --- options and probes ------------------------------------------------------------------------------------------------------------------------
bool ActsPart(bool on) {
  if (on && !g_act.blows) {
    g_act.blows = engine::SetWeaponDamageFilter(&WeaponDamage);
    if (!engine::InstallQuietDamage()) Log("tbc: weapon actions: the hit sound's call differs from the manifest: wounds sound like blows");
    if (!g_act.blows) Log("tbc: weapon actions: the damage effect differs from the manifest: halved and raised damage is off");
    if (!FloorPoint() || !engine::InstallWorldFloor(&DrawActRings)) Log("tbc: weapon actions: no floor draw point: no rings under the targets");
  }
  g_act.on = on && g.maneuvers;
  if (!g_act.on)
    for (auto& kv : g.stance) kv.second.act = WeaponAct::None;
  g.bar_t0 = 0;
  return g_act.on == on;
}
// PSTF_WeaponActs([id[, reset]]) -> on, "kind act=left act=left", armed, "armed swings hits others other_hits blows effects saved
// bleeds ai rests half" (since install), bleeding rounds of `id`. reset 1: all its uses back (tests).
int __cdecl LuaWeaponActs(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, g.current));
  if (engine::LuaNumberArg(L, 2, 0) != 0) g_act.uses[id] = ActUses{};
  const WeaponKind k = KindInHand(id);
  std::string what = KindName(k);
  for (WeaponAct a : ActsOf(k))
    if (a != WeaponAct::None) what += std::string(" ") + ActName(a) + "=" + std::to_string(UsesOf(id).Left(a));
  const auto st = g.stance.find(id);
  const auto bl = g_act.bleeding.find(id);
  const ActStats& n = g_act.n;
  char b[160];
  std::snprintf(b, sizeof b, "%d %d %d %d %d %d %d %d %d %d %d %d", n.armed, n.swings, n.hits, n.others, n.other_hits, n.blows, n.effects,
                n.saved, n.bleeds, n.ai, n.rests, n.half);
  Log("lua: PSTF_WeaponActs(%s) -> on %d, %s, %s", Who(id).c_str(), g_act.on ? 1 : 0, what.c_str(), b);
  engine::LuaPushNumber(L, g_act.on ? 1 : 0);
  engine::LuaPushString(L, what.c_str());
  engine::LuaPushString(L, ActName(st == g.stance.end() ? WeaponAct::None : st->second.act));
  engine::LuaPushString(L, b);
  engine::LuaPushNumber(L, bl == g_act.bleeding.end() ? 0 : bl->second.rounds);
  return 5;
}
// PSTF_BleedSound([on[, id]]) -> on, hit sounds left out so far. on 0 = a wound sounds like a blow (the A/B); with an id that creature
// loses 1 hit point to a wound now, as at the start of its turn.
int __cdecl LuaBleedSound(engine::LuaState* L) {
  if (const double on = engine::LuaNumberArg(L, 1, -1); on >= 0) g_quiet_wounds = on != 0;
  if (const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 2, -1)); id != -1) Hurt(id, id, WeaponAct::Rend, 1, kDamageSlashing, 0, true);
  Log("lua: PSTF_BleedSound -> on %d, left out %d", g_quiet_wounds ? 1 : 0, engine::QuietHits());
  engine::LuaPushNumber(L, g_quiet_wounds ? 1 : 0);
  engine::LuaPushNumber(L, engine::QuietHits());
  return 2;
}
// PSTF_StrikeFx(act, id[, from[, saved]]) -> 1: shows that action's hit effect on a creature, struck by `from` (tests,
// screenshots); `saved` 1 = the save held (half size, fewer sparks). 0: no such action. Second value: the gore module's
// blood or the statusfx module's fire showed it. Third: the hit effect the game kept (1 = the half-size one).
int __cdecl LuaStrikeFx(engine::LuaState* L) {
  const WeaponAct a = ActNamed(engine::LuaStringArg(L, 1));
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 2, -1));
  const bool ok = a != WeaponAct::None && id != -1;
  const bool saved = engine::LuaNumberArg(L, 4, 0) != 0;
  if (ok) ShowStrike(static_cast<int32_t>(engine::LuaNumberArg(L, 3, -1)), id, a, saved);
  const bool other = ok && !g.fx.empty() && g.fx.back().elsewhere;
  const bool kept = ok && !g.fx.empty() && g.fx.back().saved;
  Log("lua: PSTF_StrikeFx(%s, %X, saved %d) -> %d, blood or fire %d, saved %d", ActName(a), static_cast<unsigned>(id), saved ? 1 : 0,
      ok ? 1 : 0, other ? 1 : 0, kept ? 1 : 0);
  engine::LuaPushNumber(L, ok ? 1 : 0);
  engine::LuaPushNumber(L, other ? 1 : 0);
  engine::LuaPushNumber(L, kept ? 1 : 0);
  return 3;
}
// PSTF_ActTargets(attacker, target, act) -> "ID ID .." the others that action would strike at.
int __cdecl LuaActTargets(engine::LuaState* L) {
  std::string out;
  for (int32_t id : OthersFor(static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1)), static_cast<int32_t>(engine::LuaNumberArg(L, 2, -1)),
                              ActNamed(engine::LuaStringArg(L, 3)))) {
    char b[16];
    std::snprintf(b, sizeof b, "%s%X", out.empty() ? "" : " ", static_cast<unsigned>(id));
    out += b;
  }
  engine::LuaPushString(L, out.c_str());
  return 1;
}
