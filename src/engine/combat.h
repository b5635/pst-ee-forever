// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter for turn-based combat rules and presentation (symbols.h "round clock for effects",
// "combat presentation and pacing"). Game thread only; callers pass creature ids, never pointers.
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace pstf::engine {

// --- round clock for effects ---------------------------------------------------------------------
// Persistent effects (poison, regeneration, damage over time) of creatures for which `frozen(id)`
// is true never advance on their own: the engine's gate in ProcessEffectList answers "skip".
using FrozenFn = bool (*)(int32_t id);
bool InstallEffectClock(FrozenFn frozen);
bool EffectClockInstalled();
// Turn-based effect length (plan D1): an effect of N rounds that lands on a creature outside its own turn covers
// N of its turns; its first turn start after it landed steps nothing. The module says which targets are in the
// fight and not acting; the AddEffect notifier marks the effect when the engine is about to add it.
using EffectGraceFn = bool (*)(int32_t id);
void SetEffectGraceFn(EffectGraceFn fn);
void NoteEffectAdded(uint64_t sprite, uint64_t effect);  // far_spells.cpp's AddEffect hook calls this
// Keeps a creature's own timers where they are while `ticks` of world time pass: absolute and
// delayed effect ticks and the natural-regeneration stamp move forward by `ticks`.
void ShiftEffectClock(int32_t id, int32_t ticks);
// PST attached spell objects on the creature (symbols.h kOffSpriteAttached): count; `left` gets ticks to
// each one's end (0 = no end). The round clock moves their ends with the effects.
int AttachedLeft(int32_t id, std::vector<int32_t>* left);
// The same objects with an identity while they live (the object's address): status icons give each the
// spell seen on its way (Guardian Mantle is only its attached object, no timed effect). Ended ones (end 0
// or past) are left out.
struct AttachedView {
  uint64_t key = 0;
  int32_t left = 0;
};
std::vector<AttachedView> AttachedObjects(int32_t id);
// All of them for a test, "kind:ticks left;.." (0 = no end of its own).
std::string AttachedText(int32_t id);
// Delayed effects that `resolves_now(ticks to onset)` says are part of the spell resolving keep running
// on world time (never shifted) until they fire; ResolvingOnsets counts those still pending.
// resolves_now(ticks to onset, opcode): 0 = round-clocked, 1 = the spell resolving (world time, the
// caster's turn waits for it), 2 = presentation only (world time, nobody waits).
using OnsetFn = int (*)(int32_t left, int opcode);
void SetOnsetRule(OnsetFn resolves_now);
// Optional: sees every delayed effect new on one creature in one pass (they arrived together) and may change
// kinds[i] from what resolves_now gave; source[i] = the effect's parent resref bytes (0 = none).
using OnsetSyncFn = void (*)(const int32_t* left, const int* opcode, const uint64_t* source, int* kinds, int n);
void SetOnsetSync(OnsetSyncFn sync);
int ResolvingOnsets(int32_t id);
void ForgetOnsets();  // fight over
// The effects already on the combatants when a fight begins are not new landings: mark them seen so the
// world-time fallback does not give an old buff a fresh first turn (D1).
// `joining`: it comes into a running fight; an effect that landed on it within the last round drew it in and counts as landed
// outside its turn (D1).
void SeedEffectGrace(const std::vector<int32_t>& ids, bool joining = false);
// One round of the creature's own time passes now (at its turn start): timed effects come `ticks`
// closer to their end, natural regeneration accrues `ticks`, persistent effects run `ticks` at once
// (the engine's own catch-up, as CompressTime does), and the effect list is re-evaluated at once.
void StepEffectClock(int32_t id, uint32_t ticks);
// One persistent-effect update with no time passing (HandlePersistantEffects(0)): a persistent effect added during
// a combatant's turn (Prayer's aura) makes its first pulse now, in the turn it was cast, as it would on the next
// real-time tick.
void PulsePersistent(int32_t id);

// A held creature's AI tick: its effect list runs (spells cast on it land at once), as ProcessAI
// would run it, without its scripts or actions. Call from the ProcessAI hook instead of ProcessAI.
void HeldEffectsTick(void* sprite);

// SetInterrupt(FALSE) the engine's way: its scripts leave the current/queued actions alone until the
// queue runs empty (the engine then clears it by itself).
void SetNoInterrupt(int32_t id);

struct EffectView {
  int opcode = 0;
  uint32_t type = 0;
  int32_t left = 0;  // ticks to expiry (absolute/delayed types), else 0
  int32_t param1 = 0;
};
std::vector<EffectView> TimedEffects(int32_t id);
// Timed effects with their parent spell/item (status icons).
struct ParentEffectView {
  uint32_t parent_type = 0, parent_flags = 0;
  char parent[9] = {};
  int32_t left = 0;  // ticks to expiry (delayed: to onset)
  bool timed = false;
  bool delayed = false;  // delayed types 6/7/8: not running yet (their parent names a spell on its way)
  uint64_t key = 0;      // identity of the effect while it lives (compare only)
  int opcode = -1;
};
std::vector<ParentEffectView> ParentEffects(int32_t id);
// The creature's colour glow effects (opcodes 8, 9, 52, 61, 353 tint screen; symbols.h "Colour effects").
struct ColorEffectView {
  int opcode = 0;
  uint32_t param1 = 0, param2 = 0;  // param1 = colour 0xBBGGRR00
  uint32_t timing = 0;              // effect timing mode (2 = while equipped: a magic weapon's glow)
  uint64_t key = 0;                 // identity of the effect while it lives (compare only)
};
std::vector<ColorEffectView> ColorEffects(int32_t id);
int PersistentCount(int32_t id);

// --- status visuals (statusfx module; symbols.h "Magic resistance", kOffEffRes, kRvaFxRectCall) ----------
// Every effect on the creature (timed and equipped lists): opcode, duration type (4096 running timed,
// 6/7/8 delayed), parent SPL/ITM resref and the effect's own resource (op 369: its BAM), upper case.
struct EffectEntry {
  uint64_t key = 0;  // identity while it lives (compare only)
  int opcode = -1;
  uint32_t type = 0;
  bool equipped = false;
  char parent[9] = {};
  char res[9] = {};
  uint32_t param1 = 0;
  int32_t left = 0;  // ticks to its end (type 4096 only)
};
std::vector<EffectEntry> EffectEntries(int32_t id);
// A colour effect (op 8 glow, 9 pulse, 51 tint, 52 light) of the creature shows nothing from now on: its colour
// becomes the neutral one (black glow, white tint) and the creature's colours are rebuilt on its next effect pass,
// which runs every tick even while the round clock holds it. True when it changed something.
bool QuietColorEffect(int32_t id, uint64_t key);
// A running timed effect (type 4096) of that creature ends on the next world tick, the engine's way (as its
// own expiry). False when it is not on the creature or not running. Presentation effects only (colour glows).
bool ExpireEffectNow(int32_t id, uint64_t key);
// Rewrites the resource of an effect still on the creature (8 chars, "" = none): a pending op 369 plays
// another BAM.
bool SetEffectResource(int32_t id, uint64_t key, const char* res);
// Px above the feet where the engine puts the creature's overhead text (its animation's CalculateFxRect
// reference point + z, as CMessageDisplayText::Run); -1 unknown.
int SpriteTextHeight(int32_t id);
// Called with the target when the engine reports "Spell resisted" (magic resistance; once per spell and
// creature). Needs InstallRollHooks (the CheckSave hook).
using ResistFn = void (*)(int32_t target);
void SetResistListener(ResistFn fn);

// Every projectile's AIUpdate asks `run(caster id, projectile id, lingers)` first and is skipped on
// false (vtable slot 3 of each projectile class met in the area is redirected, after checking it is
// an engine CGameObject vtable). `lingers`: an area cloud or Swarm Curse that has landed and now
// pulses its effects on a tick countdown.
using ProjGateFn = bool (*)(int32_t caster, int32_t projectile, bool lingers);
void SetProjectileGate(ProjGateFn run);
bool ProjectileLingers(int32_t projectile);
// A landed Swarm Curse (duration audit D2/D3). SwarmTicks: its duration counter, -1 for anything else or one still flying.
// SwarmVictims: whom it bites, taken by the engine as it landed. SwarmSetTicks: written before each world-time update, so that
// update only animates (a multiple of 75 steps to no bite; 0 = the insects fly off). SwarmBite: one bite, now, on one victim.
int SwarmTicks(int32_t projectile);
std::vector<int32_t> SwarmVictims(int32_t projectile);
void SwarmSetTicks(int32_t projectile, int ticks);
bool SwarmBite(int32_t projectile, int32_t victim);
// Globe of Invulnerability. GlobeTicks: world ticks until it goes, -1 for anything else. GlobeHold: written before each
// update, so its time stands still; `protect` = that update renews the protection of everyone inside. GlobeProtect: renew now.
int32_t GlobeTicks(int32_t projectile);
void GlobeHold(int32_t projectile, int32_t left, bool protect);
bool GlobeProtect(int32_t projectile, int32_t left);
void WatchProjectiles();  // call per frame: hooks the vtables of new projectiles
// far_spells.cpp: every hooked projectile's tick goes through `tick`, which calls orig itself. WatchProjectile hooks the class
// of one object (WatchProjectiles does it for all, in turn-based fights only).
using ProjTickFn = void (*)(int32_t id, void (*orig)(void*), void* object);
void SetProjectileScope(ProjTickFn tick);
bool WatchProjectile(int32_t id);
// An Ice Knife that missed (symbols.h "Ice Knife's miss") asks `tick` before each of its updates and runs in anyone's turn,
// past the gate above. `left` = world ticks until it melts: the engine's on the way in, ours on the way out (<= 0 melts
// it now). False = the knife is the engine's (and the gate's), nothing changed. `gone`: it is no longer in the area.
struct MissedKnife {
  int32_t id = -1, caster = -1;
  bool on_ground = false;  // it has finished falling
  int x = 0, y = 0;
  int32_t left = 0;
};
using MissedKnifeFn = bool (*)(MissedKnife* k);
using KnifeGoneFn = void (*)(int32_t id);
bool InstallMissedKnives(MissedKnifeFn tick, KnifeGoneFn gone);
bool KnifeOnGround(int32_t projectile);  // a missed Ice Knife that lies on the ground

// --- pacing --------------------------------------------------------------------------------------
// Everyone runs: PST character animations through their own SetRunning(1); other animations get
// the run speed on their move scale. `restore` puts the walk speed back.
void ForceRun(int32_t id, bool run, uint8_t run_scale_other);
uint8_t MoveScale(int32_t id);  // current move scale (GetMoveScale)

// --- sprite update, poses, bumping (symbols.h "Per-tick sprite update", "AnimPst.vtbl.SetSequence") -----
// CGameSprite::AIUpdate (vtable slot 3) goes through `fn(sprite, id, orig)`: it calls orig 0, 1 or more times.
using SpriteUpdateFn = void (*)(void* sprite, int32_t id, void (*orig)(void*));
bool InstallSpriteUpdate(SpriteUpdateFn fn);
// CGameSprite::SetCursor (the creature under the mouse picks the cursor): `filter(id)` false = no attack cursor over it, the
// plain one instead; name and tooltip as always.
using AttackCursorFn = bool (*)(int32_t id);
bool InstallAttackCursorFilter(AttackCursorFn filter);
int CursorShape();  // the cursor on screen (CURSORS cycle; 0 plain, 12 the axe), -1 unknown
// Bumping: `guard(id)` true = a walker may not push this creature aside (as the engine never pushes enemies).
using BumpGuardFn = bool (*)(int32_t id);
bool InstallBumpGuard(BumpGuardFn guard);
// The engine's confusion die (symbols.h "Confusion"), rolled by the engine once per 75 of the creature's AI ticks. `when`
// is asked at each AI tick of a confused creature: Engine = its own clock, Wait = no roll now, Roll = now. `rolled` gets
// the ACTION.IDS id of what a Roll picked (0 = nothing).
enum class ConfusionDie : uint8_t { Engine, Wait, Roll };
using ConfusionWhenFn = ConfusionDie (*)(int32_t id);
using ConfusionRolledFn = void (*)(int32_t id, uint16_t action);
bool InstallConfusionDie(ConfusionWhenFn when, ConfusionRolledFn rolled);
// The engine's name/health text over the creature under the mouse (uiHandleTooltip). The filter gets the creature's id
// and answers whether the engine may draw it; false = nothing is drawn this frame.
using HeadTextFn = bool (*)(int32_t id);
bool InstallHeadTextFilter(HeadTextFn filter);
// The engine's path searches (once per main-loop iteration, game thread) go through `around(orig)`.
using SearchAroundFn = void (*)(void (*orig)());
bool InstallSearchAround(SearchAroundFn around);
bool IsCraniumRat(int32_t id);                   // RACE.IDS Cranium_RAT
int16_t SpriteSequence(int32_t id);              // CGameSprite sequence word (-1: none)
bool InAttackRound(int32_t id);                  // its melee reach has the engine's RANGE_FUDGE (+1 cell) now
void KeepAttackRound(int32_t id);                // sets that flag again (after a ClearAI that cleared it)
int AttackRoundPos(int32_t id);                  // ticks into its attack round (-1 = a new one at the next swing)
// The attack table's cell (0 stands, 7 winds up, 9 hits, ...) at tick `pos` of its attack round, for its attacks per round
// and the speed rolled for this round; -1 = unknown. SetAttackRoundPos: the engine adds 1 before it reads the next cell.
int AttackCell(int32_t id, int pos);
void SetAttackRoundPos(int32_t id, int pos);
void NewAttackRound(int32_t id);                 // its next swing starts a fresh attack round (swings soon, not next round)
bool SetSpriteSequence(int32_t id, int16_t seq); // CGameSprite::SetSequence (sounds and all, as the engine)
bool SetSpriteDirection(int32_t id, int dir);
int GameCursorMode();                            // CInfGame +0x78B8 (20 = a hovering missile waits for a target)
bool SetCursorMode(int mode);                     // writes it (a player's Missile of Patience ends itself off 20)
bool MopClickTarget(int32_t caster, int32_t target);  // test probe: a target click for a hovering missile
bool MopUp();                                     // a hovering Missile of Patience is up (g_PST +0x6B4)
// Multi-fire spells (Ice Knife, Force Missiles, Elemental Strike): missiles the caster still has to aim (0: none).
int MultiFireLeft(int32_t caster);
void MultiFireRaw(int32_t caster, int* left, int* spell);
int32_t GameFreezeOwner();  // the projectile freezing the world for its cinematic (g_PST +0x674), -1 none
std::string CinematicProbe(int32_t projectile);  // stage and freeze fields of a PST cinematic spell (log)
uint64_t ProjectileUpdateFn(int32_t projectile);  // its class's AIUpdate VA (which projectile it is; logs)
void AreaListCount(int32_t id, int* front, int* back);  // times it is in its area's front/back object list (probe)  // the two sprite fields as they are (probe)
// one missile at target, as the player's click (MultiFireSpell); spell (2207/2405/2410) first sets the caster's
// readied spell number as a bar cast does (a scripted cast leaves it 0)
bool MultiFire(int32_t caster, int32_t target, int spell = 0);
bool MultiFireDrop(int32_t caster);               // the rest are dropped: count 0, cursor back to normal
// The same missile for a creature outside the party, whom MultiFireSpell refuses: the engine's own projectile, made and
// fired as MultiFireSpell does it, one off the count. The player's cursor is left alone.
bool ThrowMissile(int32_t caster, int32_t target, int spell);
void MissilesClear(int32_t caster);               // its count to 0, nothing else
// Every Missile of Patience shot (its TransferEffects call): fn(missile) false = the shot does not go.
using MopShotFn = bool (*)(uint64_t missile);
bool InstallMopShotHook(MopShotFn fn);    // CGameSprite::SetDirection: turns there (0..15, 0 south)
inline bool IsAttackSequence(int16_t s) { return s == 0 || s == 8 || s == 11 || s == 12 || s == 13; }
// Lying down: a PST character animation shows its die cycle at `back` frames before the last one (0 = on the
// ground; more = on the way up or down). Returns the cycle's frame count (0: not a PST animation).
int PoseLying(int32_t id, int back);
// Guard (Block): the PST character animation shows its attack sequence (seq, e.g. kSeqAttack) at `frame` (clamped to
// the cycle), as PoseLying shows the die cycle; `set` = the sequence is set on the animation first (the sprite's own
// sequence word stays). Returns the cycle's frame count (0: not a PST character animation).
int PoseSwing(int32_t id, int16_t seq, int frame, bool set);
// The PST character animation's cycle word (+0x1CE8), -1 when it is not one: what PoseSwing set, or the engine since.
int AnimCycle(int32_t id);
// The engine's armour hit sound at the creature for a damage type (sym::kHitSoundCrushing = HIT_03<armor>,
// kHitSoundPiercing = HIT_02<armor>), as CGameEffectDamage plays it.
bool PlayArmorHitSound(int32_t id, uint32_t damage_type);
// Anim probe: run flag, cycle word, frame, sprite sequence (-1s when not a PST animation).
std::string AnimProbe(int32_t id);

// Keeps the battle song playing in the area the creature is in (the engine's own counter).
void KeepBattleMusic(int32_t id, int ticks);
// The area on screen, as a number to compare only (0 = none, e.g. while an area loads). Never dereference it.
uint64_t VisibleAreaKey();
// Its battle counter (area +0xFC4): above 0 the engine is in battle (battle music), -1 unreadable.
int VisibleBattleCounter();

// Camera: the view's top left in world pixels (false outside an area) and moving it.
// Line of sight in a fight: in the area `anchor` (a party member) stands in, the vis-map tiles within
// `radius` px of each creature in `ids` become explored and visible (slot-14 bit, not a party
// member's), so the party sees every combatant; tiles marked by the previous call and not by this one
// lose that bit again. An empty list clears all.
void RevealCombatants(int32_t anchor, const std::vector<int32_t>& ids, int radius);
// The party's sight of a creature: the vis-map tile word under it (the one CGameSprite::Render tests) with
// our slot-14 combat bit taken out, & 0x3FFF = the character slots that see that tile. Walls and closed
// doors block it (the engine's own LOS fills the map). -1: unreadable (no area, symbols off).
int PartyVisBits(int32_t id);
// Test probe: the fog of war of the area `anchor` stands in. how 0 = cover every cell nobody sees now (as on a first visit),
// 1 = uncover all, -1 = only look. False = no area. known(x, y) in area px, true outside the map.
struct FogState {
  int cells = 0, explored = 0, w = 0, h = 0;
  std::vector<bool> seen;  // w x h, 32 px cells
  bool Known(int x, int y) const {
    const int cx = x / 32, cy = y / 32;
    return x < 0 || y < 0 || cx >= w || cy >= h || seen[size_t(cy) * w + cx];
  }
};
bool Fog(int32_t anchor, int how, FogState* out);

// Item use: true once for each creature whose UseItem/UseItemPoint action ran since the last call.
bool InstallItemUseHooks();
bool TookItemAction(int32_t id);
void ForgetItemActions();  // at the end of a tick, once everyone who acts was asked
// An item that was really used (its charge is spent): UseItem / UseItemPoint said done, or the inventory screen applied it.
// On the PC that runs the user, in the middle of its action: read and note, order nothing. At most four listeners.
struct ItemUse {
  int32_t id = -1;          // who used it
  std::string res;          // the ITM, upper case
  bool identified = false;
  bool inventory = false;   // drunk on the inventory screen
};
using ItemUseFn = void (*)(const ItemUse&);
bool AddItemUseListener(ItemUseFn fn);  // puts the hooks in; false = they don't fit this game (nothing added)
// Potions drunk on the inventory screen (CScreenInventory::ApplyItemOnSprite, symbols.h kRvaInvApplyItem): no
// action, the effects land at once. `gate(sprite id)` runs first on the game thread; false = not drunk (no charge used).
using InventoryUseGate = bool (*)(int32_t sprite);
bool InstallInventoryUseHook(InventoryUseGate gate);

// The engine's cursor mode (CInfGame state word): 0 = normal, other = aiming a spell, ability or item.
int GameCursorState();
bool ViewCenter(int* x, int* y);
bool CinematicCamera();       // a spell cinematic drives the view now (symbols.h kOffInfCineCamera)
void CenterView(int x, int y);

// --- rolls ---------------------------------------------------------------------------------------
struct RollEvent {
  enum Kind : uint8_t { Attack, Save } kind = Attack;
  int32_t actor = -1;   // attacker / the creature that saves
  int32_t target = -1;  // attack target
  int roll = 0;         // the d20
  int total = 0;        // attack: roll + bonuses
  int needs = 0;        // attack: THAC0 - AC of the target (the total that hits)
  bool success = false; // hit / saved
  int save_type = 0;    // bit index of the save (0 spell .. 4 polymorph), kHideRoll = no save: it tried to hide
  int save_arg = 0;     // the CheckSave argument the roll came from (3 death, 4 wands, 5 polymorph, 6 breath, 7 spell)
  uint8_t outcome = 0;  // attack: 0 as the engine rolled, 1 blocked, 2 takedown (hit, no damage)
  uint8_t site = 0;     // attack: which of Swing's Hit calls rolled it (1..3, symbols.h Swing.hitN)
  bool crit = false;    // attack: the engine made it a critical hit (Hit's crit out-parameter)
  int natural = 0;      // attack: the lowest natural d20 that hits, from a dry run right before the roll (0 unknown)
  bool sure = false;    // attack: the engine hit without rolling (roll 0): Hit returns at once for a helpless target, an
                        // auto-hit weapon or a target stopped in time, with no FeedBack 4 (lin 4C29F0 L199, L419-427)
  bool helpless = false;  // sure: the target has STATE_HELPLESS 0x20 (held, unconscious)
  bool foreseen = true; // attack: the roll's verdict agreed with `natural`
  bool extra = false;   // attack: rolled by ExtraHit, no swing of its own
};
constexpr int kHideRoll = 5;  // RollEvent::save_type: CGameSprite::Hide or CheckModal said "Hide Succeeded" / "Hide Failed"
// Floating text: every CFloatMessage the engine lists (CGameArea::AddToFloaterList, symbols.h kRvaAddFloater) is
// shown to `fn` first; `fn` returns true to drop it (freed, never drawn; a combat-log copy is the caller's to make).
// Messages raised inside CGameEffectDamage::ApplyEffect carry that effect's damage type bits (param2 >> 16).
struct FloaterInfo {
  int32_t owner = -1;        // the creature it floats over (-1: a world point)
  uint32_t color = 0, type = 0;
  int to_log = 0;            // the engine also puts it in the combat log
  std::string text;
  bool in_damage = false;    // raised by a damage effect
  int32_t damage_target = -1;
  uint32_t damage_bits = 0;  // 0 crushing, 1 acid, 2 cold, 4 electricity, 8 fire, 0x10 piercing, ...
  uint32_t damage_parent_type = 0;  // the damage effect's parent (+0x90): 0 none, 1 spell, 2 item
  std::string damage_parent_res;    // its parent resref (+0x94)
  uint32_t caller_rva = 0;
  bool in_hide = false;      // "Hide Succeeded" / "Hide Failed"
};
using FloaterFn = bool (*)(const FloaterInfo&);
bool InstallFloaterHook(FloaterFn fn);
// The damage effect being applied to `target` right now (blood asks from inside it): the HP it took so far, and whether
// it is a spell's (it has dice or a spell as its parent; a weapon's swing carries the finished number). false = none.
struct DamageNow {
  int amount = 0;
  bool spell = false;
};
bool WatchDamage();  // puts the damage hook in (shared with the two listeners); false = it does not fit
bool CurrentDamage(int32_t target, DamageNow* out);
// After each CGameEffectDamage::ApplyEffect that took hit points: fn(target id, damage type bits (param2 >> 16,
// as FloaterInfo::damage_bits), HP lost (sprite +0x574 before - after)). Game thread. Shares the damage hook
// with InstallFloaterHook (either installs it).
using DamageFn = void (*)(int32_t target, uint32_t bits, int amount);
bool InstallDamageListener(DamageFn fn);
// After each CGameEffectHeal::ApplyEffect that gave hit points and got no "Heal N" floater from the engine, which posts one for
// the party only: fn(target id, HP given). Game thread. The floaters are seen by InstallFloaterHook's hook.
using HealFn = void (*)(int32_t target, int amount);
bool InstallHealListener(HealFn fn);
// The blow that kills: fn(target id, damage type bits, the hit points it left, 0 or less as the engine counts them, before the
// death sets them to 0). Told from CGameEffectDamage::ApplyEffect's own AddEffect of the death effect (opcode 13; lin 21F1B0,
// where BG2 picks the kind of death by that number), so before the death's own blood. The death can still fail (an immunity). On the PC that runs the creature. Game thread.
using KillFn = void (*)(int32_t target, uint32_t bits, int hp_left);
bool InstallKillListener(KillFn fn);
void NoteEffectAdding(uint64_t sprite, uint64_t effect);  // far_spells.cpp's AddEffect hook calls this before the engine's own
// Shows a Planescape body at another frame of the sequence it is in, for one draw: returns the frame it had, -1 = nothing changed
// (another kind of body). Swap it back with the same call. AnimLength: frames of that sequence, 0 = another kind of body.
int AnimLength(int32_t id, bool* dying);
int SwapAnimFrame(int32_t id, int frame);
// Before a weapon's blow or shot takes its hit points (a damage effect without dice that is no spell's: the swing carries the
// finished number): fn(target, source, damage type bits, amount) -> the amount to apply. On the target's PC. Game thread.
using WeaponDamageFn = int (*)(int32_t target, int32_t source, uint32_t bits, int amount);
bool SetWeaponDamageFilter(WeaponDamageFn fn);
// After CScreenWorld::StartDeath (the protagonist died and gets up: the engine has queued a party LeaveAreaLUA to
// the revival point or the Mortuary, symbols.h kRvaStartDeath), fn runs on the game thread.
using DeathFn = void (*)();
bool InstallDeathHook(DeathFn fn);
bool InstallRollHooks();
// CheckSave posts no "Save vs. <type> : N" line for a save made (symbols.h kRvaSaveFeedbackRead): the save banner
// shows every save instead. "Spell resisted" is untouched. False when the bytes differ (the line stays).
bool SilenceSaveFeedback();
bool RestoreSaveFeedback();  // the engine's line is back
// Test helpers (all-spells suite): remove a spell's effects from a creature (CGameSprite::UnapplySpell; -> effects
// removed, -1 unavailable) and end its PST attached spell objects (shields, mantles) on the next tick.
int UnapplySpell(int32_t id, const char* res);
int EndAttached(int32_t id);
// Test cleanup (PSTF_Unapply): timed effects with no parent resref (an attached spell object's, Power of One's) run
// out on the next tick. -> how many. They outlive EndAttached on their own clocks, as in play.
int ExpireOrphans(int32_t id);
// CGameSprite::FeedBack hook: counts each creature's casts (feedback 5, sent by Spell/SpellPoint/SpellPST/
// SpellPointPST when the spell goes off); `log` = also log every FeedBack (debug, env PSTF_FEEDBACK_LOG=1).
bool InstallFeedbackHook(bool log);
bool InstallFeedbackLog();   // InstallFeedbackHook(true)
struct SpellCast {
  int32_t id;
  std::string res;
};
std::vector<SpellCast> TakeSpellCasts();  // the casts that went off since the last call
int SpellCasts(int32_t id);  // spells the engine cast for it since the hook went on; -1 without the hook
std::vector<RollEvent> TakeRollEvents();

// Weapon swings and shots (Swing's Hit calls): `thac0_add(attacker, target)` is added to the attacker's THAC0 for that one roll
// (trip: +2 is -2 to hit) and for HitNeeds; after the engine's roll, `outcome(attacker, target, roll)` may turn a hit into no
// damage (1 blocked, 2 takedown; 0 = as rolled). Needs InstallRollHooks.
struct HitRoll {
  bool hit = false;
  int roll = 0;         // the d20, 0 = the engine hit without rolling
  bool crit = false;
  bool ranged = false;  // a shot, not a melee swing
  bool extra = false;   // rolled by ExtraHit, not by a swing
};
using HitThac0Fn = int (*)(int32_t attacker, int32_t target);
using HitOutcomeFn = uint8_t (*)(int32_t attacker, int32_t target, const HitRoll& roll);
void SetHitFilter(HitThac0Fn thac0_add, HitOutcomeFn outcome);
// One more attack roll of the attacker's selected weapon against another creature, by the engine's own Hit, outside a swing
// (Cleave, Piercing Shot): the feedback, the filters above and the roll event (RollEvent::extra) come as for a swing; the
// damage is the caller's. `ranged` as the swing it belongs to. False: no roll could be made.
bool ExtraHit(int32_t attacker, int32_t target, bool ranged, bool* hit, bool* crit);
// Every melee swing that hits and does its damage (not a blocked one, not a takedown), real time and turn-based, sure hits
// on the helpless too. Called inside Swing, before the damage: note it and act on the next frame. Needs InstallRollHooks.
using MeleeHitFn = void (*)(int32_t attacker, int32_t target);
void SetMeleeHitListener(MeleeHitFn fn);

// An effect from a feature block, added to the creature's timed list the engine's way
// (CGameEffect::DecodeEffect + CGameSprite::AddEffect, as CMessageAddEffect::Run): saves, immunities and
// feedback are the engine's. `source` = the creature it comes from (-1 none).
struct EffectSpec {
  uint16_t opcode = 0;
  uint32_t param1 = 0, param2 = 0;
  uint8_t timing = 0;        // 0 duration (s), 1 permanent, ...
  uint32_t duration = 0;
  uint32_t save_type = 0;    // feature block bits: 1 spell, 2 breath, 4 death, 8 wand, 16 polymorph
  int32_t save_bonus = 0;
  uint32_t special = 0;
  bool quiet = false;  // op 12: no hit sound (InstallQuietDamage)
};
// The damage of an effect with `quiet` makes no hit sound. False when the engine's call differs: it sounds as ever.
bool InstallQuietDamage();
int QuietHits();  // hit sounds left out so far
bool EffectsAvailable();
// The nine roll bytes of a creature (symbols.h kOffSpriteRolls), comma separated; "" = no such creature. Probe.
std::string SaveRollBytes(int32_t id);
bool ApplyEffect(int32_t target, int32_t source, const EffectSpec& e);

// CAIObjectType class (CLASS.IDS) and specifics (SPECIFIC.IDS) of a creature.
bool SpriteClass(int32_t id, uint8_t* cls, uint8_t* specific);
// General state of the derived stats in use (STATE.IDS: 0x1 sleeping, 0x4 panic, 0x8 stunned, 0x20 helpless,
// 0x40 frozen, 0x80 stone, 0x800 dead); -1 when there is no such creature.
int64_t SpriteState(int32_t id);

// Derived stats for the hover card and hit chance.
// The lowest natural d20 that hits `target` with the attacker's selected weapon (its main hand), by running the engine's
// own CGameSprite::Hit dry: our d20, no feedback, no critical effects. 1 = always hits, 20 = only a natural 20; 0 = not
// known (no weapon in the slot, hooks missing). Every term counts as the engine sees it now: luck, damage type AC, range,
// invisibility, proficiency, Fist of Iron, an armed Trip. InstallHitDryRun needs InstallRollHooks. Game thread only.
bool InstallHitDryRun();
int HitNeeds(int32_t attacker, int32_t target);
struct CombatStats {
  int thac0 = 0, ac = 0, hp = 0, max_hp = 0;
};
bool GetCombatStats(int32_t id, CombatStats* out);

// Attacks per round as the engine stores it (derived stat, short encoding: 0..5, 6..10 = 0.5..4.5);
// -1 when there is no such creature.
int NumAttacksStat(int32_t id);
// Any derived stat (STATS.IDS number, the active stats: effects included) through the engine's own
// CDerivedStats::GetAtOffset; INT32_MIN when there is no such creature or the symbol is off.
int32_t DerivedStat(int32_t id, int stat);
// Mage or priest spells in its memory, spent ones too (innates do not count): 1 yes, 0 no, -1 unknown.
int HasMemorizedSpells(int32_t id);
// What it has memorised, innate abilities too: each spell once, with the uses it has left (0 = all spent).
struct MemorizedSpell {
  std::string res;
  int left = 0;
};
std::vector<MemorizedSpell> MemorizedSpells(int32_t id);
// EvalAs whose actions go at exactly that creature, as a player's click on it (a spawned foe has no script name to call it
// by). The order names someone else in its object slot, NearestEnemyOf(Myself) or Myself. False: no such creature, or the
// order did not parse.
bool OrderAt(int32_t id, const std::string& bcs, int32_t target);
// Makes the engine's next half-attack slot real (true) or skipped (false) for this creature, so the
// 1.5-APR alternation follows the creature's own turn-based rounds (symbols.h kRvaHalfAttack).
void SetHalfAttackReal(int32_t id, bool real);
// Creatures drawn although no party member sees them, as Clairvoyance does (object +0x4C countdown).
void KeepVisible(const std::vector<int32_t>& ids);
// No bored voice lines now: the world screen's bored counter goes back to 0.
void ResetBoredTimer();

// --- action bar ----------------------------------------------------------------------------------
struct BarButton {
  std::string icon;  // BAM resref ("" = empty slot)
  bool disabled = false;
  int count = 0;    // stack size, or how often the spell is memorised
  int charges = 0;  // of an item that does not stack
};
// The numbers of the 12 slots go back to 0: the engine writes them only for a button that has one, so an old one would stay.
void ActionBarClearCounts();
// The 12 slots of the engine's action bar as they are now (after CInfButtonArray::SetState).
std::vector<BarButton> ActionBarButtons();
std::string ActionBarHex(int slot, int bytes);  // probe
// The engine's whole list behind the bar (CInfButtonArray::pList, after a SetState): entries (0 = none).
int ActionBarListCount();
// Scroll the engine's list to `index` and refill the 12 slots (UpdateButtons); false if not available.
bool ActionBarScroll(int index);
// The engine's right-click on list slot 11 looks up entry scroll + 22 (symbols.h kOffBarTypes): on = move the scroll
// index so it finds entry scroll + 11, off = put it back. false = another slot or no list entry there (nothing done).
bool ActionBarShiftSlot11(int slot, bool on);
int ActionBarStateId();  // the state the bar is in (+0x1FE4)
int ActionBarScrollIndex();  // how far its list is scrolled (+0x2264)
// The player's keymap binds this SDL keycode (with or without Ctrl) to something (CScreenWorld::OnKeyDown lin 4337F0
// compares the same two arrays before anything else).
bool KeymapHas(int32_t keycode, bool ctrl);
std::string ActiveFlags(int32_t id);
std::string ScanBarStrings();                    // probe: resref-like strings in the button array
// Probes: the creature's current action then its queued ones (ACTION.IDS ids, empty = none or symbols off), and its
// script timers {timer id, seconds left} (StartTimer/StartRandomTimer; symbols.h kRvaQueueList, kRvaTimerList).
std::vector<uint16_t> ActionQueue(int32_t id);
std::vector<std::pair<int, int>> ScriptTimers(int32_t id);
// ClearAI(0) that keeps the queued actions (and the running response's markers, so the same script block is not
// queued again): an AI turn that ends inside a real-time sequence (Spell; Wait; IncrementGlobal) goes on with the
// rest of it at its next turn. false = symbols off / not kept (then it was a plain ClearAI).
bool ClearAIKeepQueue(int32_t id);
// Ends the running action only (SetCurrAction(NULL_ACTION)); the queue stays: a script's Wait before its action.
bool EndCurrentAction(int32_t id);
// The queued actions taken out of a creature (its list emptied) and put back later: an attack of opportunity swings
// with an empty queue and the script sequence it had waits on (same CPtrList fields as ClearAIKeepQueue).
struct QueueStash {
  uint64_t list[5] = {};
  uint32_t mark = 0;
  uint16_t mark2 = 0;
  int32_t id = -1;
  bool held = false;
};
bool StashQueue(int32_t id, QueueStash* out);
bool RestoreQueue(QueueStash* st);  // clears what was queued meanwhile first
// The engine's CheckTimers(seconds) on a creature: its script timers run `seconds` (expired ones fire TimerExpired).
bool StepScriptTimers(int32_t id, int seconds);
// 1 = the running action is done and the engine takes the next one on its next update (sprite +0x3E8), 0 not, -1 n/a.
int CurrentActionDone(int32_t id);
bool SetHpForTest(int32_t id, int hp, int max_hp = 0);  // max_hp > 0: base max HP too          // test probe only (PSTF_SetHp)            // probe: sprite +0x3904..+0x3910 (Spell's target check)

}  // namespace pstf::engine
