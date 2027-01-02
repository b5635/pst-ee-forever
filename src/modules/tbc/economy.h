// SPDX-License-Identifier: GPL-2.0-or-later
// Turn-based combat: the BG3-style action economy of one creature turn (pure, unit-tested).
//
// A turn has a movement budget in feet (default 31) and ONE action: an attack round, a cast, an item
// use, a talk... anything that is not walking. The engine still runs the action with its own rules
// (APR, weapon speed, casting time, to-hit, damage): we only gate *what* may start and *when* it stops.
//
// Fed once per frame with what the engine shows for the active creature:
//   moved_ft  feet walked since the last frame (position delta on the isometric metric, below)
//   has_path  the engine has a walk path for it (CGameSprite +0x4470)
//   action    its current action id (PST:EE ACTION.IDS; 0 = none)
// Rules:
//   - walking spends movement; when movement is gone the walk is stopped (path dropped) and no new
//     walk may run. A path that still needs movement it does not have is cancelled ("can't reach").
//   - a non-move action that runs while the creature is not walking IS the action of the turn. It
//     ends when the engine finishes it, or after one round of ticks (an attack action repeats rounds
//     forever otherwise; a cast is left to finish, kCastCapRounds at most). Any later non-move action
//     is cancelled ("no action left").
//   - party turns end when the action is used and movement is gone (or on End Turn); AI turns also end
//     once they idle, or at a hard cap.
#pragma once
#include <cmath>
#include <cstdint>

