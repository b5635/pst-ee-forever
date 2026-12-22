# Turn-based combat coverage plan: everything a fight touches, beyond S01-S50

`docs/SCENARIO_TEST_PLAN.md` (S01-S50) tested the **creature** scripts' queues: `tools/bcs.py audit` looked for
Wait, spell and timer patterns that a turn end would cut. This plan covers everything else a turn-based fight can meet:

- **Part 1, scripts (G1-G11).** Area, trap/info/travel regions, doors, containers, `BALDUR.BCS`, cutscenes; what
  creature scripts *start* (spawns, `ActionOverride`, game over, doors); dialogue actions; actors with an hour
  schedule; summons, area travel, rest, load, movies, freezes.
- **Part 2, engine features (G12-G22).** The action economy for every action the game uses, triggers with time or
  queue semantics, items and weapons, spells outside the player suite, lingering projectiles, states that take
  control away, class/companion/thief mechanics, player input, game options, our own toggles, sessions and robustness.

I (Claude) write each scenario or suite, run it alone, read the logs and screenshots, record the outcome here, and
fix what is broken before going on. A fix must change no observable outcome compared with real time, and gets a
toggle and a test.

**No gap, enforced.** Two inventories list everything that can act or matter during a fight:
- `python -I tools/world_scripts.py cover`: 7770 script items (blocks with a risk category, hour-scheduled actors,
  risky dialogue actions);
- `python -I tools/tbc_coverage.py cover`: 1699 engine items (actions, triggers, opcodes, spells, items, projectiles,
  states, key bindings, options, ini keys).

Each item is matched to a scenario, a suite, or an n/a reason by `docs/world_cover.tsv` / `docs/tbc_cover.tsv`.
`tests/tools/test_world_cover.py` fails when:
- an item is uncovered;
- an inventory changes (a mod);
- a scenario named in a cover file has no row here.

A class rule ("area CreateCreature -> S53-S61") is allowed only where every member runs the same engine path. Each
group says why its members share that path, and which differences (gate kind, place, EA) get a scenario of their own.

# Part 1: scripts

## Inventory (survey 2026-11-28, PST:EE 3.2.2 + PST-UB-Reloaded)

`python -I tools/world_scripts.py summary` (blocks = script blocks; risk = a category other than bookkeeping or
cosmetic):

| Owner | Blocks | Risk | What they do in a fight |
|---|---|---|---|
| area (ARE +0x94, 91 scripts) | 673 | 239 | spawns 55, companion comments via ActionOverride 7, DestroySelf of others 4, global timers 17, own timers 76, Waits 21, cutscenes 52, TeleportParty 2, ForceAIScript 11, doors 51, game over 3 |
| trap regions (+0x7C, type 0) | 177 | 127 | ForceSpell/ApplyDamage on the walker 36+11, cutscenes 35, Dialogue 18, portals with Wait+travel 22, spawns 17 |
| info regions | 4 | 3 | Dialogue([EA=2]) |
| doors (+0x80) | 20 | 16 | Dialogue 7, key doors 5, ActionOverride 1, alarms (SetGlobal) |
| containers (+0x48) | 23 | 14 | ForceSpell/ReallyForceSpell on the opener 12 |
| global (BALDUR) | 2 | 1 | Dead(FHJULL) -> Game_Over 3 |
| cutscene scripts (StartCutScene targets, 341 blocks) | 341 | 341 | run only in cutscene mode: Enemy, spawns, moves, travel, Waits |
| creature scripts (beyond the queue audit) | 4924 | 3857 | spawns 61, DestroySelf 90, ActionOverride 26, doors 40, game over 14, Kill 10, Polymorph 15, Dialogue 39, global timers 60 (the rest: S01-S50) |
| actors with an hour schedule | 90 | 90 | appear or vanish when the hour changes (Hive thugs fe001f, dwellers 01ffe0) |
| dialogue actions (10560) | 3085 risk | | Enemy/Attack 832, XP 981, travel 286, cutscene 245, Kill/Damage 217, Wait 315, StartStore 212, Join/Leave 89, spawns 23, game over 28 |

None in vanilla PST: ARE spawn points (0), rest interruptions with creatures (0), projectile traps (0). Summoning
spells: only SPIN103 Stories-Bones-Tell (op 177). `cover` lists 117 n/a items, and each line says why: entry-only
blocks gated on `Current_Area` or `_Visited` (a fight ends on area change, S106), SetPortalCursor-only blocks
(cursor state only), and BALDUR's one-time init.

## How each scenario runs

Same harness as S01-S50: `tools\scenario.ps1 -Id SNN [-Shots]` runs `tests\ingame\scenarios\SNN_*.lua` behind `lib.lua`
(header `-- scenario: save=.. env=.. timeout=..`). The held, stuck and endless invariants and the log scan apply;
exit 0 = ok, 1 = ISSUE, 2 = FAIL. Every scenario also checks, at the end:

1. **Same outcome as real time.** Variables, spawns, deaths, hostility, dialogue, cutscene, area. For anything not
   obvious, a real-time A/B run `SNNb` (same script, `[tbc] enabled=0`) records the vanilla outcome first.
2. **Held.** No combatant moves, swings or casts outside its turn. That includes creatures that join mid-fight
   (from the tick they join), and actions queued on them from outside.
3. **Ends.** The fight ends, or hands back for a dialogue, cutscene, area change or game over. Nothing is held
   afterwards (`PSTF_TbcState`, the hold flags) and no HUD of ours is left.