namespace pstf::tbc {

// PST:EE ACTION.IDS (IESDP psteeactions): walking and waiting actions do not use the action.
inline bool IsMoveAction(uint16_t id) {
  switch (id) {
    case 22:   // MoveToObject
    case 23:   // MoveToPoint
    case 29:   // RunAwayFrom
    case 37:   // FollowPath
    case 85:   // RandomWalk
    case 89:   // Follow
    case 90:   // MoveToPointNoRecticle
    case 107:  // MoveToOffset
    case 180:  // MoveToObjectFollow
    case 184:  // RunAwayFromNoInterrupt
    case 207:  // MoveToPointNoInterrupt
    case 208:  // MoveToObjectNoInterrupt
    case 215:  // FollowObjectFormation
    case 297:  // MoveToSavedLocation
    case 386:  // MoveToObjectOffset
    case 108:  // EscapeArea
    case 200:  // RandomWalkContinuous
    case 329:  // TriggerWalkTo
    case 355:  // RunAwayFromNoLeaveArea
    case 397:  // RunToObjectFollow
    case 410:  // RandomWalkTime
    case 411:  // RandomWalkContinuousTime
    case 447:  // TimedMoveToPoint
    case 449:  // ReturnToSavedPlace
    case 395:  // RunToPoint (G12: a walk at run speed; RunningAttack 400 is an attack, IsTurnAction)
    case 396:  // RunToObject
    case 460:  // RunToSavedPlace
      return true;
    default:
      return false;
  }
}
// Script bookkeeping that costs no action (PST:EE ACTION.IDS): NoAction, Help, SetGlobal, Turn,
// Continue, StartTimer, Wait, Face, SmallWait, SetInterrupt, RandomTurn, the DisplayString family,
// WaitRandom.
inline bool IsFreeScriptAction(uint16_t id);
inline bool IsInstantFree(uint16_t id);
inline bool IsIdleAction(uint16_t id) {
  switch (id) {
    case 0: case 17: case 30: case 33: case 36: case 61: case 63: case 83: case 84: case 86: case 130:
    case 151: case 262: case 269: case 292: case 311: case 342: case 346: case 368: case 415:
      return true;
    default:
      return IsFreeScriptAction(id);
  }
}

// Script bookkeeping and cosmetics the engine does at once (instant, no time in real time either): CreateCreature,
// Enemy, ChangeAIScript, IncrementGlobal, DestroySelf, SetGlobalTimer, Polymorph, ChangeEnemyAlly, StartRandomTimer,
// ChangeTeam, BitSet, BitClear, ForceAIScript; GiveItem, PlaySound, CreateItem, DropInventory, ChangeSpecifics,
// ChangeAnimation, FaceObject, PlaySong, StickySinisterPoof, FloatMessage, SetDoorLocked, ChangeColor, SetAnimState,
// PlaySequence. None is the turn's action ("Spell; Wait; IncrementGlobal" steps, Soego's poof-and-recolour before he
// attacks, Shilandra's patrol), and one still waiting at a turn end runs at the creature's next turn.
inline bool IsFreeScriptAction(uint16_t id) {
  switch (id) {
    case 7: case 10: case 15: case 26: case 60: case 82: case 109: case 111: case 115: case 119: case 146: case 153:
    case 157: case 194: case 229: case 317: case 369: case 392: case 404: case 405: case 418: case 425: case 433:
    case 439: case 440: case 453: case 454:
      return true;
    default:
      return IsInstantFree(id);
  }
}
inline bool IsInstantFree(uint16_t id) {
  switch (id) {
    // G12 (docs/TBC_COVERAGE_PLAN.md, S122; [tbc] instant_free): the rest of the INSTANT.IDS actions the game's
    // scripts and dialogues use.
    // Instant in real time too, so "X; Attack(Player1)" attacks in the same AI update: X is never the turn's action.
    // Rewards and party bookkeeping: AddexperienceParty, GiveItemCreate, TakePartyGold, TransformPartyItem,
    // GiveExperience, PermanentStatChange, DestroyPartyItem, GivePartyGold, TakePartyItemNum, GiveGoldForce,
    // IncrementExtraProficiency, IncrementProficiency, DestroyPartyGold, DestroyItemObject, TakePartyItem, AddGlobals,
    // SetGlobalTimerRandom, ChangeAlignment, SetNamelessClass, SetNamelessDisguise, AddJournalEntry, EraseJournalEntry.
    case 164: case 140: case 117: case 432: case 462: case 430: case 431: case 118: case 204: case 171: case 442:
    case 441: case 458: case 455: case 116: case 255: case 377: case 159: case 419: case 417: case 173: case 263:
    // Text, sound, screen and cursor: FloatRebus, FadeToColor, FadeFromColor, SetPortalCursor, PlaySoundNotRanged,
    // MoveViewPoint, MoveViewObject, KillFloatMessage, FloatMessageRnd, FloatMessageFixed, VerbalConstant, the four
    // dither toggles, ExploreMapChunk, Explore, UndoExplore, CreateVisualEffect.
    // DisplayStringPointLog (mods' scripts).
    case 408:
    case 437: case 202: case 203: case 393: case 457: case 49: case 50: case 429: case 427: case 426: case 132:
    case 423: case 421: case 422: case 420: case 435: case 65: case 64: case 272:
    // Objects and scripts: SetCorpseEnabled, SetNumTimesTalkedTo, SinisterPoof, SendTrigger, Deactivate, Activate,
    // MoraleDec, MoraleInc, MoraleSet, CreateCreatureAtFeet, CreateCreatureImpassable, OpenDoor, CloseDoor, ChangeDialog,
    // SetDialog, GenerateModronMaze, ClearActions, ClearAllActions, TriggerActivation, ForceFacing, SavePlace,
    // SetSequence, StaticStart, StaticStop, DetectSecretDoor, Shout, FixEngineRoom.
    case 461: case 166: case 444: case 62: case 125: case 126: case 104: case 103: case 102: case 445: case 228:
    case 143: case 144: case 438: case 138: case 414: case 133: case 123: case 177: case 443: case 448: case 345:
    case 213: case 214: case 201: case 106: case 456:
    // StorePartyLocations, RestorePartyLocations (a mod's ambush scripts: instant).
    case 236: case 237:
    // Plot effects the engine applies at once (no swing, no cast: a script's Kill(Myself), a dialogue's Damage):
    // Kill, Damage, ApplySpell, FullHeal, FullHealEx; and the ones that leave the world (the fight hands back):
    // StartStore, StartCutSceneMode, EndCutSceneMode, StartCutScene, CutSceneId, TeleportParty, JoinParty,
    // LeaveParty, GeneratePartyMember, StartMovie, QuitGame, SaveGame.
    case 131: case 424: case 160: case 450: case 451: case 150: case 121: case 122: case 120: case 127: case 407:
    case 19: case 21: case 416: case 167: case 434: case 190:
    // Non-instant cosmetics and cutscene plumbing (no attack, no cast; a few ticks of animation or camera at most):
    // Recoil, StaticSequence, PlaySequenceTimed, SetRenderable, WaitSync, PlaySoundThroughVoice, SetZoomViewport,
    // StoreZoomLevel, RestoreZoomLevel, ShowFirstTimeHelp, SetNoOneOnTrigger, StartCutScenePST, JumpToPoint,
    // ApplyDamage.
    case 39: case 340: case 436: case 467: case 469: case 471: case 463: case 464: case 465: case 468: case 452:
    case 459: case 48: case 298:
    // Equipment (S131): EquipItem, XEquipItem, DestroyItem. No game script uses them, but tests and mods do; the
    // player's own equip (the inventory screen) is no action at all, in real time and in a turn, so a scripted one
    // must not be the turn's action either.
    case 11: case 385: case 169:
      return true;
    default:
      return false;
  }
}
// Everything G12 reclassified (the instant/cosmetic ones above, the runs, RandomFace). [tbc] instant_free=0 = the
// classes before G12: each of these is the turn's action.
inline bool IsG12Action(uint16_t id) { return IsInstantFree(id) || id == 395 || id == 396 || id == 460 || id == 415; }
// Timed cosmetics (S123): free, but they play for a while (Recoil, StaticSequence, PlaySequenceTimed, SetRenderable,
// WaitSync, PlaySoundThroughVoice, the zoom ones, ShowFirstTimeHelp, SetNoOneOnTrigger, StartCutScenePST). While one
// plays an AI is not idle: in real time the action queued behind it (Recoil; Attack) follows, so the turn must not end
// on the idle rule. At most Economy::kCosmeticTicks of it (PlaySequenceTimed(75,10) = 10 s would hold the turn).
inline bool IsTimedCosmetic(uint16_t id) {
  switch (id) {
    case 39: case 340: case 436: case 467: case 469: case 471: case 463: case 464: case 465: case 468: case 452: case 459:
      return true;
    default:
      return false;
  }
}

// Ambient idling from a creature's script (GemRB fork CombatDirector::WaitSeconds, same idea): Wait,
// SmallWait, WaitRandom, RandomWalk, RandomTurn. In an AI's turn it never spends time: before the
// creature has done anything it is replaced by an attack (the nudge), after that it ends the turn.
// Casts the engine queues itself when an item or effect fires a spell (op146 "cast spell": the
// Whispering Flask makes its user ForceSpell Aid SPPR201): ForceSpell, ForceSpellPoint,
// ReallyForceSpell, ReallyForceSpellPoint.
inline bool IsForcedCast(uint16_t id) { return id == 113 || id == 114 || id == 181 || id == 337; }

// Spell casts (PST:EE ACTION.IDS): Spell, SpellPoint, ForceSpell(Point), ReallyForceSpell(Point), SpellNoDec,
// SpellPointNoDec, ReallyForceSpellDead, ForceSpellRange, ForceSpellPointRange, ForceSpellRESNoFeedback. The
// engine ends them itself once the spell went off; a long casting time (Rune of Torment, speed 9) outlasts a round.
inline bool IsCastAction(uint16_t id) {
  switch (id) {
    case 31: case 95: case 113: case 114: case 181: case 191: case 192: case 240: case 318: case 319: case 337:
    case 466:
      return true;
    default:
      return false;
  }
}

// Aimed at a spot, not at a creature: SpellPoint, UseItemPoint, ForceSpellPoint, SpellPointNoDec, ForceSpellPointRange,
// ReallyForceSpellPoint.
inline bool IsPointAction(uint16_t id) {
  return id == 95 || id == 97 || id == 114 || id == 192 || id == 319 || id == 337;
}

inline bool IsWaitAction(uint16_t id) {
  switch (id) {
    case 63: case 83: case 368: case 85: case 130: case 200: case 410: case 411:  // waits, random walks/turns
    case 415:  // RandomFace (G12: ambient idling like RandomTurn)
      return true;
    default:
      return false;
  }
}

// Attack 3, GroupAttack 94, AttackNoSound 98, AttackOneRound 105, AttackReevaluate 134, RunningAttack 400,
// RunningAttackNoSound 401.
inline bool IsAttackAction(uint16_t id) {
  return id == 3 || id == 94 || id == 98 || id == 105 || id == 134 || id == 400 || id == 401;
}

// The actions that ARE the turn's one action (G12, decided one by one): Attack, Dialogue, UseItem, ProtectObject,
// StartDialog, ForceAttack (one real swing), AttackReevaluate (Attack that looks for a new target after a while), RunningAttack (runs up, then the attack round: the run is movement).
inline bool IsTurnAction(uint16_t id) {
  switch (id) {
    case 3: case 8: case 34: case 87: case 134: case 137: case 197: case 400: case 413:
      return true;
    default:
      return false;
  }
}

// The class of an action, as tools/tbc_coverage.py reads it (tests/unit/economy_table.h holds every action the game
// uses with its class: an Undecided one fails test_economy_table).
enum class ActClass : uint8_t { Undecided, Move, Idle, Free, Cast, Wait, Forced, Turn };
inline ActClass ClassOf(uint16_t id) {
  if (IsForcedCast(id)) return ActClass::Forced;
  if (IsMoveAction(id)) return ActClass::Move;
  if (IsIdleAction(id) && !IsFreeScriptAction(id)) return ActClass::Idle;
  if (IsFreeScriptAction(id)) return ActClass::Free;
  if (IsCastAction(id)) return ActClass::Cast;
  if (IsWaitAction(id)) return ActClass::Wait;
  if (IsTurnAction(id)) return ActClass::Turn;
  return ActClass::Undecided;
}

// Script sequences across turns (docs/SCENARIO_TEST_PLAN.md, audit finding 1). `q` = current action then the queued
// ones (engine::ActionQueue). An AI creature's turn end keeps what is queued behind the running action for its next
// turn (held creatures run no AI, so nothing of it runs in between): "Spell; Wait(1); IncrementGlobal" goes on with
// the IncrementGlobal. Party members and a creature running our nudge order are cleared as before.
inline bool KeepQueueAtTurnEnd(bool party, bool nudged, const uint16_t* q, int n) {
  if (party || nudged || n < 2) return false;
  for (int i = 1; i < n; ++i)
    if (q[i] != 0) return true;
  return false;
}
// The running action at an AI's turn end is script bookkeeping that has not run (the engine does it at once on its
// next AI update): it stays, with the queue (combat_log.h IsStateAction, instant per IsIdleAction).
inline bool KeepCurrentAtTurnEnd(uint16_t current) {
  return current == 30 || current == 61 || IsFreeScriptAction(current);  // + SetGlobal, StartTimer
}
// A Wait before the creature's first action this turn, with a real action queued behind it: the Wait is skipped
// (time passes in the others' turns) instead of the nudge replacing the whole sequence with an attack.
inline bool SkipLeadWait(const uint16_t* q, int n) {
  if (n < 2 || !IsWaitAction(q[0])) return false;
  for (int i = 1; i < n; ++i)
    if (q[i] != 0 && !IsWaitAction(q[i]) && !IsIdleAction(q[i]))
      return !IsMoveAction(q[i]);  // a patrol route (Wait; MoveToPoint ...): nudged
  // only chatter behind it (Giltspur: WaitRandom; FloatMessage; PlaySequence; Continue): an ambient routine, nudged
  return false;
}

// "Go back to your post": ReturnToSavedPlace, RunToSavedPlace. Scripts choose it in any pass in which they see nobody, and in
// real time the next pass has them fighting again; in a turn the whole walk would be made, out of reaches and back again.
constexpr bool IsGoHomeAction(uint16_t id) { return id == 449 || id == 460; }
enum class GoHome : uint8_t { Let, Drop, Attack };  // it walks there | it stays | it stays and gets the attack order
// Only an AI's own choice, and only while it sees a foe. Before it has done anything the order is only dropped: its script
// gets its pass (a spell), and the nudge comes after that.
constexpr GoHome GoHomeInFight(bool party, bool engine_driven, bool sees_foe, bool did_something, bool action_used, bool nudged) {
  if (party || engine_driven || !sees_foe) return GoHome::Let;
  return did_something && !action_used && !nudged ? GoHome::Attack : GoHome::Drop;
}
// A walk up to a foe with an attack right behind it in the script's answer ("MoveToObject; Attack") is that attack's walk, and
// so is one with nothing behind it (scripts that pick the attack on their next pass). `q` = the current action, then the rest.
inline bool WalksToAttack(const uint16_t* q, int n) {
  for (int i = 1; i < n; ++i)
    if (q[i] != 0) return IsAttackAction(q[i]);
  return true;
}

// Script state a plot reads: SetGlobal, StartTimer, IncrementGlobal, SetGlobalTimer, RealSetGlobalTimer, AddGlobals.
inline bool IsStateScriptAction(uint16_t id) {
  return id == 30 || id == 61 || id == 109 || id == 115 || id == 268 || id == 255;
}
// The nudge (an attack ordered for an AI that only waits) clears its queue: not while a step's bookkeeping still
// waits behind its Wait (apprentice: Spell spent; Wait(1); IncrementGlobal). The turn ends on the Wait instead and
// the kept queue sets the variable at its next turn (keep_queue), one step per turn as in real time.
inline bool QueueHoldsScriptState(const uint16_t* q, int n) {
  for (int i = 0; i < n; ++i)
    if (IsStateScriptAction(q[i])) return true;
  return false;
}

// A script pass whose response is bookkeeping only (SetGlobal; Help; FloatMessage ...): instant, so nothing of it shows in
// the running action once the pass is over, and the next pass (16 ticks later) picks the real action. `q` = current
// action then the queued ones, right after the pass. A Wait in it is the ambient idling the nudge is for.
inline bool OnlyBookkeeping(const uint16_t* q, int n) {
  bool any = false;
  for (int i = 0; i < n; ++i) {
    if (q[i] == 0) continue;
    if (IsWaitAction(q[i]) || !IsIdleAction(q[i])) return false;
    any = true;
  }
  return any;
}

// One search-map cell is 16 x 12 pixels and one foot (Feet2Pixels in GemRB; the engine's own
// "nearby" ellipse dx^2 + 16 dy^2 / 9 uses the same 4:3 aspect).
constexpr double kPxPerFootX = 16.0, kPxPerFootY = 12.0;
inline double FeetBetween(int x1, int y1, int x2, int y2) {
  const double fx = (x2 - x1) / kPxPerFootX, fy = (y2 - y1) / kPxPerFootY;
  return std::sqrt(fx * fx + fy * fy);
}

enum class Stop : uint8_t { None, OutOfMove, NoAction, RoundDone };

// A potion drunk on the inventory screen (engine: no UseItem action, the effects land at once). In a fight it is the
// turn's action of the one whose turn it is, as a quick item on the hotbar; anyone else is refused ([tbc] inventory_items).
enum class InvUse : uint8_t { Free, Spend, NotTurn, NoAction };
constexpr InvUse InventoryUse(bool on, bool fight, bool user_in_fight, bool user_has_turn, bool action_used) {
  if (!on || !fight || !user_in_fight) return InvUse::Free;  // no fight, or the drinker is not in it: vanilla
  if (!user_has_turn) return InvUse::NotTurn;
  return action_used ? InvUse::NoAction : InvUse::Spend;
}

inline bool IsUseItemAction(uint16_t id) { return id == 34 || id == 97; }  // UseItem, UseItemPoint
// Economy::act_action of a block (maneuvers.h): no engine action stands for it.
inline constexpr uint16_t kBlockAction = 0xFFFE;
inline constexpr uint16_t kTurnUndeadAction = 0xFFFD;  // the same for Turn Undead (turn_undead.h)
inline bool IsOwnAction(uint16_t id) { return id == kBlockAction || id == kTurnUndeadAction; }

struct EconomyStep {
  Stop stop = Stop::None;  // caller: ClearAI(0) + DropPath, tell the player why
  bool hold_walk = false;  // caller: skip AIUpdateWalk for this creature this frame
  bool end_turn = false;   // nothing left to do (or AI idle / cap)
  bool nudge = false;      // AI: its own script chose nothing in time; caller orders an attack (once)
};

struct Economy {
  static constexpr uint32_t kAiThinkTicks = 15;  // AI: 1 s to pick something
  // ... but no nudge before its script had a pass: an idle creature gets one every 16 ticks (CGameAIBase::ProcessAI).
  // At 15 the attack order could come first, and mages with spells left punched (Encounters' hedge wizard).
  static constexpr uint32_t kScriptPassTicks = 18;
  // A pass that only did bookkeeping (OnlyBookkeeping) chose nothing yet: the next one gets its time too, this often a
  // turn (a script that chats on every pass still gets the attack order).
  static constexpr int kBookkeepingPasses = 3;
  static constexpr uint32_t kIdleTicks = 8;      // AI: idle this long after doing something = done
  static constexpr double kTeleportFt = 20.0;    // a jump this long in one frame is not walking
  static constexpr uint32_t kNudgeTicks = 20;    // AI: after a nudge, this long to start acting

  double max_ft = 31.0;
  double move_ft = 31.0;
  uint32_t round_ticks = 51;
  bool party = false;
  bool action_used = false;
  bool acting = false;      // the action is running now
  uint32_t act_ticks = 0;
  uint32_t total = 0, idle = 0;
  bool did_something = false;
  uint16_t last_action = 0;
  uint32_t since_act = 1000;  // ticks since the action stopped running
  static constexpr uint32_t kFollowUpTicks = 30;  // a forced cast this soon after is part of it
  bool nudged = false;
  uint32_t nudge_at = kScriptPassTicks;  // `total` at which an AI that has chosen nothing gets the attack order
  int bookkeeping = 0;                   // passes that moved it (ScriptBookkept)
  // Its script had a pass this turn that was bookkeeping only. -> true when the nudge waits for the next pass.
  bool ScriptBookkept() {
    if (party || action_used || nudged || did_something || bookkeeping >= kBookkeepingPasses) return false;
    ++bookkeeping;
    nudge_at = total + kScriptPassTicks;
    return true;
  }
  // Attack rounds with the engine's own APR (tbc_rules.h AttacksThisRound): when `want_swings` is set
  // (> 0) an attack action ends once that many swings have landed and kSwingTailTicks have passed
  // after the last one (the swing animation finishes), not after a fixed round of ticks; with fewer
  // swings it may run up to two rounds (the engine's next round brings the missing swing).
  static constexpr uint32_t kSwingTailTicks = 8;
  static constexpr uint32_t kAiSettleTicks = 4;  // AI: after its action, this long and the turn is over
  static constexpr uint32_t kCastCapRounds = 4;  // a cast is never cut by the round; this long only if it hangs
  int want_swings = 0;
  uint16_t act_action = 0;  // the action that took the turn's action (3 = Attack)
  int swings = 0;
  uint32_t since_swing = 0;
  void Swing() {
    ++swings;
    since_swing = 0;
  }
  // The action is gone and nothing of it runs: an attack order now (a runner's that arrived) must not begin a swing.
  bool AttackSpent() const { return action_used && !acting; }
  // An attack that has only walked so far gives its action back. False: the action went on something else (Run, Block, a
  // spell) or it has swung. Up to 0.7.0 a runner whose way led round others got its action back and attacked too.
  bool GiveBackWalk() {
    if (action_used && (swings > 0 || walk_only || !IsAttackAction(act_action))) return false;
    action_used = acting = false;
    act_action = 0;
    return true;
  }
  int SwingsLeft() const { return want_swings > swings ? want_swings - swings : 0; }