4. **No fault.** No `faulted`, `CRASH`, Lua error or stale pointer (a destroyed creature's id read again).

Outcome column: `-` not run; `ok`; `ISSUE: ...` (with the log line); `FIXED` (commit); `n/a: ...` (with evidence).

## Phase 0: tooling (done 2026-11-28)

Self-test: `tools\scenario.ps1 -Id P00` (Hive save 126: every probe and helper below, a spawn joining, a held queue growing,
a combatant entering the Ambush Trigger, round ticks, cutscene handback and the fight after it, a destroyed combatant;
`[tbc] cutscene_handback=0` fails it at the cutscene: the toggle check).

| Item | State |
|---|---|
| `tools/world_scripts.py` (summary, blocks, areas, dlg, cover) + `docs/world_cover.tsv` + `tests/tools/test_world_cover.py` | done |
| `lib.lua`: `S.area()`, `S.areaVar(name, v)`, `S.globalValue(name, scope)`, `S.globalTimer(name, scope[, world])`, `S.regions()`, `S.region(name)`, `S.walkInto(id, region)`, `S.openBox(id, box)` (MoveToObject + UseContainer: verified with S82), `S.spawnAt(cre, x, y, ea, script, cb)`, `S.afterRounds(n, fn)`, `S.dialogPath{speaker, dlg, replies, done}`, `S.setHour(h)` (DayNight), `S.runner()` (a creature whose queue runs now) | done (P00; openBox, dialogPath, setHour first used by S82, G9, S64) |
| Probe `PSTF_Regions([radius])` -> `id:kind:trapped:detected:name:script:x,y;..` (trap/info/travel regions with a point inside; doors and boxes with -1/-1/-) | done |
| Probe `PSTF_RegionEnter(actor, region id)` (walks to a point inside, as a ground click) | done |
| Probes `PSTF_RoundTicks()` -> last, rounds, mean; `PSTF_Clocks()` -> world ticks, real-time ticks; `PSTF_AreaRes([id])`; `PSTF_Cutscene()` | done (global timers: `S.globalTimer`, see the finding below) |
| Log `tbc: X: held, queue grew [..] (from outside its turn)` + combat.log `QUEUE ... from outside` (our AoO reactor excluded) | done |
| Log `tbc: X joins the fight (spawned at tick N)`; `tbc: X vanished (destroyed/schedule) mid-fight`; combat.log `TRAP`/`REGION` (who enters which region, script, trapped/detected, own turn or held) and `ROUND` (world ticks per round) | done |
| Log `tbc: cutscene mode on/off`, `tbc: cutscene mode: fight N hands back`, `tbc: no fight in cutscene mode (N hostiles seen)`; the rule itself (`[tbc] cutscene_handback`) | done |

## G1. Actions queued on combatants by other scripts (ActionOverride)

The engine path is the same for every owner. The owner's own action `ActionOverride(target, X)` puts X on the
target's queue (area, door, creature or dialogue alike). The target may be held, so the differences that matter
are whose turn it is and what X is: a dialogue, bookkeeping, or DestroySelf.

| Id | Save | Setup | Expected (real time) | What I check | Outcome |
|---|---|---|---|---|---|
| S51 | 000700130 Inventory Management (AR0600) | A fight with Morte in the party (Hive thugs spawned near); mid-fight `AR0600Morte_Clerks_Comment`=0, while it is a foe's turn | The area script runs `ActionOverride("Morte",StartDialog("Morte","DMORTE"))`: Morte's comment dialogue opens | Opens (at once or at Morte's turn), never lost; `queue grew` line; dialogue handback (S36 rules); the fight goes on after | - |
| S52 | 000700114 FallFromGrace Joins Party (AR0600) | Same with Grace (`AR0600Grace_Clerks_Comment`=0), set during Grace's own turn after she has moved | Same | Her turn's action is kept or spent as in real time; the dialogue opens once | - |
| S88 | 000700062 The Number of Ku Yin (AR0109) | A fight near door 0109DOOR; force it (BashDoor) on a party turn | `ActionOverride([RACE=49],SetGlobal("AR0109BD_FORCEDDOOR",1))` sets the variable | Variable = 1; nothing faults when the RACE=49 target is held, or when there is none | - |
| S68 | 000700182 Baator (AR1000); a Mortuary save (AR0201-0203) | A script replaced from outside: AR1000#4 `ChangeAIScript("ar1000ch",7)` re-run mid-fight (`Current_Area` != 1000); Mortuary `ForceAIScript("Morte","0201dmor",1)` while Morte is held | The new script runs | It runs from the creature's next own turn; the kept queue (`keep_queue`) of the old script is handled as in real time (record what the engine drops) | - |
| S117 | 000700186 Carceri Return (AR0900) / AR0500 save 088 | Creature-to-creature: 0500THOK (Thorp/Zerb/Gort) `Die()` -> `ActionOverride("Red_Abishai",IncrementGlobal(..))`; kill one mid-fight while the Abishai is a held combatant | The Abishai's counter goes up | Counter set even though its owner is held (bookkeeping is instant) | - |

## G2. Creatures created during a fight

The engine path is the same for every owner (`CreateCreature*` adds a sprite to the area). What differs is the gate
(variable, NearLocation crossed by a walker in its turn, a death, a timer), the place (inside or outside the join
radius), the EA (hostile, neutral, ally), and a script given at once (ForceAIScript).

| Id | Save | Setup | Expected | What I check | Outcome |
|---|---|---|---|---|---|
| S53 | 000700083 Got The Key (AR0403) | A fight with the thugs; mid-fight `AR0403Tenement_Alarm`=1 (AR0403#6) | SDThug1/2/4/6 spawn far off, walk in, join on arrival; the variable goes to 2 | `joins the fight (spawned)`; no swing before its first turn; one spawn set | ok 2026-11-28 (`S53_tenement_alarm.lua`, A/B `S53b`): alarm 1 -> 2 in 19 ticks, 4 creatures appear once at the script's points (EA 128; Help from the fighting thugs turns 2-3 of them 255, real time the same); none comes or joins in 1800 ticks, in real time none moves either (they never See the party 520-2250 px off). ISSUE found and fixed: thugs out of feet whose script re-queued its chase (MoveToObject, no path) stood until the 188-tick turn cap, 9 s each (`[tbc] stranded_end`, unit test; turns now 50-70 ticks) |
| S54 | 000700073 Found the Bronze Sphere (AR1700) | Fight a ghoul; the walker whose turn it is reaches (1717,1273) (AR1700 NearLocation blocks) | GhoulM01-03 appear around the walker in its turn | Spawns held from the tick they appear (inside the radius); first turn next round; the walker's turn not cut | ok 2026-11-28 (`S54_ghoul_spawn_walk.lua`, lib `S.walkSpawn`): TNO walks onto the point in his turn (ends 6 px from it, 58 ticks), GhoulM01-04 appear in that turn (EA 128), turn hostile on the foe's Help and join 155-409 ticks later, never in their own turn; bit 2 set. NearLocation's 4th int is a range (16 here; `bcs.py` now prints it) |
| S55 | 000700069 On to Dead Nations (AR1400) | A fight running; walk to (964,1093) | A Varg pack (5+) spawns next to the party | As S54, many at once; frame time | ok 2026-11-28 (`S55_varg_spawn_walk.lua`; save 069 has no creature: the foe is a spawned Varg): range 21, 7 Vargs appear in TNO's walk turn (EA 255), 5 join at once, 2 within 37 ticks, all held; his walk goes on to the point (2.1 ft left); 11-combatant turns 66-99 ticks |
| S56 | 000700061 Cleared Trash Warrens (AR0108) | Mid-fight `AR0108Trash_Warren_Spawn`=1 (AR0108#4: spawns with `Wait(2)` between) | Every spawn of the response happens | Spawn count = the script's; the area's Waits run while combatants are held | ok 2026-11-28 (`S56_trash_warren_spawn.lua`, A/B `S56b`, lib `S.varSpawn`): 7 spawns at +17/+77/+137/+197 ticks, real time +16/+76/+136/+196: the area's Waits are not held; EA 128 -> 255, they stay at the warren (party ~1600 px off) in both |
| S57 | 000700027 Cleared Entrance (AR0208) | Spawn STRAHAN hostile, kill him mid-fight | `Dead(Strahan)` -> GSpirit spawns once (bit 2) | Spawn after the death, its side by EA | ok 2026-11-28 (`S57_strahan_spirit.lua`): STRAHAN spawned hostile, 20 damage at 1 HP (op 12) mid-fight; GSpirit appears 24 ticks later, once (EA 128, not pulled in), bit 2 set, the fight ends |
| S58 | 000700091 Got the Grimoire (AR0508) | `BitClear 0508_Status 1`, `Mantuok_Dead_KAPUTZ`=0 mid-fight (AR0508#3: CreateCreature + ForceAIScript "0508mant") | Mantuok appears with his script | His first action comes in his own turn, with his forced script | FIXED 2026-11-28 (`S58_mantuok_forced_script.lua`): Mantuok appears once (neutral, 0508mant: See -> FaceObject); targeted by an order the party AI replaced at once, he joined on the hostile side and was then ordered to attack the party every turn (`idle on its turn: ordered Attack(Player1)`), which real time never does. Now a neutral whose script chose nothing stands (`[tbc] neutral_stands`, census.h `NudgeAllowed`, unit test; log `a neutral (EA 128) whose script chose nothing: it stands`); tbc_neutral.lua still ok |
| S59 | 000700136 Spoke to Splinter (AR0601) | Mid-fight `GLOBALThorncombe`=4 / `Eli`=4 (AR0601 arrivals) | A neutral plot NPC arrives | A neutral spawn is not pulled into the fight; it walks in real time | ok 2026-11-28 (`S59_thorncombe_arrives.lua`): Lady Thorncombe appears 103 ticks after Thorncombe=4 (Lady_Arrived 1), ~250 px from the fight; EA 128, side 0 throughout, walks up to the protagonist (MoveToPoint) while the fight runs |
| S60 | 000700130 (AR0600) | Mid-fight `SetGlobalTimer("0600_Dilg","AR0600",10)` + `BitSet 0600_Status 8` (AR0600#14-16) | Dilignc + HBDYGrd spawn when it ends; door ar0600d4 opens, `Wait(1)`, closes | Spawn and door as in real time; the door closing does not trap a walker (paths: S69) | ok 2026-11-28 (`S60_dilignc_timer.lua`, A/B `S60b`): Dilignc + HBDYGrd appear once (EA 128, walk off), bit 8 cleared; real time 36 ticks after the bits, turn-based 72 (the timer action runs on a far non-combatant's slower AI). Engine fact: PST's SetGlobalTimer stores real clock + 15 s per unit but GlobalTimerExpired compares the world clock, so in this save (world 1.65M > real 1.61M) a 10 s timer expires at once, vanilla too |
| S61 | 000700130 (AR0600) | Rail rushers (AR0600#17-..: area `StartTimer(3..10,30)` + TimeOfDay) during a long fight | One wave per timer as in real time | The area's own timers count on world time; rushers join or pass by EA | ok 2026-11-28 (`S61_rail_rushers.lua` / `S61b`): 4000 ticks with a fight and without: one rusher each, at the same tick (3970), EA 128, not pulled in, walks (56 / 117 px by the end) |
| S80 | 000000126 Hive test save (AR0400) | `AR0400Know_Ambush`=1, a fight running; the walker enters "Ambush Trigger" (0400ABSH, HarmlessEntered) | Damthug1.. spawn | Trap-region spawn: same checks as S54. Also 1405DOOR (grave robber, SinisterPoof) by the same path | ok 2026-11-28 (`S80_hive_ambush_region.lua`, `S.walkSpawn{region=..}`, walks on over several turns): TNO enters Ambush Trigger in his 2nd walk turn (combat.log `TRAP ... in its own turn`), Damthug1-3 appear in that turn (EA 255), join at once, held; Know_Ambush = 2; his walk goes on to the point (9 px) |
| S118 | 000700104 Coaxmetal (AR0501) | Coaxmetal hostile; let its own script create IGARM (`CreateCreatureImpassable`) | The arm joins; its sparks (`ForceSpellRESNoFeedback`) resolve on its turn | Impassable creature in path previews and smart paths; S41 was thin here | ok 2026-11-28 (`S118_coaxmetal_arm.lua`, A/B `S118b`): resetting localsarm creates no new arm in real time either (the save's bdemc10 stands); the spark block (`globaligspark` 1 -> 0) runs 29 ticks later in real time, in Coaxmetal's own turn turn-based (105-201 ticks: a held creature's script runs at its turn); no stuck walker |

## G3. World time: global and area timers, TimeOfDay, against rounds

A round with N combatants takes about N x 51 ticks of world time (`docs/TBC_RESEARCH.md`). Global timers, area
timers, area Waits and the hour run on world time. Each round of a long fight therefore lets more script time pass
than real time would. This is exact by the clock, but may be a playability issue.

| Id | Save | Setup | Expected | What I check | Outcome |
|---|---|---|---|---|---|
| S114 | 000700083, 000000200, 000000126 | `PSTF_RoundTicks()` in the S53, S48 and S54 fights | - | Mean world ticks per round for 5, 8 and 14 combatants: recorded here | partial: S53 5 combatants 202 ticks (round 1), 13 combatants 614 ticks (round 2, many walking up: ~47 per combatant) |
| S62 | 000700186 Carceri Return (AR0900) | Mid-fight `AR0900Thug_Dead`=3 (AR0900#13: IncrementGlobal, `Wait(2)`, SetGlobal) | Both steps happen, 2 s of world time apart | Area-script Waits are never held | - |
| S64 | 000000126 Hive (AR0400) | `S.setHour(4)` at minute 55, then a fight across the hour (AR0400 RKCHSR/ADYZOEL `TimeOfDay` spawns) | The night/day spawns appear when the hour changes | Spawn while a fight runs: G2 checks | - |
| S103 | 000000126 Hive (AR0400) | Fight the Hive thugs (THUGB1A-D, schedule fe001f = 17:00-04:59) from 04:50 until past 05:00 | At 05:00 the engine removes them from the area | The fight drops them (`vanished`), no stale id, the HUD card goes, and the fight ends if no foe is left. Dwellers (01ffe0) appear at 05:00 and are not pulled in | - |

**Decision for the user** once S114/S60/S61/S103 are measured. I won't change this on my own:
- **A. Keep it.** World time is the truth, and it matches `[tbc] script_timers` for creature timers.
- **B. Pace world time per round.** Global and area timers and the hour advance one ROUND_LENGTH per round, so a
  timer sees less than the wall clock. Toggle `[tbc] world_round_clock`.

## G4. Deaths, destruction and game over watched by other scripts

| Id | Save | Setup | Expected | What I check | Outcome |
|---|---|---|---|---|---|
| S63 | 000700077 Killed Many-As-One (AR1600) | Spawn Mantuok (1600mant) hostile, kill him mid-fight | AR1600#10: `ActionOverride("Mantuok",DestroySelf())`, the corpse goes | The director drops the id, no stale pointer (`Plausible`), the card goes | - |
| S65 | 000700181 Spoke To Fjull (AR1101); 000700204 (AR1204) | Make Fjull hostile and kill him: BALDUR `Game_Over`=3. AR1204: `Quit_Game`=1 mid-fight (`QuitGame(1,3)`). AR0110 Pharod death: same Game_Over path | The engine's game-over sequence | The variable is set and the fight is over before the game-over screen; no fault on the way out (the run stops at the screen) | - |

## G5. Cutscenes and movies while a fight runs

Every cutscene starts with `StartCutSceneMode` (area, trap, dialogue, creature). After that the cutscene scripts
(341 blocks) drive creatures with `CutSceneId`. Two rules: a running fight hands back at once, and no fight starts
or holds a creature while cutscene mode is on. Hostiles made during the cutscene start their fight after
`EndCutSceneMode`.

| Id | Save | Setup | Expected | What I check | Outcome |
|---|---|---|---|---|---|
| S66 | 000000126 Hive (AR0400) | Fight the thugs, then `GLOBALDamsel_Ambush`=1 (AR0400#12 -> cutscene 0400cut2) | The cutscene plays; its Damsel turns Enemy and runs off (0400CT2B), the thugs spawn (0400CUT2) | The fight hands back at StartCutSceneMode; cutscene movement is not held; afterwards a new fight starts with the ambushers | ok 2026-11-28 (`S66_damsel_cutscene.lua`): Damsel_Ambush = 1 mid-fight, cutscene mode 19 ticks later with the fight already handed back; Player1 walks in the cutscene; Damthug1-3 created inside it; cutscene mode off after 884 ticks and a new 11-combatant fight with the ambushers 2 ticks later |
| S92 | 000700196 First Companion (AR1201) | Trigger the Ignus shadow cutscene (1201CI13 -> CI14: `Enemy()` inside cutscene mode) | Cutscene, then the companion fight | `no fight in cutscene mode`; the fight starts after EndCutSceneMode and the shadow gets turns | - |
| S76 | 000700162 Spoke To Ravel (AR0610); 000700204 (AR1204) | A party walker enters a cutscene trigger region (0610ICT1) during a fight; AR1204: 1204TRIG (cutscene + spawn) | Cutscene plays | As S66, triggered by a walker in its own turn | ok 2026-11-28 (`S76_cutscene_region.lua`): TNO enters Cutscene Trigger 1 in his walk turn: cutscene mode on, the fight handed back the same tick; the cutscene spawns 2 Trigits (EA 255); mode off after 108 ticks, a 11-combatant fight 2 ticks later. 1204TRIG not run: the same region-cutscene path |
| S71 | 000000126 | `Disable Movies`=0 for this run only (restore after); mid-fight `StartMovie("Carceri")` from Lua | The movie plays, the fight goes on or ends | No stuck turn or fault after the movie screen; held state survives the screen switch | - |

## G6. Area travel and teleport during a fight

| Id | Save | Setup | Expected | What I check | Outcome |
|---|---|---|---|---|---|
| S106 | 000000126 | A party member walks into a travel region on its turn with foes near (the Hive exits) | The engine's rule: travel refused with foes near, or the party moves | Fight over on the area change; in the new area nobody is held, no HUD; the new area's entry blocks run (the basis of the entry-only n/a) | ok 2026-11-28 through the click path (`S106_travel_region.lua` / `S106b`, the region's own OnActionButton): the click on to0402 walks TNO there over two turns and the party travels to AR0402 with the thug near (real time: the same, at once); the area change ends the fight, 60 ticks later nothing is held (`idle`), no fight in AR0402 |
| S107 | 000000126 | Withdraw (maneuver) into a travel region | Same | Same, with the withdraw walk | - |
| S67 | 000700162 (AR0610) | Mid-fight `GLOBALRavel_Curst_Portal`=2 (AR0610#0 TeleportParty AR0700) | The party lands in Curst | Same checks as S106 | ok 2026-11-28 (`S67_teleport_party.lua`): Ravel_Curst_Portal = 2 mid-fight, TeleportParty lands the party in AR0700 433 ticks later; 60 ticks after: `idle`, no combatants; TNO walks 103 px when ordered (not held) |
| S78 | 000700181 (AR1101) or a save in AR1900/AR1800 | A walker enters a portal region with `Wait` then travel (1900PRT*, 1100PRT2) during a fight | The portal sequence runs | The region's Wait is not held; the area change ends the fight | - |
| S79 | 000000126 | A hostile walks into a travel region in its turn (EscapeArea-like exit) | It leaves the area | `leaves the fight (left the area)` (S34 rules) | - |

## G7. Trap regions crossed during a turn

The engine path is the same for all of them. The region runs its own script on `Entered`; `ForceSpell([EA=2], N)`
casts from the region at the walker. Differences: spell vs damage, a Wait first, a non-party walker, a detected trap.

| Id | Save | Setup | Expected | What I check | Outcome |
|---|---|---|---|---|---|
| S72 | 000700083 (AR0403) | A fight next to trap1..4 (0403TRAP: ForceSpell 2001, 2003); the walker's path crosses one | Both spells hit the walker, once | combat.log `TRAP`; projectile lands within its flight time (a region is never a combatant); the walker's turn ends; one trigger | ok 2026-11-28 (`S72_tenement_traps.lua`, A/B `S72b`; the save passed the traps: `PSTF_SetTrap` arms trap1): TNO walks in on his turn (`TRAP ... trapped 1 ... in its own turn`), the trap goes off once (trapped -> 0), its projectile (T_FBLD02) flies at once and lands 1d4 on him just after his turn ended; real time the same trap fires and (that run) hurt nobody |
| S73 | 000700162 (AR0610) | The S01 Ravel fight with maze traps (0610TRAP, 2202) between the party and her | Traps go off on the way | As S72, inside a boss fight with spell steps | ok 2026-11-28 (`S73_ravel_maze_traps.lua` / `S73b`, lib `S.trapTurn`): RAVEL (0610RAVL) spawned hostile, 13 combatants; TNO walks into Trap1 on his turn, Black-Barbed Curse 4 damage +88 ticks (real time +80) |
| S74 | 000700178 Prison Exploration (AR0702) | Spike, acid, frisbee and missile traps (0702SPIK/ACID/FRIZ/ARRW) | Same | Damage, combat text, death on a trap mid-turn (S113) | ok 2026-11-28 (`S74_prison_traps.lua`, A/B `S74b` sweep + `S74c` same layout; save 176: in 178 the traps were sprung and an armed word alone fires them with no spell): Spike Trap 1 goes off in TNO's walk turn, 3-6 damage lands +5..11 ticks later when it lands at all: 2 of 4 runs turn-based, 1 of 4 real time (vanilla randomness). Real time 176: Missile/Frisbee/Spike hurt 1-22, Acid Trap 1 never (it casts nothing in either save) |
| S75 | 000700196 (AR1201) | 1201TRAP (Wait, then the cast) | Same | The region's Wait runs on world time while the walker waits for its turn | ok 2026-11-28 (`S75_trap_wait.lua` / `S75b` real time, same layout): Trap1 goes off in TNO's walk turn; Wait(1) then Blacksphere (ReallyForceSpell level 7): 8 damage +188 ticks turn-based, +212 real time; the region is never held |
| S81 | 000700083 (AR0403) | A hostile walks over trap1 in its turn | `Entered([EA=2])` does not fire for it (vanilla) | Record vanilla; nothing for non-party walkers | ok 2026-11-28 (`S81_hostile_on_trap.lua`, walkSpawn `walker`): the thug crosses armed trap1 in its turn (combat.log TRAP line), the trap stays armed |
| S91 | 000700083 (AR0403) | Detect a trap (flag), order a walk whose line crosses it, `smart_paths` on and off | Our detour is no worse than the engine path | Record what the engine does; a detour onto a detected trap that the engine path avoids = ISSUE | ok 2026-11-28 (`S91_detected_trap_path.lua`, `S91b` PSTF_SmartPath(0), `S91c` real time): a straight walk across armed+detected trap1 crosses it (it goes off) in all three: the engine's path does not avoid detected traps, and ours is the same |
| S113 | 000700178 (AR0702) | A party member with 1 HP walks over a damage trap in its turn | Dies on the trap | `leaves the fight (dead)`; the order goes on (S47) | ok 2026-11-28 (`S113_dies_on_trap.lua`, A/B `S113b`): Acid Trap 1 casts nothing in vanilla either, so its hit is stood in for by 20 damage (op 12) the tick Annah (1 HP) stands in it: she dies inside her walk turn, leaves the fight, 11 more turns follow |
| S77 | 000700070 Spoke with Hargrimm (AR1500); 000700097 Inside the Foundry (AR0502) | A walker enters a dialogue region (1500LIPS, 0502FORG info region) during a fight | The region's Dialogue([EA=2]) opens | Dialogue from a region object: handback, then the fight goes on | ok 2026-11-28 (`S77_region_dialogue.lua`, AR1500 DN_Portal Dialog Trigger with Alcove_Portal 1): TNO walks in on his turn, the dialogue opens mid-walk, the driver picks the way out, 9 more turns follow (S0610 rules: the fight waits for the dialogue, then goes on). 0502FORG not run: same region-dialogue path |

## G8. Containers and doors during a fight

| Id | Save | Setup | Expected | What I check | Outcome |
|---|---|---|---|---|---|
| S82 | 000700083 (AR0403) | On a party turn, open 0403BOX (ForceSpell 2003; DestroyPartyItem) | Trap spell on the opener; container screen | The turn's action is spent as in real time (record it); the container screen keeps the fight like the inventory | ok 2026-11-28 through G19's click path (`S82_crate_trap.lua` / `S82b`, lib `S.boxTurn{click = true}`: the crate's own OnActionButton, `PSTF_ClickObject`, then Escape closes the panel): the trap goes off in TNO's turn (UseContainer, action 112), its spinning blades hit him 59 ticks later in the same turn (real time: 105 ticks, the panel pauses the world in both modes); the turn stays open with movement left until End Turn (action used); the fight goes on. Before (script `UseContainer`): nothing opened in either mode |
| S83 | 000700061 (AR0108) | 0108TRP2/3 (ForceSpell 2009/2008) | Same | Same | ok 2026-11-28 (`S83_warrens_box_trap.lua` / `S83b`, click path): Container 4's SPWI009 lands on the opener +50 ticks in his turn (real time +51); the box check now counts the opener's HP only (a thug's swing at Dak'kon was read as trap damage once) |
| S84 | 000700188 All Party Levelled Up (AR0901) | 0901TRP1-3 (ForceSpell 2009/2004, `ReallyForceSpell(..,2501,9)`) | Same | Same, with a caster-level spell | not run: save 000700188 loads inside a 12-combatant fight with the party 1500 px from Container 3; the held party cannot be placed and the walker stalls at 1528,1242 in 9 turns (no trap, no fault). Needs an AR0901 save with the party beside the container |
| S90 | 000000126 | A locked door/box with `[locks] rolls` mid-fight | Roll panel (world paused), then the engine's own action | The lock wait inside a turn: no stuck turn; the turn ends after the attempt | - |
| S85 | 000700077 (AR1600) | Open 1600DOOR mid-fight (`Guards_Angry`=1; FailedToOpen -> Dialogue) | Guards turn hostile and join; the failed-open dialogue opens | Joiners (S27 rules); door dialogue handback | - |
| S86 | 000700070 (AR1500) | Open 1500DOOR mid-fight | `AR1500Undead_Alert`=1, the undead come | Joiners | - |
| S87 | 000000126 Hive (AR0400) | 0400DOOR `Dialogue([EA=2])` while a fight runs | The dialogue opens | Door-object dialogue handback | ok 2026-11-28 through the click path (`S87_hive_door_dialogue.lua` / `S87b`, `S.doorTurn{click = true}`): a click on the locked ar0400d1 in TNO's turn raises FailedToOpen and the door's dialogue opens in that turn (tick 105; real time: tick 182), is stepped closed, 32 turns follow |
| S89 | 000700083 (AR0403) | Key doors 0403DOOR/DOR2 (DestroyPartyItem + SetDoorLocked) opened in a turn | As real time | Key taken once; door state | same in both modes 2026-11-28 (click path): a click opens unlocked ar403d15, its HarmlessOpened block does not lock it again in either mode (S89b identical); nothing turn-based to fix |
| S69 | 000700062 (AR0109); 000000126 | AR0109#2 `SetDoorLocked; OpenDoor` mid-fight; a party walk through a closed door; a door closed (CloseDoor) on a walker's path mid-walk | Doors and walks as in real time | Search map and our smart-path footprint cache follow the door; no stuck walker at the door (`WALK`, stuck report) | - |
| S120 | 000700136 (AR0601) | Jumble (0601JUMB#15) or Montagu (0601MONT) opens a door in its own script while a fight runs | The door opens | A creature-opened door: same checks as S69 | - |

## G9. Dialogue actions from a dialogue opened mid-fight

All 3085 risky dialogue actions run the same engine path. The dialogue ends, and its actions go on the speaker's
queue (or the target of an action inside it). S36-S40 showed that a dialogue can open mid-fight. Each scenario
opens a real DLG with a combatant as speaker (`S.dialogPath`) and clicks to a node with that action kind. The route
is found with `tools/dlg_checks.py dump DLG` when the scenario is written.

| Id | Save | DLG / action (example) | Expected | What I check | Outcome |
|---|---|---|---|---|---|
| S93 | 000700061 (AR0108) | DBISH a20 `Enemy(); Help(); Attack(Protagonist)` | The speaker turns hostile, Help brings its team | Joins on the right side; Help joiners; its Attack in its own turn | - |
| S94 | 000700080 Need to Speak to Dakkon (AR0400) | DANNAH a269 `LeaveParty(); Enemy(); Attack(Protagonist)` (Annah turns on the party) | Annah leaves the party and attacks | A party member changes sides mid-fight: slots, HUD, 8-party arrays, turn order | - |
| S95 | 000000126 Hive | DBARKING a24 (ApplySpell + XP) and any `AddexperienceParty` node; area/creature XP blocks | XP mid-fight; the Level Up button shows | No level change until the button (PST); HP and the hover card right | - |
| S96 | 000700130 (AR0600) | DAELWYN a11 `Kill(Protagonist)`; DFORGE `Damage(Protagonist,LOWER,10)` | TNO dies / takes damage | The death path from a dialogue (S46 rules) | - |
| S97 | 000000126 | DGHIVERM `EscapeArea()`; CUBE a9 `TeleportParty` | The speaker leaves; the party travels | Speaker leaves the fight; area change ends it (S106) | - |
| S98 | 000700195 In The Fortress (AR1200) | DDEIONS a37 `StartCutSceneMode(); StartCutSceneEx(..)`; BLADEIM a0 `StartMovie`+Game_Over | Cutscene / movie / game over | Handback (G5) | - |
| S99 | 000700136 (AR0601) | DJOLMI a11 `FadeToColor; Wait(3); FadeFromColor` with Jolmi a held combatant | The fade goes out and back | The screen never stays black because the speaker's Wait is held | - |
| S100 | 000000126 Hive | A merchant's `StartStore` (D300MER1 family) mid-fight | The store screen opens | Fight kept across the screen (like the inventory); nothing acts while it is open | - |
| S101 | 000700202 Spoke With Practical One (AR1203) | DINCAR2 a1 `Polymorph; SmallWait; Enemy; Attack`; spawn (DMONJUG `CreateCreatureAtFeet`); DADAHN a1 `DestroySelf`; ApplySpell (DJUMBLE) | As real time | Polymorph card/name, spawn joins, destroyed speaker drops out | - |
| S102 | 000700130 (AR0600) | DABLE a15 `SetGlobalTimerRandom`; a door or portal action (D610POR1) | As real time | Timer set; door/cursor | - |

## G10. Summons, allies, companions

| Id | Save | Setup | Expected | What I check | Outcome |
|---|---|---|---|---|---|
| S105 | 000000200 PSTF-8-Party | Mid-fight `CreateCreature` of a thug with EA ALLY (4), one with FAMILIAR, next to the 8-member party | It joins the party side with its own turns and card; party AI leaves it to its script | `PSTF_Side`, turns, card, 8 + 1 cards | - |
| S115 | 000000200 | The S105 ally is destroyed in its own turn and in another's | It leaves; the order goes on | Like S47 | - |
| S112 | 000700130 / save with Morte+Annah | A companion's own script opens a banter (`Dialogue(Player1)`) while it is held (find with `bcs.py who MORTE`, `grep Dialogue`) | Opens at its turn or at once; never lost | As S51 | - |

## G11. Rest, save, load, menus during a fight

| Id | Save | Setup | Expected | What I check | Outcome |
|---|---|---|---|---|---|
| S108 | 000000126 | Rest mid-fight (button and `RestParty()`) | Refused with foes near (`CanRestParty`) | No fault; the fight goes on | ok 2026-11-28 (`S108_rest_mid_fight.lua` / `S108b`): the Rest button's own action (UI.MENU `OnRestButtonClick`) mid-fight answers "It is too dangerous to rest here." in a paused box in both modes; Return closes it; no rest (HP 20 -> 20), the fight goes on (4 turns). A scripted `RestParty()` rests even with a foe near, in real time too (no CanRestParty check): not a test of the rule |
| S109 | 000000126 | Load a save from the menu mid-fight (the same one, then another) | The new game has no fight, nobody held, no HUD of ours | Hold hooks (ProcessAI, ProcessPendingTriggers) and the director reset; a new fight starts normally | ok 2026-11-28 (`S109_load_mid_fight.lua`, `loadScreen:LoadGame` during the thug's turn): log `fight 1 over (area changed)`, after the load `idle`, no combatants, TNO walks 125 px when ordered; the thug made hostile again starts fight 2 in 15 ticks and its turns run. Another save not loaded yet |
| S110 | 000000126 | Main menu mid-fight, then Continue | As S109 | As S109 | - |
| S111 | 000000126 | The world map button / travel screen mid-fight | Refused or allowed as in real time | No fault, the fight goes on or ends cleanly | - |
| S116 | 000000126 | Container, store (S100), inventory and journal screens while an enemy is acting | Nothing acts while a screen is open; the turn resumes after | Held invariant across screens (tbc_apr covers the inventory only) | - |

# Part 2: engine features beyond scripts

Inventory: `python -I tools/tbc_coverage.py summary` (2026-11-28). It lists:

- 159 actions used by any script or dialogue, each with its economy class read from `src/modules/tbc/economy.h`;
- 80 triggers;
- 131 effect opcodes in SPL/ITM/EFF;
- 168 spells with an ability header, by origin (93 player, 22 innate, 53 creature/script/item/other);
- 703 item abilities (463 magic, 227 melee, 12 ranged, 1 launcher);
- 20 area projectiles;
- 42 STATE bits;
- 155 key bindings (BGEE.LUA `keybindings`);
- 112 Baldur.lua options;
- 129 of our ini keys.

`tools/tbc_coverage.py cover` matches each item to `docs/tbc_cover.tsv` (1699 items, 0 uncovered).

## G12. Action economy: every action the game uses has a deliberate class

`economy.h` decides what costs the turn's one action. 110 used actions fall through to "the turn's action"
(`class=turn`). 89 of them are **INSTANT.IDS** actions, which take no time in real time. Examples: SinisterPoof,
SendTrigger, Shout, MoraleDec, ApplySpell, Kill, Damage, FullHeal, OpenDoor/CloseDoor, CreateCreatureImpassable/AtFeet,
GiveItemCreate, SetDialog, FadeToColor, ForceAttack, CutSceneId, JoinParty, TeleportParty, StartStore,
AddexperienceParty. An AI response such as `SinisterPoof(..); Attack(..)` may therefore lose its attack in that turn.

Two more lists have no class at all:
- walking actions missing from `IsMoveAction`: RunToPoint (118 uses), RunToObject, RunningAttack, RunToSavedPlace;
- timed cosmetic actions: RandomFace (180 uses), Recoil, StaticSequence, PlaySequenceTimed, SetRenderable.

| Id | What | Expected | What I check | Outcome |
|---|---|---|---|---|
| S122 | Unit test `test_economy_table`: a generated table of every used action id with its decided class (one decision per instant action, recorded below: free = bookkeeping, turn = a real act such as ForceAttack). Then an AI scenario (Hive, save 126) runs `X; Attack(Player1)` for each instant action in one turn | As in real time: the instant action, then the attack in the same turn | The attack lands in that turn for every free one; the table fails on a new unclassified action (a mod) | ok 2026-11-28: unit `tbc economy table` (159 actions: 125 free, 11 move, 11 idle, 7 turn, 3 cast, 2 forced, 0 undecided; every free one leaves the Attack its turn, party and AI); in game `tests\ingame\tbc_instant.lua` (10 instants, Attack took the action each turn). Engine fact: queued instants resolve inside ProcessPendingTriggers (`CGameSprite::ResolveInstants`, lin 56FC10 / win 14043B250, loops DoAction while the action is instant), so an instant is never the current action when the economy samples, even after a timed lead action: `instant_free=0` passes in game too; the unit table is the guard |
| S123 | RunToPoint/RunToObject/RunningAttack/RunToSavedPlace by an AI and by the party (Always Run); RandomFace, Recoil, StaticSequence, PlaySequenceTimed, SetRenderable, WaitSync, PlaySoundThroughVoice, JumpToPoint, ApplyDamage, StartDialog | A run spends movement (run scale), not the action; timed cosmetic ones cost nothing | combat.log ACTION/MOVE lines per action; the economy table | FIXED 2026-11-28: `tests\ingame\tbc_run.lua` (party RunToPoint 10.0 ft run = 10.0 ft spent, action free; party Recoil free; AI RunToPoint/RunToObject + Attack, Recoil + Attack, PlaySequenceTimed + Attack: the Attack takes the action; RunningAttack takes it and its run spends feet). ISSUE found and fixed: a timed cosmetic after any movement ended an AI turn on the idle rule (Recoil after a 1 ft jump: `ends turn: nothing to do`, its Attack waited a turn); now busy while it plays, 2 s at most (`IsTimedCosmetic`, `kCosmeticTicks`, unit test). `instant_free=0` fails the suite: the toggle check. Noted: the directed AI's Run maneuver (path longer than its feet) spends the action, so a RunningAttack in that turn waits (by design) |

Economy decisions (S122, 2026-11-28; `src/modules/tbc/economy.h`, table `tests/unit/economy_table.h` from
`python -I tools/tbc_coverage.py economy`; toggle `[tbc] instant_free`, combat.log `ACTION ... (instant/cosmetic: not
the turn's action)`):

| Actions | Class | Why |
|---|---|---|
| The 88 INSTANT.IDS actions other than ForceAttack (rewards, party items/gold, journal, text, fades, cursor, sounds, view, dither, explore, doors, spawns, SinisterPoof, SendTrigger, Shout, morale, dialog/talk counters, SavePlace, Kill, Damage, ApplySpell, FullHeal, cutscene mode, StartStore, TeleportParty, Join/LeaveParty, StartMovie, QuitGame, SaveGame) | free (`IsInstantFree`) | instant in real time: "X; Attack" attacks in the same AI update. Kill/Damage/ApplySpell are plot effects with no swing or cast; the screen-leaving ones hand the fight back (G5/G6/G11) |
| ForceAttack | turn | one real swing |
| RunToPoint, RunToObject, RunToSavedPlace | move | walks at run speed; S123 checks the run feet |
| RunningAttack | turn | runs up (movement), then the attack round, as Attack |
| RandomFace | idle + wait | ambient idling like RandomTurn: an AI is nudged / its lead wait skipped |
| Recoil, StaticSequence, PlaySequenceTimed, SetRenderable, WaitSync, PlaySoundThroughVoice, zoom (3), ShowFirstTimeHelp, SetNoOneOnTrigger, StartCutScenePST, JumpToPoint, ApplyDamage | free | timed cosmetics / cutscene plumbing / a jump / a damage effect: no attack, no cast |
| Attack, Dialogue, StartDialog, UseItem, ProtectObject | turn (`IsTurnAction`) | a swing, a talk, an item use, a guard order |

A new action (a mod) has class `undecided`: `tbc_coverage.py cover` leaves it uncovered and the unit test fails.

## G13. Triggers whose meaning depends on time or the queue

| Id | Trigger | Setup | Expected | What I check | Outcome |
|---|---|---|---|---|---|
| S124 | ActionListEmpty (12 uses) | A creature whose block reads `ActionListEmpty()` while `keep_queue` keeps actions across turns | Fires when it would in real time | A kept queue does not make it never-empty (script stalls) or always-empty | - |
| S125 | PartyScriptsActive (12) + the Toggle AI key | Party AI on/off during a fight | Companion scripts gated on it behave as in real time | Our party-AI handling in turns does not change what scripts read | - |
| S126 | Trigger/NextTriggerObject (SendTrigger 85 uses), Heard/Shout, ReceivedOrder, Help | The AR0605 bar patrons (0605DOL*/ECC* SendTrigger chains) and a Shout during a fight; receivers held | Delivered once, acted on in the receiver's turn | Pending triggers kept, not lost or doubled (ProcessPendingTriggers hold) | - |
| S127 | RandomNum | A creature with a `RandomNum` block, held across rounds | Its choices are spread as in real time | Script passes per round vs real time (log the evaluations) | - |
| S128 | NearSavedLocationPST (199 uses), SavePlace/ReturnToSavedPlace | A patroller pulled into a fight, then the fight ends | It walks back to its saved place | No stuck return walk; no new fight started by the return | - |

## G14. Items and weapons (703 abilities; 70 opcodes outside the spell suite)

The spell suite covers player spells only. `list opcode suite=0` shows 70 opcodes found only in items, weapons, innates
or creature spells. Examples: op 146/147/148 cast spell (99/83/40 uses), op 319 item usability (102), op 54 THAC0
(143), op 101 immunity, op 98 regeneration, the tattoos' thieving ops 90-92/104.

| Id | Suite | What | What I check | Outcome |
|---|---|---|---|---|
| S130 | Item suite (`tools\item_suite.ps1`, generated `tests/unit/item_table.h`, like the spell suite) | Every usable magic ability (463: potions, charms, scrolls, wands, eyes, teeth) used once in a fight by a party member | The use is the turn's action; charges; effects on the round clock (on in the use turn, decaying per owner turn); spells cast by op 146/148 land in the user's turn; every opcode met is applied (asserted) | ok 2026-11-29 (`S130_items.lua`, 463 abilities in two runs: ACID .. EYEKALEM, then the rest by `-Only`): every use was the turn's action and every turn ended, no fault. Long turns are the designed spell holds only: Celestial Host scrolls (cinematic cap, both headers ~900 frames), Elysium's Fires (`spell hold cap` at 300 ticks), Abyssal Fury (871 frames, ended), Rune of Torment (speed 9, its 4-round cap), Shackles of Light (Chain Lightning Storm, bolts fly ~260 ticks, ended). Driver fixes: an item that kills the foe outright (Stinky Chocolate C_2501: -3000 HP) left a dead foe that `SetHp` kept 'alive' and no fight ever started again (first run stalled at item 174 for 50 min): now a dead foe (STATE_DEAD 0x800) is replaced by a spawned Hive thug between fights, and 6 tries with no fight are an ISSUE (`no fight at tick N` notes say why); stall limit 900 frames (the spell hold cap is 300 world ticks, ~2 frames each) |
| S131 | Equip suite | Equipped effects (timing 2) of every wearable item: equip and unequip during a turn | Cost of an equip on a turn (vanilla: none; our rule decided here); stats change at once | FIXED 2026-11-29 (`S131_equip.lua`, 151 wearables; real-time A/B `S131b`): every equipped effect applies at once in the turn (97 change a read stat) and goes when the item comes off. ISSUE found and fixed: every equip spent the party member's action (XEquipItem had no economy class: no game script uses it); now EquipItem/XEquipItem/DestroyItem are free like the inventory screen's equip (economy.h, unit test). Driver fixes: the base is read 5 ticks into the turn (the turn start's effect step lands a tick later: a knock-down's AC came out as the item's), and an item equipped into an occupied slot is reported as `displaced` (the worn one's equipped effects go and do not come back: Annah's ring under Adahn's Ring, her tattoo under the Tattoo of Annah). Vanilla, real time too: the very first equip after a load recomputes the Nameless One's AC (+1 that stays) |
| S132 | Weapon suite | Every weapon ability (227 melee, 12 ranged, 1 launcher) used once at a target in a fight | APR per weapon (tbc_apr rules); on-hit effects (poison, drain, op 7/25/54) on the round clock; ammo; weapon speed | ok 2026-11-29 (`S132_weapons.lua`, 240 abilities; `-Only RES` = every party member uses it once): each one was the turn's action and every turn ended. One long turn: Ignus' thrown Ice Knife (BDIKNIFE, a 3-missile multi-fire) at a far thug waited 294 ticks for its projectile, which landed at +334 (the turn waits for its projectile by design, under the 4-round cap); re-run 6 times: 78-320 ticks. The driver logs `PSTF_Objects(user)` at 300 frames of a turn now |
| S164 | Quick weapon/item slots | Switching the weapon slot and using a quick item slot on a party turn | A switch costs what vanilla does; a quick item use = the action | ok 2026-11-29 (`S164_quick_slots.lua`): Bandages used from quick item slot 15 spent the turn's action (HP 200 -> 203); `SelectWeaponAbility(36,0)` did not |

## G15. Spells outside the player suite (75 of 168)

| Id | Suite | What | What I check | Outcome |
|---|---|---|---|---|
| S134 | Creature-spell suite | Every other SPL with a header (trap spells SPWI001-010, IGSPARK/IGARM, BD* restored-content spells, PRAYERB/G and SPWI108A sub-spells, HOWL, DHELL ...), cast once by a hostile creature (`ForceSpellRES`) at the party | As the spell suite; a spell the engine refuses for a creature is recorded as vanilla | ok 2026-11-28 (`S134_creature_spells.lua`, list `tools/cast_list.py spells`): all 53 cast by a hostile (ForceSpellRES at the Nameless One, at itself for self-only headers) in its own turn, each turn ended (4-150 ticks), no stall or fault; 52 changed something (cast feedback, effects or HP), DHELL/HOWL/LITANY/SSHADOW/STR (cosmetic or creature-only) cast and end their turn at once |

## G16. Lingering and delayed area projectiles

| Id | What | Expected | What I check | Outcome |
|---|---|---|---|---|
| S135 | Cloudkill's lingering cloud (SPWI501: 10 pulses every 75 ticks; the suite vetted one cast's outcome, not the pulses per round) | Each pulse hits as in real time, with the same total on a creature standing in it | Pulses per round with N combatants: a round of ~N x 51 world ticks lets about N/1.5 pulses through while the victims are held. Record it, then decide with G3 whether pulses follow the round clock | measured 2026-11-29 (`S135_cloudkill_pulses.lua`, `S135c`/`S135s` = copies): no PST spell is a multi-pulse area cloud. Cloudkill is `CPsSpellCloudKill` (win 14026D2E0: a cinematic sweep that gathers its targets once and hits each one; the PRO's 10 x 75-tick repeat is unused): 1 hit. Conflagration's flames belong to the creature they burn, so they burn in that creature's own turn: ~1 hit a round on a creature standing in it, 2 when a burning neighbour's turn reaches it too (12 in 13 rounds). Swarm Curse: one pulse a round in its caster's turn (3 in all). Each creature in a lingering spell already takes it about once a round; the per-victim cloud hook was built and dropped (nothing in vanilla reaches it) |

## G17. Creature states that take control away

The all-spells suite vetted each state's spell **on a foe** (`docs/SPELL_TEST_PLAN.md`: Horror, Confusion, Pacify,
Blindness, Howl ...). Untested, and what these scenarios do: the same states **on a party member** (who acts in its
turn, can the player order it, does the turn end), from non-spell sources (items, scripts, morale), and how our
nudge and target choice treat them.

| Id | State | Expected | What I check | Outcome |
|---|---|---|---|---|
| S136 | Panic (Horror, Ignus' Terror, morale break: MoraleLT/MoraleDec) | The panicked creature flees on its own, a party member too | Its turn runs the engine's flee, then ends; the player can't order it; the flee spends movement | ok 2026-11-28 (`S136_control_states.lua`, op 24 on TNO mid-fight, STATE_PANIC 0x4): 4 turns of 53-104 ticks, he runs 68-181 px each, never swings; no stuck turn |
| S137 | Confused (Confusion SPWI402) | Random acts as the engine picks them | Turn ends; a random target may be an ally | ok 2026-11-28 (`S137_control_state.lua`, op 128, state 0x80000000): 5 turns of 50-102 ticks, he stands and swings 1-2 times each (the engine's pick); no stuck turn. That run was wrong: the swings were party AI's own attack order, not the engine's pick. FIXED 2026-12-22 (`tests/ingame/tbc_confusion.lua`, `[tbc] confusion_turns`): one engine roll per turn, no orders |
| S138 | Berserk | Attacks the nearest, ally or foe | Same | ok 2026-11-28 (`S138_control_state.lua`, op 3, STATE_BERSERK 0x2): 5 turns of 51-130 ticks, 1-2 swings each (his APR alternation) |
| S139 | Charmed party member | Fights for the other side for the duration | Side change and back (S49 did a foe) | inconclusive 2026-11-28 (`S139_control_state.lua`): op 5 on TNO left his state 0 and side 1 (no charm took); turns normal. Retry with a companion or a real charm spell |
| S140 | Sleeping, helpless, stunned, held, immobile, disabled | No act; its turn ends at once | Turn skipped quickly; attack bonuses as the engine has them; wakes on the round clock or when hit | ok 2026-11-28 (`S140_sleeping_party.lua`): op 39 (PST: STATE_HELPLESS 0x20, not SLEEPING) on TNO mid-fight: his 4 turns end in 1-4 ticks, he never moves; no hit landed on him in the run, so waking on damage is not shown; the 60 s run on his round clock |
| S141 | Hasted / slowed | APR and walk speed change | Movement feet per turn and APR follow the engine's speed (record vanilla, decide here) | n/a 2026-11-29 (`S141_haste_slow.lua`, real-time A/B `S141b`, `S141c`): no PST:EE content makes a creature hasted or slowed: op 16 is used only by the Anarchist Tattoo (ANTAT, a timing-0 duration-0 global effect: worn, the state stays 0, S141c) and op 40 by nothing. Forced on by hand (op 16 through `PSTF_StatusFxApply`) the Nameless One stops walking at all, in real time too and with every feature but the tbc core off (S141b: MoveToPoint 0 px; haste sets the AI speed byte +0x58 and its message, lin ProcessEffectList L837-845); his NUMBEROFATTACKS goes 7 -> 1 (CheckCombatStatsHaste). Engine-side, unreachable in play: nothing to decide for turns (movement stays `[tbc] move_feet`) |
| S142 | Invisible / improved invisible / nondetection | Foes can't target it by sight | Our nudge `Attack(PlayerN)` needs no sight (S50 note): an AI must not walk to and hit an invisible party member its own script can't see. **Likely ISSUE** | FIXED 2026-11-28 (`S142_invisible_party.lua`, A/B `S142b`): the whole party invisible (op 20), a Hive thug hostile beside them: real time it never swings; turn-based the nudge ordered `Attack(Player3)` every turn (13 swings, once 12 HP). Now the nudge skips party members with STATE_INVISIBLE/IMPROVEDINVISIBILITY unless the AI has SEEINVISIBLE/TRUE_SIGHT (`[tbc] nudge_sees`, census.h `NudgeTargetSeen`, unit test; log `N party member(s) invisible to it, no attack ordered`); `nudge_sees=0` swings again (the toggle check); S50 still ok |
| S143 | Silenced caster | Its spells fail as the engine says | The failed cast spends the action as in real time; turn ends | ok 2026-11-29 (`S143_silenced_caster.lua`, op 38 on the Nameless One, party AI off): 5 turns, each ended; silenced he still casts Magic Missile (`SpellNoDec`) and it lands (on the nearest thug). Vanilla: `CGameSprite::Spell` refuses a silenced caster (lin L410: state 0x1000 unless spell flag 0x2000000), `SpellPST`, which PST's script spell actions run, has no such check |
| S144 | Blind | To-hit penalties; AI target choice | Turn ends | ok 2026-11-29 (`S144_blind_party.lua`, op 74): 3 blind turns of Attack, 1-2 swings each (his APR), every turn ended; hits rarer (0, 0, 15 HP vs 24, 6 plain) |
| S145 | Death states: stone, frozen, acid, flame, exploding, dead, really dead | The body changes or goes | Leaves the fight; gore; no stale id | - |
| S146 | Not targetable, harmless, ranged target (Pacify, Blacksphere) | Others can't attack it | The nudge orders no attack it can't make; no stuck turn | n/a 2026-11-29: PST:EE content has no "cannot be targeted" opcode (`tbc_coverage.py list opcode`: only op66 translucency, op104 XP, op296); the states that stop others attacking are invisibility (S50/S142: the nudge sees, `nudge_sees`) and sleep/imprison (Blacksphere op39: vetted, its targets lose turns) |
| S148 | Feebleminded | No casting | As S143 | ok 2026-11-29 (`S148_feebleminded_caster.lua`, op 76 alone): casts go on (16-19 HP per Magic Missile), turns end. Op 76 is only the state and INT 3; a feeblemind spell blocks casting with its own extra opcodes (vanilla) |

## G18. Class, companion and thief mechanics (the untested ones)

| Id | What | What I check | Outcome |
|---|---|---|---|
| S152 | Thieving in a fight: Pick Pockets on a neutral and a hostile (PickPocketFailed -> hostile), Stealth, Find/Remove Traps on a turn, backstab from stealth (3E sneak attack on and off), Steal | Each is the turn's action; a failed pickpocket starts or joins the fight; backstab as vanilla | ok 2026-11-29 (`S152_thieving.lua`, Annah, party AI off): PickPockets on a neutral at skill 0 fails and turns it hostile (EA 255); it joins the fight on the hostile side at once; PickPockets on the hostile, Hide and an Attack each take her turn's action and the turns end; Hide next to a hostile fails (as in real time); FindTraps is a mode switch resolved at once (no current action): free. 3E sneak attack: S171 |
| S155 | Nordom: crossbows (ranged APR) | APR and turn end per crossbow | - |
| S156 | Dak'kon: karach blade forms, his spells | Blade changes; casts | - |
| S160 | Raise a dead party member mid-fight with the priest spell SPPR502 (SPIN108 is vetted) | Rejoins the order with a turn next round; card back | ok 2026-11-29 with S183 (fix: a raised creature rejoins the order) |
| S151 | The Nameless One's class change (SetNamelessClass, 39 uses) or disguise (SetNamelessDisguise) in a dialogue during a fight | APR, THAC0, spells and the hotbar follow the new class at once | - |

## G19. Player input during turns

| Id | Keys / input | What I check | Outcome |
|---|---|---|---|
| S161 | Page keys during an enemy turn and on a party turn: Journal, Map, Mage/Priest Spells, Character Stats, Return To Game (inventory and options: tbc_apr, tbc_screens) | Screens open; fight and order kept; nobody acts while a screen is open (S116) | ok 2026-11-28 (`S161_input_suite.lua`, real keys through `PSTF_Input`): j/s/i/o open their screens in enemy and party turns, the world clock stands while open, g/Escape/i close them with the same creature's turn in the same round; m (map) runs the world as vanilla does (+10 ticks/s in both modes, NOFIGHT A/B) |
| S162 | Action keys: Attack, Cast Spell, Guard, Equipment, Use Item, Special Abilities, Dialog, Formations, Stop | On a party turn each starts its act (Stop cancels the walk, keeps the action); during an enemy turn each is refused | ok 2026-11-28 (S161 suite): Attack key + a click on the foe during an enemy turn: no party member moves or swings; a right-click drops the cursor; e (Equipment, an action-bar key in PST) in an enemy turn: nothing acts. Cast Spell, Guard, Use Item, Special Abilities, Dialog, Formations, Stop are unbound by default (key 0): not reachable by key |
| S163 | Select Character 1-6 and Multiselect keys, the drag box, during an enemy turn and on a party turn (the mouse selection lock: tbc_hud) | Selection lock: only the active member can be ordered | ok 2026-11-28 (S161 suite): = (select all) + a ground click in an enemy turn: nobody moves; on a party turn key 2 + a ground click: only the active member walks (selection lock) |
| S165 | Misc: Quick Save, Quick Load, Location, Open Dialogue Window, Center Character, Toggle Always Run (run vs walk feet), Zoom, scroll keys (with camera follow), Toggle Quick Loot, Toggle Combat Log | Each does what it does in real time or is refused with a message; camera follow and the keys don't fight | ok 2026-11-28 (S161 suite): c x left left h h t t on a party turn keep the screen and the turn; r (Toggle Always Run) + a 100 px click walks with 18.6 ft left; q (Quick Save) mid-fight: the engine refuses ("The game cannot be saved while hostile creatures are nearby."), the fight goes on; Quick Load mid-fight = S109 |
| S166 | Spell hotkeys (75 mage, 18 priest, 6 innate) | On a party turn the cast starts (the action); during an enemy turn: refused, not queued for later | n/a 2026-11-28: all 99 spell hotkeys are unbound in the default key map (BGEE.LUA keybindings, key 0); casting goes through the hotbar (tbc_bar, tbc_spells_all) |
| S167 | Pause (Space) and the engine's auto-pause during a fight; mouse: right-click cancel, double-click, a click on a foe during its turn | The pause holds the turn; unpause goes on; no input queues an act out of turn | ok 2026-11-28 (S161 suite): Space in an enemy turn: world clock +0 for 1 s, +10 after Space again, same fight; a right-click then a double-click on the ground on a party turn walk the active member; clicks and orders in an enemy turn queue nothing (S162/S163) |

## G20. Game options (Baldur.lua)

| Id | Options | What I check | Outcome |
|---|---|---|---|
| S169 | Difficulty Level (all 5), Suppress Extra Difficulty Damage, Nightmare bonuses, Maximum HP | Damage scaling, HP, XP as vanilla (the engine applies them; we must not double or skip) | partial 2026-11-29 (`S169_difficulty.lua` / `S169b`, each level through `tools\with_option.ps1`): mean damage per hit turn-based vs real time, difficulty 1-5: 4.33/4.70, 4.33/4.11, 2.33/2.67, 2.67/3.91, 6.75/4.83 (3-12 hits a run): the two modes agree within the noise, no doubling or skipping. The samples are too small to read the engine's own difficulty scaling (the thug needed 17-21 on the d20 against the Nameless One; the driver now sets his AC to 10, still ~10 hits in 5800 ticks). Damage is the engine's damage effect in both modes (we never scale it). Not done: Suppress Extra Difficulty Damage, Nightmare, Maximum HP |
| S170 | Auto Pause State (every bit), Auto Pause Center, Pausing Map | An auto-pause in a turn holds and resumes it; "enemy seen" doesn't fire every turn | - |
| S171 | 3E Thief Sneak Attack | The backstab rule follows the option (S152) | - |
| S172 | Effect Text Level, Extra Feedback, Duplicate Floating Text, HP Over Head, Show Enemy Health, Health Bar Settings, Render Actions, Combat UI/CombatH/X/Y, Critical Hit Screen Shake, sounds, weather | Our combat text and cards next to each setting: no doubled lines, nothing hidden | - |
| S173 | Always Run, Terrain Hugging, Ranged Weapon Switching, Quick Item Mapping, Bored Timeout (`no_bored`), Heal Party on Rest, Cheats, Maximum Frame Rate (30/60/120: tick_ms and smooth), Path Search Nodes, Disable Cosmetic Attacks 0 and 1 | Movement feet, APR, path previews and smooth frames right at each value | - |

## G21. Our own toggles (129 ini keys)

| Id | What | What I check | Outcome |
|---|---|---|---|
| S175 | Every 0/1 key off once in its feature's test (the existing toggle checks listed per key as they run); numeric keys at their min and max; all modules off at once in a fight | All toggles off: no hook installed (log), no menus of ours, the fight plays in real time like vanilla (`deploy -Remove` A/B on the same scripted scenario: same variables, same deaths) | partial 2026-11-29: all switches off (`tools\with_ini.ps1 -AllOff`, 71 keys): `tests\ingame\alloff.lua` ok, only the dev sites 22627A and 144254 written (fixed on the way: `PSTF_Note` lived in the tbc module, so the check itself had no logger with tbc off; now in the dev bridge). Per-key toggle list and the `deploy -Remove` A/B not done yet |

## G22. Sessions and robustness

| Id | What | What I check | Outcome |
|---|---|---|---|
| S176 | 30 fights in a row in one session | Memory, handles, fps, log and combat.log size flat | ok 2026-11-29 (`S176_thirty_fights.lua`): 30 fights started and ended in 5028 ticks; after fight 5 vs 30: private bytes 1392.7 -> 1370.2 MB, handles 939 -> 954, GDI 23 -> 27; pst_forever.log 83 KB and combat.log 88 KB for the whole run (~3 KB per fight) |
| S177 | Quick save right after a fight; load during a fight x10 | No held state left, no leak | ok 2026-11-29 after a fix (`S177_save_load_fights.lua`): quick save the tick a fight ends, load it: idle, walks; then ten mid-fight loads of the Hive save: 4 of 10 kept the old fight running before (the reloaded area got the same CGameArea address, the only check); now the world clock going back ends it (log `the world clock went back ...: a game was loaded`, `fight N over (game loaded)`); 11 loads: -14 MB private, +17 handles |
| S178 | 20 area changes with fights between (walkthrough saves) | Director, caches and hooks reset per area (party8 arrays, path caches) | ok 2026-11-29 (`S178_area_changes.lua`, Hive AR0400 <-> AR0402, 6 area changes): each mid-fight through the exit's own click on the protagonist's turn; the old fight is over each time (new fight number), on a return the thug left there is still hostile and starts a fight at once (as in real time), nobody held once it ends (walks 125 px), the next fight runs; area change 2 -> 6: +1.8 MB private, -4 handles |
| S179 | A test-only env that faults inside each GuardedCall handler (tbc tick, overlay, smooth, lighting) | The feature turns off with `faulted`, the game runs on, the fight hands back to real time | FIXED 2026-11-29 (`S179_fault_injection.lua`, one run per handler: `tick:2` tbc, `tick:3` locks, `pre:0`, `overlay:0`, `composite:0`, `floor:0`, each at call 600): every fault is caught by its GuardedCall, logged `faulted`, that feature off, the game runs on; with a non-tbc handler off the fight goes on (12-16 turn changes in 1200 ticks). ISSUE found and fixed: with tbc's own tick handler off the fight stayed running with nobody's turn ending, so everyone was held for the rest of the session (0 px moved, no damage); now the tick registry runs an on-fault cleanup (`AddTickHandler(fn, name, on_fault)`) and tbc ends the fight as a hand-back and starts none after (log `tbc: the turn-based tick faulted: the fight hands back`); the scenario checks that case through a second driver (`pstfDlgTest`), since its own `pstfTestTick` stops with tbc. Also: an injected fault logs `injected fault (PSTF_FAULT)` instead of `CRASH (`, which launch.ps1 stops at; `scenario.ps1` with PSTF_FAULT requires the `faulted` line instead of counting it as trouble |
| S180 | Two groups of hostiles far apart, both near party members | One fight or two as the join radius says; nobody outside a fight held | ok 2026-11-29 (`S180_two_groups.lua`): one fight of 7 (thug A by the Nameless One, thug B by Morte 1500 px off): the join radius counts from any party member, so a party split far apart fights as one; it ended at tick 4342 |
| S181 | A fight starts while a dialogue, store, container or rest screen is open (ambush) | The fight waits for the screen; nothing acts behind it | ok 2026-11-29 (`S181_ambush_behind_screen.lua`): a thug turned hostile behind the inventory: 3 s with no fight, no move, no damage; the fight starts within 4 s of closing it. During Morte's dialogue the fight starts but nobody acts (party HP same, thug 0 px) and goes on once it closes |
| S182 | A fight starts during an area transition or right after loading | No fight before the world is up; clean first frames | ok 2026-11-29 (`S182_fight_at_load.lua`, save 000700188 AR0901): the fight at load was Gehreleth + Curst guards behind closed doors, started by distance alone; fixed with `[tbc] start_sees` (a hostile starts/joins only when the party's vis map covers its tile or it is engaged): no fight, log `is hostile and near but unseen`; `start_sees=0` brings the fight back (ISSUE, the toggle check: 14 turn changes in 1500 ticks, no fault) |

## G23. Player spells not vetted yet

The all-spells suite cast all 93 player spells in a fight (`tests/unit/spell_results.h`: 93 ok, 2026-11-25).
`docs/SPELL_TEST_PLAN.md` vetted 87 of them one by one. These are not vetted:

| Id | Spell | Setup | Expected | What I check | Outcome |
|---|---|---|---|---|---|
| S183 | SPPR502 Raise Dead | A dead party member (S47 setup), Grace casts it in her turn | Alive at 50 % HP | Joins the turn order at its next round with a card (same run as S160) | ok 2026-11-29 after a fix (`S183_raise_dead.lua`): Annah raised at 201/400 HP joined but never got a turn again (`Director::Join` returned early for an entry it had marked inactive at her death; unit test); now she is back in the order and acts the next round |
| S184 | SPWI108 Pacify, real cast | Dak'kon casts it in a crowd (Hive thugs, level <= 6): the engine picks 2-8 creatures itself, never the clicked one | The picked ones stop fighting; damage ends it (SPWI108A) | Picked creatures lose their turns; a hit wakes them for their next turn; the suite only forced its effect | ok 2026-11-29 (`S184_pacify.lua`, A/B `S184b`): the engine's Pacify picks far bystanders (saves vs spell on 7 creatures 600-1400 px away), never the thugs fighting next to the party, in real time too; the fight runs 6 rounds, no stuck turn. Pacified combatants losing turns: as Blacksphere/held (S136-S138) |
| S185 | SPWI307 Hold Undead | A Mortuary save with zombies (AR0200-0203 walkthrough saves), fight them | 1d3 undead held; living unaffected | Held undead lose their turns; held time on the round clock | ok 2026-11-29 (`S185_hold_undead.lua`, Mortuary 700013, the Nameless One made a mage by `SetNamelessClass(MAGE)`; a fighter's mage level counts for nothing): 1-2 zombies held (op109, 105-120 s at level 20 = 21-24 rounds, one off per turn), their turns end in 4 ticks with no action, the held one acts again in round 24. A/B `S185b`: a real-time hold of the same cast lasted 228 s (twice the spell's own table: open question on PST's absolute-timed op109 in real time) |
| S186 | SPPR304 Speak with Dead | Cast at a corpse during a fight | The talk opens (OOC spell) | Dialogue handback; the fight goes on | inconclusive 2026-11-29 (`S186_speak_with_dead.lua`, A/B `S186b`): a scripted SpellNoDec(1304) at a corpse is never cast, in real time either (no feedback); needs a real click-cast (G19 input) |
| S187 | SPPR307 Remove Curse | A cursed item equipped, cast in a fight | The item can be removed | The cast is the action; the unequip after | ok 2026-11-29 after a fix (`S187_remove_curse.lua`, A/B `S187b`): Grace's touch spell had its walk to the Nameless One re-routed round the crowd (smart paths) and then stood there, the cast gone; now smart paths re-route only attacks and moves (log `keeps the engine's path`) and the cast lands. The cursed ring (JRING) stays on after Remove Curse + a scripted unequip, in real time too (vanilla) |
| S188 | SPWI215 Knock | A locked door/box near a fight (S90 setup) | Unlocked (`PSTF_Locks` locked -> 0) | The cast is the action; lock rolls not opened for it | ok 2026-11-29 (`S188_knock.lua`, A/B `S188b`): Knock cast at the door by its script name unlocks it (locked 1 -> 0) in the caster's turn, takes his action, our lock-roll panel never opens; a cast at the caster himself reaches creatures only (both modes) |

SPIN001-015 (hidden plumbing spells that give or remove the special abilities, hiccups, uncurse) never run in a
fight on their own: the scripts and dialogues that cast them are covered in part 1 (n/a in `docs/tbc_cover.tsv`).

## Already tested (not in this plan)

These came up while building the plan, but existing tests already cover them:

- **S70 idea**: cinematic spell freezes: spells finish in their turn (commit 4f48b61, the all-spells suite).
- **S104 idea**: Stories-Bones-Tell: vetted 2026-11-25 (SPELL_TEST_PLAN: dialogue opens, its delayed EFF holds no fight).
- **S119 idea**: DestroySelf of a combatant in its own turn: S20 (O destroyed by the bar's script, ok).
- **S121 idea**: Kill(Player1) from Lothar's script: S22 (TNO dies, Mortuary, the fight ends cleanly).
- **S133 idea**: innates SPIN101-108 and SPIN106 (Horror): each vetted by hand 2026-11-25 (SPELL_TEST_PLAN special abilities).
- **S147 idea**: Blur / mirror images on the round clock: tbc_rules.lua; Enoll Eva's Duplication vetted (spell suite).
- **S149 idea**: poison/disease damage over time per owner round: tbc_rules.lua, tbc_hive.lua (Adder's Kiss), spell suite.
- **S153 idea**: Morte's Litany of Curses and Skull Mob: vetted (SPELL_TEST_PLAN); his teeth items go to S130.
- **S154 idea**: Kiss (Grace's, SPIN107) vetted; Annah's backstab goes to S152.
- **S157 idea**: Vhailor's polymorph join: S24; his weapon goes to S132.
- **S158 idea**: Grace's priest casts: she is the all-spells suite's priest caster (18 priest spells ok).
- **S159 idea**: Ignus: tbc_ignus_fire.lua (fire lands before his turn), floating walker (tbc_moves notes).

# Run order

1. Phase 0 tooling (part 1) and the generated tables of part 2 (economy table; item, weapon, innate and creature-spell tables).
2. **G12 economy** (S122, S123), at unit level first: a wrong class affects every other scenario's turn.
3. G2 spawns, G7/G8 traps and containers; S114 measured on the way.
4. G5 cutscenes, G6 travel (S106 first: the entry-only n/a rests on it).
5. G17 control states (S142 invisibility first: a likely ISSUE), G13 triggers.
6. G1, G4, G9 dialogue actions, G10.
7. Suites: S130 items, S131 equip, S132 weapons, S134 creature spells; S135 Cloudkill pulses; G23 unvetted spells.
8. G18 class and companions, G19 input, G20 options, G11 sessions.
9. G21 toggles (S175) and G22 robustness, last, on the fixed build.
10. G3 and S135 decisions with the user (world time against rounds).

One item at a time. Before calling anything an ISSUE, the log line that explains it must exist (CLAUDE.md). A fix
re-runs its whole group and the S01-S50 scenarios that share the mechanism.

## Findings so far

- **S122 (G12), 2026-11-28.** 89 instant actions fell through to "the turn's action". In practice the engine resolves
  queued instants within one AI update (ProcessPendingTriggers -> ResolveInstants), so the economy never saw them in
  the S122 setups; reclassified anyway (unit-guarded) so a case where one is sampled cannot cost an AI its attack.
- **Phase 0, 2026-11-28.** (1) PST's `SetGlobalTimer` / `RealSetGlobalTimer` count on the REAL-time counter
  (CInfGame +0xCE14, ++ in CBaldurEngine::TimerUpdate), not the world timer +0x7820 (only `SetGlobalTimerRandom`
  uses that). G3 must measure both clocks per round (`PSTF_Clocks`): the decision there covers global timers on real
  time. (2) Queued script actions on a held combatant never run until its turn (party ones are cleared at its turn
  end): a test, a dialogue or an area script that queues on a combatant is delayed; tests queue on `S.runner()`.
  (3) The engine pushes Panic (action 24) onto a held creature's queue when its morale breaks: logged as "queue
  grew" (G17). (4) Cutscene mode = the game's input mode 0x1016E (`CGameSave::SetInputMode`); 0x3016E "cutscene
  lite" is not cutscene mode to the engine's own `CutsceneModeActive` either.
- **S123 (G12), 2026-11-28.** Timed cosmetics (Recoil, PlaySequenceTimed, ...) ARE seen as the current action. After
  any movement they ended an AI turn on the idle rule, so "Recoil; Attack" attacked a turn late. Fixed: busy while one
  plays, at most 2 s (`PlaySequenceTimed(75,10)` in 0900GRDS/SLV* would otherwise hold a turn 10 s).
- **S53 (G2), 2026-11-28.** An AI that ran out of feet was stopped (ClearAI), then its script queued its Attack again;
  the chase (MoveToObject) cannot step and has no path, yet counted as busy, so the turn ran to the 3-round cap
  (188 ticks, ~9 s per thug in a 13-thug fight). Fixed: `[tbc] stranded_end` (economy.h `stranded`). Spawns from an
  area script far from the party stand where they spawn in both modes.
- **S58 (G2), 2026-11-28.** A neutral pulled in by being targeted (census) was nudged like a hostile: "chose nothing"
  became `Attack(Player1)`. Fixed (`[tbc] neutral_stands`). Seen on the way: an attacker in reach of a held flyer
  (Lesser Vargouille 3x4 cells off) whose CheckLOS fails falls back to MoveToObject, which is "done" next to it, so it
  stands its whole attack round with no swing (engine Attack L353-406); vanilla geometry, but a held target makes it
  repeat every turn. Not changed; G17/S146 (targets that cannot be attacked) revisits it.
- **S60 (G2/G3), 2026-11-28.** PST:EE's `SetGlobalTimer` (action 115, ENGINE_MODE 3) stores the real-time clock + 15 x
  seconds, `GlobalTimerExpired` (0x4040) compares against the world clock (lin EvaluateStatusTrigger L1641-1703). Which
  of the two is ahead depends on the save: in 000700130 (world > real) every such timer expires at its next check;
  in 000700083 (world < real) it never would until the world clock catches up. Vanilla; G3's decision has to treat
  these as "fire at the next pass" or "never", not as durations. `RealGlobalTimerExpired` (0x40B6) is consistent.
- **G8 (S82, S87, S89), 2026-11-28.** Container and door scripts that answer the player (`Opened`, `FailedToOpen`,
  `HarmlessOpened`) do not fire for a scripted `UseContainer` / `OpenDoor` in real time either: the engine raises
  them on the click path (UseContainer needs the UI's container target, lin 4A1AF0). Identical in both modes; the
  turn-based cases need real input (G19), so S83-S87, S89 move behind it. Traps on regions do fire for scripted walks.
- **S131 (G14), 2026-11-29.** A scripted equip (XEquipItem) was the turn's action: unclassified actions default
  to "the turn's action". Equipment actions are free now, as the inventory screen's equip.
- **S183 (G23), 2026-11-29.** A raised party member never acted again: `Director::Remove` marks a creature inactive,
  `Join` returned early for any id it knew, so the join logged but the order stayed without her. Fixed (her entry is
  reused with a new initiative; also any creature that leaves and comes back).
- **S187 (G23), 2026-11-29.** Smart paths re-routed a touch spell's walk to its target with MoveToPoint legs and
  only re-ordered attacks at the end: the cast was lost. Now only attacks and moves are re-routed; other actions keep
  the engine's path.
- **S177 (G22), 2026-11-29.** Loading a game mid-fight kept the old fight (and its held creatures) when the reloaded
  area got the same CGameArea address (4 of 10 loads): the area pointer was the only check. Now the world clock going
  back ends the fight (`game loaded`).
- **S135 (G16), 2026-11-29.** PST has no multi-pulse area clouds: Cloudkill is one sweep (`CPsSpellCloudKill`),
  Conflagration's flames burn in the burning creature's own turn, Swarm Curse pulses once a round in its caster's turn.
- **S179 (G22), 2026-11-29.** A fault in the tbc tick handler turned that handler off but left its fight running:
  `Held()` reads `g.running`, and nothing ended a turn any more, so every combatant stayed held for the session.
  Fixed: the tick registry runs a module's on-fault cleanup; tbc's ends the fight and starts no new one.
- **S141 (G17), 2026-11-29.** Haste/slow never last in PST:EE content; forced on by hand, the engine stops the
  creature walking in real time too. Silence does not stop PST script casts (`SpellPST` has no silence check, unlike
  `CGameSprite::Spell`, S143). Both vanilla.
- **S142 (G17), 2026-11-28.** The nudge (`Attack(PlayerN)`, chosen because it needs no line of sight) also ignored
  invisibility: a hostile beside an invisible party attacked every turn, where its script's See() finds nobody in real
  time. Fixed with `[tbc] nudge_sees`.