  Economy() = default;
  Economy(double feet, uint32_t round, bool is_party)
      : max_ft(feet), move_ft(feet), round_ticks(round), party(is_party) {}

  bool MoveLeft() const { return move_ft > 0.05; }
  // The directed AI has not decided yet (its attack has no walk path yet): the action does not start.
  bool defer_act = false;
  // Ran (the action went on movement): an attack order only walks up; between its path parts (no path for a
  // tick or two) it is not an action. No path for kWalkOnlyTicks = it arrived: the action is gone, it stops.
  bool walk_only = false;
  uint32_t pathless = 0;
  static constexpr uint32_t kWalkOnlyTicks = 4;
  double walked_ft = 0;  // feet walked this turn (a run adds movement, so max - left is not it)
  // Panicked, confused or berserk (round_rules.h EngineDrivesAi): the engine's AI moves it (Panic's flee walk comes
  // after the Panic action). Its walk is not held after that action; the turn ends when its feet are spent or it
  // stands idle, not on the settle rule (a panicked thug stood still every turn of Horror).
  bool engine_driven = false;
  // A party member the player cannot command (turn_control.h Control::Engine): `party` stays, the engine chooses what it
  // does and the turn ends by itself. Never set for anyone else (their live state is engine_driven).
  bool engine_controlled = false;
  uint32_t engine_ticks = 0;  // ticks since the engine took the turn
  bool instant_free = true;  // [tbc] instant_free (G12); false = IsG12Action ones are the turn's action, as before
  static constexpr uint32_t kCosmeticTicks = 30;  // a timed cosmetic keeps an AI busy this long at most (2 s)
  // [tbc] stranded_end (S53): an AI out of feet whose script queues a walk again (its Attack's chase = MoveToObject,
  // no path: it cannot step) is not busy; it ends on the idle rule instead of standing until the turn cap (188 ticks).
  bool stranded_end = true;
  uint32_t cosmetic_ticks = 0;

  // The engine cast a spell for it this turn (its "casts" feedback). A cast with no casting time (Identify,
  // speed 0) starts and ends inside one engine update, so Feed never sees its action: it still spends the action.
  // -> true when this took the action.
  // Its Spell ended without casting (the spell was spent: SpellPST refuses it): the action was never spent, the script's
  // list goes on (Salabesh: Spell; Wait(2); Spell; ... with the first ones used up).
  void Refund() {
    action_used = false;
    acting = false;
    act_action = 0;
    did_something = false;
    nudged = false;
  }
  // The engine takes a party turn, at its start or in the middle of it: what the player did before says nothing about
  // the engine having chosen something.
  void EngineTakes() {
    engine_controlled = true;
    engine_ticks = 0;
    idle = 0;
    did_something = false;
  }
  // A potion drunk on the inventory screen (InventoryUse said Spend): the action, used up at once.
  void SpendItem() {
    action_used = true;
    act_action = 34;  // UseItem
    did_something = true;
  }
  bool SawCast() { return SawDone(191); }  // SpellNoDec: a cast
  // The engine used an item for it (UseItem said done) while its walk up to the target still had a path left: Feed took
  // that for walking and the item was free (Bandages on an ally a step away). -> true when this took the action.
  bool SawItem() { return SawDone(34); }
  bool SawDone(uint16_t action) {
    if (action_used) return false;
    action_used = true;
    act_action = action;
    did_something = true;
    since_act = 0;
    return true;
  }

  // `pending`: the engine still searches its walk path (a party member's own turn only; the caller passes false for
  // the AI). An order that has to walk first is not the action yet. The path comes only through AIUpdateWalk, which is
  // held once the feet are spent: without this a cast at someone out of range was "in progress" forever.
  EconomyStep Feed(uint32_t dt, double moved_ft, bool path_now, uint16_t action, bool pending = false) {
    EconomyStep out;
    // a new order with the action already spent is refused at once, not after its walk
    const bool no_action = pending && !path_now && action_used && !acting && !walk_only && !IsMoveAction(action) &&
                           !IsIdleAction(action) && !IsForcedCast(action);
    const bool has_path = path_now || (pending && !no_action);
    total += dt;
    since_swing += dt;
    const bool g12_off = !instant_free && IsG12Action(action);
    if (!party && IsWaitAction(action) && !engine_driven && !g12_off) {
      // Waits are ignored: no movement, no time. No action yet (it may have walked or fled): it picks
      // one, the nearest foe; acted (also when its script cut a running attack short with a wait),
      // or still waiting after that order: the turn is over (GemRB fork ActStep).
      acting = false;
      out.hold_walk = !MoveLeft();
      if (!action_used && !nudged) {
        nudged = true;
        out.nudge = true;
        idle = 0;
      } else {
        out.end_turn = true;
      }
      last_action = action;
      return out;
    }
    if (moved_ft > 0 && moved_ft < kTeleportFt) {
      walked_ft += moved_ft;
      move_ft = move_ft > moved_ft ? move_ft - moved_ft : 0.0;
      did_something = true;
    }
    // An AI's attack, then its script's cast (AttackReevaluate gives up after its ticks, a spell timer ran out): the
    // cast is a second action, not the attack's follow-up. An attack that never swung hands its action to the cast.
    const bool attack_then_cast = !party && !engine_driven && action_used && IsAttackAction(act_action) && IsCastAction(action);
    if (attack_then_cast) {
      acting = false;
      if (want_swings > 0 && swings == 0) action_used = false;
    }
    const bool walk_action = IsMoveAction(action) && !g12_off, idle_action = IsIdleAction(action) && !g12_off;
    if (has_path) pathless = 0;
    if (has_path && !MoveLeft()) {
      out.stop = Stop::OutOfMove;  // walking (to a point or to a target) with no feet left
      if (acting) acting = false;   // e.g. chasing a target mid-round: the action stays used
    } else if (!idle_action && !walk_action && !has_path && !defer_act) {
      if (!acting) {
        if (walk_only && MoveLeft() && pathless < kWalkOnlyTicks) {
          ++pathless;  // a runner's attack between its path parts: it walks on
        } else if (action_used && !attack_then_cast && IsForcedCast(action) && since_act <= kFollowUpTicks) {
          acting = true;  // the item's (or spell's) own follow-up cast: the same action goes on
          act_ticks = 0;
        } else if (action_used) {
          out.stop = Stop::NoAction;
        } else {
          acting = true;
          action_used = true;
          act_action = action;
          act_ticks = 0;
          did_something = true;
        }
      }
    }
    if (acting && out.stop == Stop::None) {
      // Walking up to the target (an attack that first closes in) is movement, not the round:
      // the round's ticks count only while the creature stands.
      if (!has_path && !(moved_ft > 0 && moved_ft < kTeleportFt)) act_ticks += dt;
      if (idle_action || walk_action) {
        acting = false;  // the engine finished it (spell cast, item used)
      } else if (want_swings > 0 && swings > 0) {
        if ((swings >= want_swings && since_swing >= kSwingTailTicks) || act_ticks >= 2 * round_ticks) {
          acting = false;
          out.stop = Stop::RoundDone;  // this round's swings are done
        }
      } else if (act_ticks >= (IsCastAction(action) ? kCastCapRounds * round_ticks : round_ticks)) {
        acting = false;
        out.stop = Stop::RoundDone;  // one attack round, then stop repeating (a cast: only if it hangs)
      }
    }
    since_act = acting ? 0 : since_act + dt;
    last_action = action;
    const bool cosmetic = instant_free && IsTimedCosmetic(action) && cosmetic_ticks < kCosmeticTicks;
    if (cosmetic) cosmetic_ticks += dt;
    const bool stranded = stranded_end && !party && walk_action && !has_path && !MoveLeft();
    const bool busy = acting || has_path || cosmetic || (!idle_action && !stranded && out.stop == Stop::None);
    idle = busy ? 0 : idle + dt;
    out.hold_walk = !MoveLeft() || (!party && action_used && !acting && !walk_only && !engine_driven);  // AI: no wandering off after it
    const bool spent = action_used && !acting && !MoveLeft();
    if (party && engine_controlled) {
      // Its behaviour is the turn: over when it has stood still for a moment after doing something, when it chose
      // nothing at all, when its feet are spent, or at the AI's cap. Never while an action or a walk is in hand.
      engine_ticks += dt;
      out.end_turn = (!acting && !has_path &&
                      (!MoveLeft() || idle >= (did_something ? kIdleTicks : kAiThinkTicks + kNudgeTicks))) ||
                     engine_ticks >= 3 * round_ticks + kAiThinkTicks + kNudgeTicks;
    } else if (party) {
      out.end_turn = spent && !has_path;
    } else {
      // A walk or flight in hand is not idling (its path search can take a few ticks: Berrog's RunAwayFromNoLeaveArea
      // had not stepped by tick 15 and was turned into an attack); it gets kAiThinkTicks more to start moving.
      // So is a cosmetic action still playing (0403MAGE's step 4: PlaySequence, then its ForceSpell).
      if (!did_something && !nudged && total >= nudge_at && !(walk_action && total < 2 * kAiThinkTicks) &&
          !(IsFreeScriptAction(action) && total < 3 * kAiThinkTicks)) {
        nudged = true;
        out.nudge = true;
        idle = 0;
      }
      // Gave up: nudged and still nothing in hand (no action, no path) for kNudgeTicks.
      const bool gave_up = nudged && !did_something && idle >= kNudgeTicks;
      // Sure of itself: once its action is over, the AI's turn is (no script wandering afterwards).
      if (engine_driven) {
        out.end_turn = (spent && !has_path) || (!MoveLeft() && !has_path) ||
                       (idle >= kIdleTicks && did_something && !acting && !has_path) || gave_up ||
                       total >= 3 * round_ticks + kAiThinkTicks + kNudgeTicks;
        return out;
      }
      out.end_turn = (spent && !has_path) || (action_used && !acting && !walk_only && since_act >= kAiSettleTicks) ||
                     (idle >= kIdleTicks && did_something && !acting) || gave_up ||
                     (out.stop == Stop::OutOfMove && action_used) ||
                     total >= 3 * round_ticks + kAiThinkTicks + kNudgeTicks;
    }
    return out;
  }
};

// A turn that wants to end (End Turn, or the economy is done) waits until its spell has finished for this round:
// the cast animation is over, its projectile has appeared and landed, a landed cloud/swarm has had this round's
// pulse, and every onset that resolves in this turn (Cone of Cold's 100 ticks after landing) has gone off. Then the
// result stays on screen for a moment (Settling: [tbc] spell_pause_ms, SettleClock). One
// safety cap for all of it, so a hung spell never freezes the fight: kSpellHoldCapTicks after the end was asked.
enum class SpellWait { None, Casting, Appearing, Flying, Pulsing, Landing, Settling, Capped };
struct SpellWaitIn {
  bool casting = false;       // the creature's action is a cast still running (Economy::acting, IsCastAction)
  bool cast_this_turn = false;  // it spent its action on something a projectile can follow (not a melee attack)
  uint32_t since_action = 1000;  // ticks since its action stopped running
  int flying = 0;             // its projectiles in the air
  int lingering = 0;          // its landed clouds/swarms with pulse ticks left this round
  int onsets = 0;             // delayed effects that resolve in this turn
  uint32_t waited = 0;        // ticks the end has waited so far
  uint32_t since_flying = 1000;  // ticks since its last projectile was seen in the air
  uint32_t settle_ms = 0;     // what is left of the pause after it (SettleClock)
  bool cinematic = false;     // one of its projectiles owns the engine's game freeze (the world is frozen anyway)
};
inline constexpr uint32_t kSpellAppearTicks = 25;  // a projectile appears up to a second after the cast animation
inline constexpr uint32_t kSpellHoldCapTicks = Economy::kCastCapRounds * 75;  // 4 rounds of 75 ticks
// A projectile's effects reach its target a tick or two after the projectile object is gone (Deathbolt: its death
// effect and save came in the next creature's turn); the turn holds this long after the last one.
inline constexpr uint32_t kSpellLandTicks = 4;
// A cinematic spell (Celestial Host ~40 s in real time) freezes the whole world while it plays: its turn waits for it
// up to this long instead of kSpellHoldCapTicks (the 4-round cap cut Celestial Host at its 13th stage).
inline constexpr uint32_t kCinematicCapTicks = 20 * 75;
inline SpellWait TurnWaitsForSpell(const SpellWaitIn& in) {
  const bool landing = in.cast_this_turn && in.since_flying < kSpellLandTicks;
  const bool any = in.casting || in.flying > 0 || in.lingering > 0 || in.onsets > 0 ||
                   (in.cast_this_turn && in.since_action < kSpellAppearTicks);
  if (!any && landing) return SpellWait::Landing;  // a few ticks, never the cap
  if (!any) return in.settle_ms > 0 ? SpellWait::Settling : SpellWait::None;  // nor is the pause
  if (in.waited >= (in.cinematic ? kCinematicCapTicks : kSpellHoldCapTicks)) return SpellWait::Capped;
  if (in.casting) return SpellWait::Casting;
  if (in.flying > 0) return SpellWait::Flying;
  if (in.lingering > 0) return SpellWait::Pulsing;
  if (in.onsets > 0 || landing) return SpellWait::Landing;
  return SpellWait::Appearing;
}
inline const char* SpellWaitName(SpellWait w) {
  static const char* kNames[] = {"none", "casting", "appearing", "flying", "pulsing", "landing", "settling", "capped"};
  return kNames[static_cast<int>(w)];
}

// Real milliseconds (paused time left out) since the turn's spell or item was last seen doing something. The second in
// which a projectile may still appear counts as part of the pause: it does not come on top of it.
inline constexpr int kSettleMaxMs = 10000;  // stays well under kSpellHoldCapTicks
struct SettleClock {
  bool used = false;  // the turn's action was a spell or an item
  uint32_t ms = 0;
  // `now`: TurnWaitsForSpell without the pause.
  void Feed(bool spell_or_item, bool acting, SpellWait now, uint32_t dt_ms) {
    const bool busy = acting || (now != SpellWait::None && now != SpellWait::Appearing);
    if (!spell_or_item || !used || busy) ms = 0;
    else ms += dt_ms;
    used = spell_or_item;
  }
  uint32_t Left(uint32_t pause_ms) const { return used && ms < pause_ms ? pause_ms - ms : 0; }
};

}  // namespace pstf::tbc
