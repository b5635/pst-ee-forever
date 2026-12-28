# Duration audit: every spell and effect that lasts, in real time and turn-based

Written 2026-12-28. A plan to run locally, row by row, on the dev PC. Each row says exactly what must be true in
**real time**, what must be true in **turn-based** play, and **when, where and how its visual and its effect apply**,
so a run either passes the row or finds a bug. Nothing here is fixed yet; nothing in the rows is "probably fine".

Scope: everything with a time in it. Buffs, debuffs, disables, delayed hits, damage over time, auras, attached spell
objects, hardcoded PST projectiles that stay in the world (swarm, shroud, globe, clouds), the visuals and sounds of all
of them, and the same opcodes when an item or a creature uses them. Instant spells are in section 4.8 only for the
timing of their visuals.

Earlier work this builds on (read, do not redo): `docs/SPELL_TEST_PLAN.md` (every player spell vetted once for
turn-based play, 2026-11-25, values in `tests/unit/spell_expect.h`), `docs/HANDOFF_SPELLS.md` (how to work, the
user's focus), `docs/TBC_COVERAGE_PLAN.md` G14-G17 (items, creature spells, lingering projectiles, control states),
`docs/TBC_RESEARCH.md` §10-11 (the round clock). What those passes did **not** do, and this plan does:

- never ran any spell in **real time** against vanilla, so a mod bug that also shows outside a fight (the user's report:
  Shroud of Shadows looks broken in real time) was never looked for;
- never checked **when the visuals play** against when the effect applies (the user's report: Swarm Curse's visual
  plays at the wrong time or late, and its damage comes later in the same turn);
- checked turn-based durations on 5 spells turn by turn (`tbc_decay.lua`), the rest by their icon rounds once;
- checked the 463 item abilities and 53 creature spells only for "the turn ends";
- left open: a disable of N rounds costs a foe N-1 turns (D1 below), Speak with Dead, Raise Dead, Hold Undead, Knock,
  Remove Curse, Pacify (set-ups needed).

## 0. How to run it (the rules for the person or session running it)

1. **Strict.** A row passes only when every check in it is seen, with the number logged. "Looked fine" is not a pass.
   A row that cannot be set up is `BLOCKED (why)`, never `ok`.
2. **Both modes, both sides.** Every row runs in real time (`PSTF_TBC_NOFIGHT=1`, the reason being this plan) and
   turn-based. Where a row says "A/B vanilla", it also runs with `tools\deploy.ps1 -Remove` (or `tools\with_ini.ps1
   -AllOff` when the effect is the engine's alone) on the same save and script: a difference from vanilla in real
   time is a mod bug unless the row says the mod changes it on purpose.
3. **Turn-based by default** (CLAUDE.md): casts happen on the caster's own turn.
4. **Saves:** `000000990` (the all-spells save, `tools\spell_follow.ps1`/`spell_suite.ps1` use it), `000000126` (the
   Hive: Swarm Curse, Adder's Kiss, items), others named in the row.
5. **A failed row is a bug report, not a fix.** Write it in section 6 with the save, the command and the log lines.
   The fix follows CLAUDE.md: reproduce, A/B, unit test with the exact values, then the row again.
6. **Mark the row** in its table (`ok DATE` / `FAIL -> F#` / `BLOCKED`) and commit the plan with the results.
7. Do not chase vanilla (HANDOFF_SPELLS.md): numbers that match the SPL and the engine but not the description, AI
   choices, stacking. Note them `vanilla` and go on. But "vanilla" must be proven by the real-time A/B, not assumed.

Tolerances (the only ones allowed): real time ±1 AI tick on starts and ends (the engine applies effects on its own
update); visual start/stop ±2 ticks from what the row says; turn-based: no tolerance on which turn, and a state that
ends "at a turn start" must be gone when the turn-lost check runs (2 ticks in, `LoseTurnCheck`).

## 1. Facts to settle first (they change numbers in the rows)

| Id | Question | Why it matters | How to settle | Answer |
|---|---|---|---|---|
| F0 | The unit of a delayed effect's duration (SPL timing 3 / 4): ticks or seconds? | The vetted rows read it as ticks (Cone of Cold's op 12 t4 100 and Black-Barbed Curse's t4 35 hit in the cast turn, Desert Hell's t4 30/60/90/120 "ticks"); `TBC_RESEARCH.md` 11.2 reads Aid's sparkle t4 5 as 5 s, and `spell_table.h` says seconds. Every visual delay in section 4 is one of these. | `python -P tools/re.py code CGameEffect::...` for the delayed branch of AddEffect/`ResolveEffect` (lin 1DFD20): what is multiplied by 15. Then one real-time look with `PSTF_Effects` at Cone of Cold's op 12 right after the cast (left ticks). Set `tools/duration_list.py DELAY_IN_TICKS` to match and re-run it. | |
| F1 | Shroud of Shadows: what its projectile does over its life | The row (4.4) needs the engine's own end: the AC effect's duration, the visual's life, whether they are meant to end together | `re.py code CPsSpellShroudOfShadows::AIUpdate` and `::Fire` (Linux names): the counter, the AC effect it decodes (op 0, duration), when it removes itself | |
| F2 | Swarm Curse: counter start, pulse ticks, what each pulse applies, the SPL's op 370 visuals | The row (4.4) and decision D2 | `re.py code CPsSpellSwarmCurse::AIUpdate` (the counter at +0x3E6 Linux, `kSwarmLeftAt`), `ieres.py spl SPWI212` (op 370 t4 4/5/1, op 370 t0 15, op 60 t0 15 x2: what each picture is and who gets it) | |
| F3 | Which attached-object kinds (op 375 type) count down, which pulse, which end on hits only | 4.3 rows | `re.py code` of the op 375 apply and the attached object's AIUpdate (kinds 0-16 seen: 1 Shield, 2 Black-Barbed, 3 Pain Mirror, 7 Armor, 8 Antimagic, 13 Conflagration, 14 Infernal Shield, 15 Submerge, 16 Balance) | |
| F4 | Real-time length of an engine "round" for effects: is every per-round thing in PST:EE 75 ticks (5 s) or ROUND_LENGTH 51? | Attached pulses reset to ROUND_LENGTH (round_rules.h `PulseAfterShift`: 51 ticks), effects use 75 | Note which clock each row's real-time column uses; the plan uses 75 for effect time and 51 for the attached pulse | |

## 2. The clocks: what times what, and the rule each row is checked against

1 tick = 1/15 s. One round of effect time in a fight = 75 ticks (5 s, `kRoundTicks5s`), stepped at the **owner's**
turn start. Icon rounds = ceil(ticks left / 75). The engine's attack round is 51 ticks (ROUND_LENGTH); it is not the
effect clock.

| Rule | What | Real time (vanilla, the reference) | Turn-based (what the mod must do) | Code |
|---|---|---|---|---|
| R1 | Timed effect (timing 0, 10, or 3 after its delay): stat, state, immunity, resistance | applies at the cast's hit tick, ends 15 x D ticks later | applies at the same moment of the cast turn; stands still in everyone's turns; loses 75 ticks at each of its owner's turn starts; under **D1** it is up for exactly N = ceil(15 D / 75) of its owner's own turns | `ShiftEffectClock`, `combat.cpp` |
| R2 | Delayed effect (timing 3/4) | applies D (F0) after the cast | `OnsetKind`: off a 75 step and < 112 ticks = the spell resolving, now, the caster's turn waits; on a 75 step or >= 112 = round-clocked, at the owner's turn start that many rounds on; a hit synced with its own visuals resolves with them (`SyncSpellOnsets`) | `round_rules.h` |
| R3 | Presentation (ops 7 8 9 50-52 61 138 140 141 174 215 347 353 369-373: glow, tint, colour, sound, BAM/VVC, animation, camera) | plays on world time | plays on world time in both modes, never deferred to a later turn, never makes a turn wait; under 72 ticks long = a moment that runs out on world time (`IsMomentPicture`); longer = on the round clock with its effect and must stop **on the same tick** its effect ends (D4) | `IsPresentationOpcode`, `MomentBook` |
| R4 | Periodic effect (op 25 poison, 98 regeneration, 272, 378 Prayer aura; Adder's Kiss series) | pulses every N ticks of world time | one pulse per owner round at its owner's turn start (and one in the cast turn when it starts then), never in someone else's turn | `PulsePersistent`, `HandlePersistantEffects` |
| R5 | Attached spell object (op 375) | ends on its world stamp (+0x3FC); pulse counters (kinds 8, 0xD) every ROUND_LENGTH | stamp shifted by the round clock like R1; pulses once per owner round (`PulseAfterShift`); hit-ended kinds (Armor, Pain Mirror, Balance, Cloak) end on the hit that ends them, in whoever's turn that hit is | `ShiftEffectClock`, status.h |
| R6 | Hardcoded projectile that lingers and pulses (Swarm Curse, CProjectileArea clouds: Acid Storm, Pacify, Tasha's; Globe) | its own counter, one AIUpdate per tick | today: one round of ticks per **caster** round (`PulseBudget`: 75 ticks from landing, then 75 from each caster turn start); under **D2** its hits land at the **victim's** turn start like R4 | `PulseBudget`, `ProjectilePace` |
| R7 | Hardcoded projectile that stays on its caster (Shroud of Shadows) | its own counter | a round of ticks per caster round in anyone's turn, holds no turn (branch `fix/hit-chance-swarm-shroud`, **not on main**) | `StaysOnCaster` |
| R8 | Disable (sleep 39, stun 45, paralyse 109, hold 185/175, stop actions 356; blind 74; panic 24, confusion 128, berserk 3, charm 5) | lasts its R1 time | lose-turn states (`kLoseTurnStates`) end the turn at its start; engine-driven states (panic, confusion, berserk) keep the turn and get no orders from us; under **D1** a disable of N rounds costs exactly N of the victim's turns | `LosesTurn`, `EngineDrivesAi` |
| R9 | Status icon | shown while the effect is up | shown from the cast turn, rounds = ceil(left/75), down by one at each owner turn start, gone at the same moment the effect goes; a presentation effect never holds an icon | status.h |
| R10 | Other clocks: script timers, the casting aura counter, natural regeneration, missed Ice Knives on the ground | world time | one round of time per round (`TimerClock`, `StepCastAura`, the regen stamp), knives melt at the caster's next turn start | `round_rules.h` |
| R11 | Fight boundaries | - | an effect running when the fight starts keeps its ticks left (no reset, no jump); when the fight ends what is left runs on world time from where it stood; a creature joining mid-fight gets its owner turn starts from its first turn | director |

### Decisions this plan asks for (the rows are written with the default; change one line here to change them all)

| Id | Question | Default the rows use | Today on main |
|---|---|---|---|
| D1 | An effect of N rounds that lands on a creature outside its own turn (a foe, an ally later in the order): how many of its turns does it cover? | **N of its own turns.** Its first turn start after it landed does not take a round off when it landed after that creature's previous turn start in the same round. Cast on yourself in your turn: that turn counts as the first. N rounds up, so a 2 s stun or a 4 s paralysis costs one whole turn. | N-1 (the first turn start steps 75 at once), so a disable shorter than 2 rounds costs no turn at all. Known since 2026-11-25 (`HANDOFF_SPELLS.md`, open question) |
| D2 | A lingering projectile's repeated hits (Swarm Curse): whose turn? | **The victim's turn start**, as Adder's Kiss, Acid Storm and Conflagration already do: one hit per victim round, the first at the victim's first turn start after landing (in real time the first hit is 5 s after landing, never on landing). The caster's turn does not wait for them. | In the caster's turn: the first hit 75 ticks after landing (the caster's turn waits about 5 s doing nothing, so the hit looks "later in the same turn"), then 75 ticks into each later caster turn |
| D3 | A projectile or picture held by the turn layer between rounds (Swarm Curse around its victim, a cloud): frozen or moving? | **Its animation keeps playing on world time**; only its counter, its arrival and its hits are held. Nothing visibly freezes in mid-air. | The AIUpdate gate stops it whole (a held swarm should show frozen; to confirm in 4.4) |
| D4 | A lasting visual of a timed effect (shroud, globe, swarm cloud, glow of a buff) vs its effect | **Starts within 2 ticks of the effect, ends within 2 ticks of it, both modes.** A visual that outlives its effect or ends before it is a FAIL. | Friends' sparkle outlived it once (fixed 2026-11-25); Shroud's ends long before its AC in a fight (branch) |
| D5 | How a lasting visual ends when its effect ends at a turn start | **On that same tick.** If the engine plays an ending for it in real time (a fade or a closing cycle of its BAM), that ending starts on that tick and plays on world time, and it is over before the creature's first action of that turn; else the picture is cut on that tick. Never a round later, never before the effect. | Not checked anywhere |
| D6 | Repeated hits and pulses: how many in a fight | **The same total as real time** for the same duration (a DOT of 3 hits gives 3 hits in a fight too), one per round | Conflagration: 10 burns in a fight vs about 14 in real time (F4); the others not counted |

## 3. Probes and tools (build the missing ones first: CLAUDE.md, "build the probe first")

| Id | Have | What it gives | Use |
|---|---|---|---|
| T1 | yes | `tools\spell_follow.ps1 -Caster X -Cast '...' -Owner self|foe|hit -Turns N [-Saves pass] [-During] [-Lists] [-FoeHp N]` | effects, stats, state, icons of the owner at the end of the cast turn and at each of its turn starts |
| T2 | yes | `tools\spell_suite.ps1 -Only RES,...` | outcome columns into `spell_results.h` |
| T3 | yes | `tests\ingame\tbc_decay.lua` | turn-by-turn decay of Blessing, Vilquar's Eye, Curse, Prayer, Submerge, Adder's Kiss |
| T4 | yes | `PSTF_Effects(id)`, `PSTF_Status(id)`, `PSTF_Attached(id)`, `PSTF_Objects(src)`, `PSTF_ProjectilesOf`, `PSTF_Stats`, `PSTF_State`, `PSTF_WorldTime`, combat.log `SPELL` lines | one look at a moment |
| T5 | yes | `tools\record.ps1 ... -Launch @{...}` + `<name>.events.txt`; `PSTF_SHOT_DIR`/`PSTF_SHOT_EVERY_MS` | the picture against the clock |
| T6 | yes | `python -I tools/duration_list.py summary|tsv|show RES` (new with this plan) | every timed SPL/ITM/EFF feature with its class and rule: `docs/duration_audit.tsv` (generate it on the dev PC, commit it) |
| P1 | **no** | `PSTF_FxLog(on)`: one log line per visual or sound that starts or stops: `fx: tick T (world W, fight round R, turn of X) START|STOP RES kind (VVC/BAM/sound/glow/tint/projectile frame) on Y at x,y from op N / projectile P` | every "visual" column below; without it the visual checks are by eye from a recording |
| P2 | **no** | `tools\spell_follow.ps1 -RealTime`: the same lines every 15 ticks with no fight (`PSTF_TBC_NOFIGHT=1`), until the effect is gone | every "real time" column |
| P3 | **no** | `PSTF_ProjFrame(id)` -> frame index and world tick of the projectile's animation; logged by P1 once a second while held | D3: frozen or moving |
| P4 | **no** | `tools\duration_follow.ps1 RES [-Vanilla]`: P2 + P1 + T1 in one run, writes `build\duration\RES.{rt,tb,vanilla}.txt` | the whole row in two commands |

## 4. The rows

How to read a row. **Times it**: the SPL features that last (op/timing/duration from `tests/unit/spell_table.h`, the
suite casters: mage level 20, priest level 14) or the projectile class. **Real time**: what vanilla does, the reference.
**Turn-based**: what must happen, round by round (C = the cast turn; "owner T1, T2..." = the owner's own turns after the
cast). **Visual**: what is drawn or played, on whom, from when to when, in each mode. **Checks**: what the run logs and
compares. **Known**: what earlier runs saw, and what to suspect.

The tables in 4.1-4.8 are the overview. **4.9 has each spell's own round-by-round timeline** (the hit, the rest of
the cast turn, each later own turn, the end, and what its visuals do at each step): a run checks the 4.9 table line by
line, and a line that does not happen as written is a FAIL.

### 4.1 Timed buffs and debuffs (R1, R9)

| Res | Spell | Times it | Real time | Turn-based | Visual | Checks | Known |
|---|---|---|---|---|---|---|---|
| SPPR101 | Blessing | op 130 t0 30 s; op 369 + 174 t4 8 | allies in 70 ft get +1 hit, +1 saves (HITBONUS 151 +1, saves -1) for 450 ticks | on in C; r6 icon; D1: covers 6 own turns of every ally, self cast: C + 5, gone at the 7th turn start; foes untouched | sparkle (op 369) and sound (op 174) at +8 (F0) on each ally, world time, in C, no wait for them | stats at C, at each owner turn start, the tick they go; icon r6..r1 then none; sparkle start tick vs the bonus tick | vetted 2026-11-25 (self: gone at the 7th start) |
| SPPR103 | Curse | op 379 t0 30 s; two op 369 + op 174 t4 8 | foes in 50 ft -1 hit/damage 450 ticks; a second cast does not stack | on in C on foes only; r6 debuff; D1: covers 6 foe turns (today 5) | as Blessing, on each foe | as Blessing; second cast: no -2 | vetted (decay checked on self-side timing only: D1 case) |
| SPPR104 | Detect Evil | op 376 t0 10 (engine: 50 s + 25 s/level, capped 300 s), op 354 t1 | evil creatures highlighted 300 s at 14 | r60 buff; highlight on through all turns, gone at the caster's 61st turn start | the highlight itself: on from C to the end, on every evil creature in sight, never flickers between turns | highlight visible on an evil foe in C, in a foe's turn, after 60 rounds gone | vetted, highlight never looked at |
| SPPR105 | Halo of Lesser Revelation | projectile 259 (CProjectileInstantAreaFade) makes AC +2 on hostiles, 20 s/level = 4200 ticks; op 373 t1, op 9 t0 3 s | hostiles' AC +2 for 280 s, outline glow | r56 debuff on each hostile; D1: 56 of each foe's turns | area flash in C; the outline glow (op 9, 3 s) is a moment: world time, gone 45 ticks after the cast in both modes, never looping until the next turn | AC at C, at 56/57; glow stop tick | vetted (icon fix) |
| SPPR201 | Aid | op 129 t0 150 s (+1 hit/dmg/saves, +8 max HP); op 174 t4 15, op 369 t4 5 | 2250 ticks; HP goes up by 8 and back down at the end (not below 1) | r30 buff; D1 30 own turns; the max HP drop at the end lands at the owner's turn start | sparkle at +5 and sound at +15 (F0), world time | max HP and HP at the end tick in both modes | vetted |
| SPPR303 | Prayer | op 378 t0 70 s aura; op 174 t4 25, 369 t4 5, 373 t4 5 | friends +1, foes -1 for 1050 ticks, re-applied every round of world time | aura pulses once per owner round (R4); r14 on everyone in it; a foe that walks out keeps it only until its next pulse (vanilla: check in RT A/B) | sparkle/flash at +5, sound at +25 (F0) | both sides' stats each round; pulses per round = 1 | vetted (aura fix) |
| SPWI103 | Minor Embalming | op 380 t0 150 s (2d4 HP, AC +1), op 138 + 369 + 174 t4 15 | TNO only, 2250 ticks; refused on others | r30 buff on TNO | embalm animation (op 138 override) at +15 (F0): plays once, does not hold his turn | HP/AC at start and end | vetted |
| SPWI205 | Greater Embalming | op 380 t0 300 s (+40 HP, AC -2), visuals t4 15 / 30 | 4500 ticks | r60 | as Minor; the second sound at +30 | as Minor | vetted |
| SPWI104 | Fist of Iron | op 382 t0 10 + op 60 t0 10 x2 (100% spell failure) (engine: 5 s + 5 s/level = 105 s), op 8 t3 10, op 138 t4 5/20, op 369 t4 15, op 174 t4 9 | punch +3/+6 and no casting for 1575 ticks | r21; the caster cannot cast in any of its 21 turns, can at the 22nd | fist glow (op 8, delayed 10 then lasting): on as long as the bonus, gone the same tick | a cast at T21 fails, at T22 works; glow stop tick = bonus stop tick | vetted |
| SPWI114 | Friends | op 6 t3 18 (CHR +2d4), op 369 t3 18, op 8 t3 5 (engine: 5-20 s + 5 s/level) | CHR up for 1650-1800 ticks | r* buff (random), down by one per own turn | sparkle and glow (t3): with the CHR, stop with it (the fixed bug: it outlived it) | CHR end tick = sparkle end tick | vetted (sparkle fix) |
| SPWI117 | Seeking Flames | op 379 t0 30, op 369 t3 30, op 9 t3 30 | foes -1 for 450 ticks | r6 debuff; D1 | flames picture and glow for 30 s with the debuff, on each foe: end with it | as Curse + visual end | vetted; Open in SPELL_TEST_PLAN §4: icon showed 48 rounds once |
| SPWI118 | Scripture of Steel | op 130 t0 30, op 369 t4 8 | as Blessing | as Blessing | as Blessing | as Blessing | vetted |
| SPWI214 | Luck | op 22 t0 100 (one of seven rows: +2..8), op 369 + 174 t4 15 | LUCK up 1500 ticks | r20 | sparkle at +15 (F0) | luck value constant until the end | vetted |
| SPWI216 | Blur | op 65 + op 0 + saves t0 115 | AC -3, saves +1, STATE_BLUR for 1725 ticks | r23; blur state with it | the blur look (op 65) on the caster: drawn all 23 turns, in other creatures' turns too, gone with the AC | blur look on in a foe's turn and gone at T24 start | vetted (decay in tbc_rules.lua) |
| SPWI211 | Strength | projectile 223 CPsSpellStrength: op 44 STR +1d8 (fighter class), the engine's long duration; op 369 t1, 369 + 174 t4 5 | STR up, 1200 rounds of 5 s | r1200, down one per own turn | sparkle at cast | STR at the end of C; no visual beyond C | vetted |
| SPWI219 | Power of One | projectile 287: op 44, 600 rounds; parentless effects | as Strength | r600 | as Strength | the icon is named Power of One (orphan attribution) | vetted |
| SPWI406 | Improved Strength | projectile 228: op 44 class dice, 5 s/level (100 s); op 353 t0 4, op 369/174 t1 5 | 1500 ticks | r20 | a 4 s screen tint (moment) + sparkle | tint gone 60 ticks after the cast in both modes | vetted |
| SPWI311 | Zerthimon's Focus | op 301 t3 25 (crit +3), op 8 t3 25, op 369 t4 7, op 174 t4 10 (5 s/level) | crit +3 1500 ticks | r20 | focus glow (op 8): with the bonus, ends with it | glow end = bonus end | vetted |
| SPWI504 | Enoll Eva's Duplication | op 1 t0 120 (APR x2), op 357 t0 120, op 375 t0 120, op 353 t0 3 | APR 5/2 for 1800 ticks | r24; the caster swings 2,3,2 per turn as the stat says, all 24 own turns | whatever op 357/375 draw (look it up with `ieres.py spl SPWI504`): drawn all 24 turns, gone with the APR | APR at T24 / T25; duplicate gone tick | vetted |
| SPWI308 | Tasha's Laughter (penalties) | CPsSpellTashasLaughter + SPL: op 0/73/278 t3 25 (AC +2, -2 hit/dmg), op 356 t1/t4 45 (laugh = stop actions), op 9 t3 45, op 373 + 174 t3 90 | victims stop acting for 45 ticks, then -2 for 5 s/level | laugh: the victim loses its next turn (R8, stop actions); penalties r20 from C | laugh animation/sound at the cast, on each victim; the 90-tick picture and sound play through to their end on world time even in other turns | penalties in C (not ~160 ticks later: the old §4 note), the lost turn, r20 down | vetted; "laugh not visible" open in SPELL_TEST_PLAN §4 |
| SPWI207 | Ice Knife (debuff part) | per knife on a failed save: 1d4 cold and -2 to hit, 60 s (3 s per caster level, the engine's) | THAC0 +2 per knife for 900 ticks, stacks (vanilla) | r12 debuff; D1 | knives that missed lie on the ground 1 round (R10) | THAC0 per knife; knives on the ground melt at the caster's next turn start | vetted |

### 4.2 Disables (R8)

| Res | Spell | Times it | Real time | Turn-based | Visual | Checks | Known |
|---|---|---|---|---|---|---|---|
| SPWI101 | Chromatic Orb (paralysis rows) | op 109 t0 10/20/30/40 (one row by level; 40 at 20), op 12 t1 | paralysed 600 ticks (40 s) | D1: loses exactly 8 turns, acts at the 9th; r8 | the orb's hit glow in C; the paralysed creature's still pose for all 8 turns, in every turn, back to its idle the tick it can act | turns lost = 8 (log `cannot act: turn lost`); its first act on T9 | vetted (count: 7 today per D1) |
| SPWI108 | Pacify | CPsSpellPacify: op 109 + op 8 (no save, 5 x (lvl+8) s), plus SPL op 39/109/8/215/232 t0 140 (save); damage ends it (SPWI108A) | 2-8 picked creatures stop for 140 s; a hit wakes them | lost turns while pacified (D1: 28); a hit in any turn wakes it, it acts on its next turn | op 215 visual and op 8 glow on each pacified creature, all turns, gone the tick it wakes | who was picked (the engine's list, not the clicked target); woken by a hit; glow end tick | vetted as vanilla; set up a foe it picks (level <= 6, not good, not undead) |
| SPWI115 | Blindness | op 74 t0 60, op 353 t0 3, op 369 t4 15, op 174 t4 30 | THAC0/AC +4, STATE_BLIND 900 ticks; a save negates | r12 debuff; acts blind (not a lost turn); D1 12 turns | 3 s tint moment; sparkle at +15, sound at +30 (F0) | stats each turn; gone at T13 | vetted |
| SPWI120 | Vilquar's Eye | op 74 t0 30, visuals as Blindness | 450 ticks, save -1 | r6 | as Blindness | as Blindness | vetted (tbc_decay) |
| SPWI213 | Horror | op 24 t0 30, op 174 t4 10/25 | panic 450 ticks, flees | engine-driven: the foe flees on each of its 6 turns, never swings, no nudge; r6 | fear sound at +10 and +25 (F0) | moved away each turn, 0 swings; panic gone at T7 | vetted |
| SPWI217 | Ignus' Terror | as Horror, save -1 | as Horror | as Horror | as Horror | as Horror | vetted |
| SPIN106 | Horror (creature) | fear 50 s | 750 ticks | r10 | as Horror | as Horror, cast by a foe on the party | vetted |
| SPWI307 | Hold Undead | CPsSpellHoldUndead op 109 + SPL op 185 t0 105-120 by level, op 324, op 353 t0 5 | 1d3 undead held | held undead lose their turns (D1), the living are untouched | hold glow on each held undead all turns | needs undead: Mortuary save (`BLOCKED` until set up) | not vetted |
| SPWI401 | Blacksphere | projectile 301 + op 39 t3 30 (sleep 10 s after its onset), op 371 t1 60, 371 t4 15, op 174 t4 60 | 1d4+20 force, then asleep 150 ticks | the turn waits ~100 ticks for the sleep onset (R2); D1: loses 2 turns, acts at T3 | the black sphere in C; its 60-tick picture plays out on world time; the sleeper's pose until it wakes | turns lost = 2; sphere gone by the end of C | vetted |
| SPWI402 | Confusion | op 128 t3 45, op 9 t3 45 x7, op 369 t4 7, op 174 t4 15/44 (engine: 10 s + 1 s/level) | confused 450 ticks | engine-driven: one engine roll per turn (`[tbc] confusion_turns`), no orders; r6 | swirl glows (op 9 x7) on each victim as long as the confusion, gone with it | rolls per turn = 1; glow end = state end | vetted |
| SPWI502 | Cone of Cold (paralysis) | op 109 t0 7 (105 ticks), op 12 t4 100, op 371 t3 5, op 369 + 174 t4 100, op 353 t0 10 | 10d4+10 at +100, paralysed 105 ticks | damage in C (R2: 100 = now); D1: loses 1 turn | the cone and its 100-tick frost burst with the damage, same tick ±2, in C | HP tick = burst tick; 1 turn lost | vetted |
| SPWI603 | Howl of Pandemonium | CPsSpellHowlOfPandemonium op 45 stun by HD (random), op 353 tint; SPL op 89 t0 10, op 369/138/174 t1 | foes stunned by HD | stunned foes lose their turns (D1); icon from the spell while the wind is out | the wind crosses the screen in C, the tint 10 s on world time | stun length per HD vs real time | vetted |
| SPWI705 | Stygian Ice Storm | op 12 t4 75 (8d8), op 109 t0 4, op 371 t0 5, op 373 t4 65, op 269 t4 70, op 174 t4 70; projectile confusion op 128 | 8d8 at +75 with the ice drop at +65 and shake at +70; paralysed 60 ticks; confused | all in C (`SyncSpellOnsets`); confusion as 4.2 Confusion | ice drop, shake and damage within 12 ticks of each other in C, both modes | HP tick vs drop tick | vetted |
| SPWI805 | Power Word, Blind | CPsSpellPowerWordBlind op 74 + op 9 by HP pool (100 HP) | blind | r23 on a 50 HP foe (D1: 23 turns) | glow pulse on each blinded | `-FoeHp 50` | vetted |
| SPIN101 | Litany of Curses (Morte) | berserk at Morte, -2 AC/hit/dmg, 10 s/level, 2 s stun | 2100 ticks at 14 | stun 2 s in Morte's turn; r28; the victim attacks Morte on its turns | curse words/picture on the victim | as plan row | vetted |

### 4.3 Attached spell objects (R5)

| Res | Spell | Times it | Real time | Turn-based | Visual | Checks | Known |
|---|---|---|---|---|---|---|---|
| SPPR106 | Protection from Evil | op 375 (PROT) t4 15 delay; 10 s/level | AC -2, saves +2 for 2100 ticks | r28; ends at the 29th own turn start | the protection glow on the caster all 28 turns, gone the same tick | AC/glow end | vetted |
| SPPR302 | Flamewalk | op 375 (FTRL) t4 5; 10 s + 10 s/level | +50 % fire resistance 2250 ticks | r30 | flame aura | resistance on Morte (0 -> 50) | vetted |
| SPWI102 | Armor | op 375 type 7 t1 (until destroyed) | base AC 6 until enough damage | icon with no rounds; ends on the hit that breaks it, in that hitter's turn | armour shimmer on while it lasts, gone on the breaking hit | breaking hit tick = gone tick | vetted |
| SPWI111 | Shield | op 375 type 1 t4 30; 25 s/level | AC -3, saves +1, MM immunity 7500 ticks | r100 | shield picture all turns | Magic Missile refused all 100 turns | vetted |
| SPWI119 | Submerge the Will | op 375 type 15 t4 30; 12.5 s/level (engine) | AC -4, saves +1 3750 ticks | r50 | the shield (a 29-tick onset: now, in C, not round-clocked: F8) | starts in C | vetted (tbc_decay) |
| SPWI203 | Black-Barbed Shield | op 375 type 2 t1; 10-30 s random | attackers take 1d6 per melee hit | r*; each hit hurts on the same tick | barbs picture; 3 s tint moment | attacker HP on the hit tick | vetted |
| SPWI209 | Pain Mirror | op 375 type 3 t1; 5 s/level or the first hit | first melee hit reflected | r20 or gone on the first hit, in the hitter's turn | mirror on until then | gone tick | vetted |
| SPWI304 | Cloak of Warding | op 375 type 0 t4 22, op 369 t1 45; absorbs 3d4 + level | 100 s or the absorb pool | r20 or gone when the pool is used | cloak picture until then | absorbed amounts | vetted |
| SPWI312 | Infernal Shield | op 375 type 14 t4 22, op 369 t1 45; 5 s/level | fire resistance +150 1500 ticks | r20 | fire shield | Ignus' fire heals | vetted |
| SPWI314 | Balance in All Things | op 375 type 16 t1; level/4 hits or 100 s | 5 reflected hits | r20, gone after the 5th hit | balance picture | 5 reflections then gone | vetted |
| SPWI601 | Antimagic Shell | op 375 type 8 t0 300, op 353 t0 3 | immune to magic 4500 ticks, re-applies 60-tick resistances | r60; the resistances must be up in every enemy turn and are allowed to lapse only inside the caster's own turn start step | the shell picture continuous | `-During`: MR 100 in each foe turn | vetted |
| SPWI704 | Guardian Mantle | op 375 t4 30, op 174 t4 15..50 (seven sounds), op 369 t1; 50 s + 5 s/level | deflects physical attacks 2250 ticks | r30 | mantle picture; the seven sounds at +15..+50 (F0) on world time, none held to a later turn | attacks blocked T1..T30 | vetted |
| SPWI902 | Conflagration (the flames) | op 375 t0 10 (kind 13 attached flames on each victim), 2d6 per pulse, 50 s; spreads 10 ft | a burn every ROUND_LENGTH (F4) for 750 ticks | one burn at each victim turn start (`PulseAfterShift`), 10 rounds | the flames on each victim burn (animate) in every turn, gone with the last pulse | burns per victim round = 1 (2 only when a burning neighbour's turn reaches it: vanilla spread) | vetted; movie part: `tbc_conflagration.lua` |
| SPWI602 | Globe of Invulnerability | CPsSpellGlobeOfInvulnerability re-applies op 102 t0 3 x4 while inside; op 9 t0 4, op 353 t0 7 | spells of level 1-4 refused while inside | paced as a lingering object (one round of ticks per caster round); one steady icon; level 4 refused, level 5 lands in every turn | the globe sphere: visible and animating in every turn (D3), gone with the protection | refusal in a foe's turn at round 1 and at the last round | vetted (pacing fix) |

### 4.4 Hardcoded projectiles that stay in the world (R6, R7): the user's two reports

**SPWI212 Swarm Curse** (CPsSpellSwarmCurse, projectile 218; SPL: op 370 t4 4 / t4 5 / t4 1 / t1 / t0 15, op 60 t0 15 x2).

| Mode | Expected (strict) | Checks | Known / suspect |
|---|---|---|---|
| Real time (A/B vanilla) | It flies (TRAVEL) to the target and lands. Its counter starts (F2: 225 at level 20 = 15 s). Hits at +75, +150, +225 ticks after landing: 1d4 + level/3 each (7-10 at 20), none on landing. The victim cannot cast for 15 s (op 60, 100 %). Then the insects fly off and are gone. | P1: landing tick, each hit tick (HP log) and the S030SWEX/hit picture tick; the op 370 pictures' start ticks; op 60 end tick. Mod vs `deploy -Remove` on the same save: every tick equal ±1 | The user sees the visual "at a wrong time, or delayed" in real time too: compare the op 370 pictures' delays (4, 5, 1: F0 unit) with the landing tick. If they are timed from the cast and not from the landing they play while the swarm is still flying, in vanilla too (then note `vanilla`) |
| Turn-based, cast turn | The cast and the flight in C; it lands in C. Under D2 no hit in C, and the caster's turn ends as soon as it landed (no 75-tick wait). Icon r3 debuff on the victim from the landing. | C length after landing (ticks); HP of the victim through C = no change | **Today: the first hit comes 75 ticks after landing inside C, the caster's turn waits for it: the user's "hits later in the same turn".** Not wrong by the old rule, wrong by D2 |
| Turn-based, rounds 1-3 | One hit at each of the victim's turn starts (T1, T2, T3), the same dice; the victim cannot cast in T1-T3 and can in T4; icon r3, r2, r1, gone after the 3rd hit | hits = 3, each at a victim turn start (combat.log), 0 in anyone else's turn; a cast attempt in T3 fails, in T4 works | Today: hits 75 ticks into each caster turn |
| Turn-based, the end | After the 3rd hit the swarm flies off on world time at once (no wait for the caster's next turn) | the projectile gone within ~1 s of the last hit | Fixed on branch `fix/hit-chance-swarm-shroud` (not on main), not run in game |
| Visual, both modes | The insect cloud swirls around the victim from landing to the flight off, animating every frame in every creature's turn (D3); each hit's picture and sound (S030SWEX) on the hit tick ±2; the op 370 15-second picture ends with the swarm, not before and not a round after | P3: frame index advancing in a foe's turn; P1 hit picture tick = HP tick | Suspect: the gate (`SetProjectileGate`) stops its AIUpdate whole, so the cloud freezes in other turns; its SPL pictures run on world time (R3) while the hits are round-clocked, so they drift apart: the user's "visual at the wrong time" |

**SPWI408 Shroud of Shadows** (CPsSpellShroudOfShadows, projectile 229; SPL op 353 t0 4: a 4 s tint).

| Mode | Expected (strict) | Checks | Known / suspect |
|---|---|---|---|
| Real time (A/B vanilla) | The shroud (its resources per `resources/re/pssum.md`: SHROU03, SHROU05, S048CRTR) wraps the caster from the cast; AC -3 (op 0 from the projectile, F1: 5-20 s + 10 s, random) for its rolled time; the shroud stays exactly as long as the AC and goes on the same tick; the tint is a 60-tick moment | P1 shroud start/stop ticks, `PSTF_Effects` op 0 end tick; mod vs `deploy -Remove`: same ticks ±1, same look | **The user's report: looks broken in real time.** First find out whether vanilla does the same (A/B). If only the mod: suspects are things that touch effect pictures outside a fight: HD effects (`[hires] effects`), effect lighting/glow (`vfxglow.tsv`, `[lighting]`), `block_vfx`, the spell area preview, cast chants (SSHADOW in `cast_chant_table.h`). Bisect with `tools\with_ini.ps1 -Set` one module off at a time |
| Turn-based | Cast in C, the turn ends normally after the cast (the shroud holds no turn). AC -3 covers N = ceil(rolled/5) of the caster's own turns (r4 seen); the shroud is drawn in every turn of everyone, animating, and disappears at the same caster turn start the AC goes | log `stays on its caster`, C length, AC at each own turn start, shroud gone tick = AC gone tick | Main: the projectile counted as in flight, held the caster's turn up to the 300-tick cap and played its whole life on world time: the shroud ended long before the AC. Branch fix not on main, not run in game |

**Other lingering / staying projectiles**

| Res | Spell | Real time | Turn-based | Visual | Checks | Known |
|---|---|---|---|---|---|---|
| SPWI701 | Acid Storm (projectile 247, CProjectileArea) | acid cloud: no hit on the cast tick; hits on its pulses for 30 s | one acid step at each victim turn start (R4/D2), r5 counting from the first step | the cloud stays and animates over the area in every turn; each step's splash with its HP change | steps per victim round = 1; cloud gone with the last step | vetted (DOT at the victim's turn start) |
| SPWI113 | Missile of Patience | hovers until the caster clicks a target, 3 shots | hovers across turns; a shot only in the caster's turn; gone after 3 | hovering missile animates in every turn, does not freeze | `tbc_mop.lua` | vetted |
| SPWI901 | Celestial Host | a ~40 s cinematic | the caster's turn holds it start to end (cap 20 rounds); nothing else acts meanwhile | every stage plays; no stage cut | stage count | vetted |
| SPWI902 | Conflagration (movie) | the movie, then the flames (4.3) | the movie belongs to the caster's turn from first to last frame | not dark/frozen after the movie | `tbc_conflagration.lua` | fixed 2026-12-23 |
| SPWI501 | Cloudkill | one sweep, each target hit once (the PRO's repeat is unused) | as real time, in C | the cloud sweeps and is gone by the end of C | 1 hit | measured (S135) |

### 4.5 Delayed hits and damage over time (R2, R4)

| Res | Spell | Times it | Real time | Turn-based | Visual | Checks | Known |
|---|---|---|---|---|---|---|---|
| SPWI201 | Adder's Kiss | op 374 t4 3 (casting feature), the snake's series on 75-tick steps | 2-8 on the hit, then one every 5 s, 1 + level/3 hits in all (7 at 20) | first hit in C, then one at each victim turn start, 7 in all | the snake circles 60 ticks before it flies (C waits); each later hit's picture on the HP tick | hits and their turns (tbc_decay phase C) | vetted |
| SPWI202 | Black-Barbed Curse | op 12 t4 35, op 371 t4 15, op 174 t4 30 / 5, op 353 t0 3 | 4d4 at +35 | in C (resolves now) | barbs at +15, damage at +35, sounds at +5/+30 (F0), all in C | HP tick vs barbs tick | vetted |
| SPWI309 | Vampiric Touch | op 383 t4 60, op 371 t4 7/30/70, op 174 t4 30/70, op 354 t4 60 | 10d6 drained at +60 | in C | the drain picture at +7..+70 on world time, the last (+70) may finish after C ends: allowed (R3), but it must not wait for the next turn | HP of both on the same tick | vetted |
| SPWI505 | Desert Hell | op 12 t4 30/60/90/120 + op 110 t4 30..150, op 369 t3 10, op 347 t1, op 174 t4 10 | four 1d10 hits | all four in C (series synced, F1 fix) | the heat wave with each hit, in C; op 110's role (t4 30..150) from `ieres.py spl SPWI505` before the run | 4 hits in C | vetted |
| SPWI803 | Deathbolt | CPsSpellDeathBolt ~280 ticks of flight; op 13 / 12 t4 15 | death on a failed save else 10d6 | the turn holds `kSpellLandTicks` until its effects arrive (they came a turn late once) | the bolt, then the death/hit on the same tick | effects in C | vetted |
| SPWI909 | Power Word, Kill | op 13 t4 15, op 138 t1 70, op 269 t1 65, op 138 t4 15 | death of a <= 120 HP creature at +15 | in C | the death animation | in C | vetted |
| SPWI301 | Ball Lightning | op 374 t1 (CPsSpellBallLightning) | up to 4 balls | all in C | balls fly in C | hits in C | vetted |
| SPIN104 | Sensory Touch | onset | wounds moved | in Grace's turn | - | target +n, Grace -n | vetted |
| SPIN107 | Kiss | onset | drain 2d4 | in Grace's turn | - | target -n, Grace +n | vetted |

### 4.6 Other clocks (R10, R11)

| Id | What | Real time | Turn-based | Checks | Known |
|---|---|---|---|---|---|
| C1 | Script timers (StartTimer / StartRandomTimer) | 1 s per 15 own AI ticks | one round of timer time per round (`TimerClock`) | the Transcendent One's StartTimer(2,30) ends in 6 rounds | fixed |
| C2 | Casting aura (no new spell until ROUND_LENGTH after a cast) | 51 ticks | stepped by the round between turns (`StepCastAura`) | a second cast possible on the next own turn | fixed |
| C3 | Natural regeneration (TNO REGENERATION_RATE_NAMELESS) | per its rate in world ticks | the stamp shifted like effects: the same HP per round as 75 ticks give | HP per round in a long fight | not measured |
| C4 | Missed Ice Knives on the ground | 5 s | melt at the caster's next turn start | `[tbc] ice_knife` | fixed |
| C5 | Fight start with an effect already running (cast before the fight) | - | ticks left kept: the icon shows ceil(left/75) at once, no reset to the full time, no jump | Blessing cast 10 s before a fight: r4 at the first turn | not measured |
| C6 | Fight end with an effect running | - | from the end on, world time from the ticks left | Shield up when the fight ends: ends 15 x (rounds left x 5) ticks later ±75 | not measured |
| C7 | A creature that joins mid-fight with an effect on it | - | its first turn start in the fight is its first step | icon rounds | not measured |
| C8 | Save and load mid-effect, mid-fight and out of one | effects resume with their ticks | the fight ends at load (S109); effects resume with their ticks | icon rounds before/after | not measured |
| C9 | Pause, a screen open (inventory, journal) mid-effect | nothing ages | nothing ages; no visual jumps on close | ticks left before/after | partly (S116) |

### 4.7 Items, creature spells and EFF files (from `docs/duration_audit.tsv`)

Step 0 of this section: on the dev PC `python -I tools/duration_list.py tsv`, commit `docs/duration_audit.tsv`, and
paste `python -I tools/duration_list.py summary` here. Every row of the TSV is checked by the rule of its class, with
the item used by a party member in a turn-based fight (the S130 item suite already uses each one once) and by a foe
where a foe can use it. The class table:

| Class (TSV) | Rule | Real time | Turn-based | Visual | Checks per row |
|---|---|---|---|---|---|
| timed | R1, R9 | lasts 15 x D ticks | on in the use turn; D1 rounds; icon down one per owner turn | any lasting picture ends with it (D4) | stat at use, at each owner turn start, the end turn |
| disable | R8 | as timed | lose-turn or engine-driven as R8, D1 count | the state's pose/glow for the whole time | turns lost = N |
| periodic | R4 | a pulse every N ticks | one per owner round, never in another creature's turn | each pulse's picture with its HP change | pulses per round = 1; total pulses = real-time total |
| attached | R5 | stamp | stamp on the round clock; pulse once per owner round | object picture continuous | as 4.3 |
| onset-now | R2 | at +D | in the use turn; the turn waits | with its visual ±12 ticks | in the use turn |
| onset-round | R2 | at +D | at the owner's turn start ceil(D/75) rounds on | its picture at that moment, not earlier | the turn it lands |
| pres-delayed, pres-moment | R3 | world time | world time, no wait, never in a later turn | - | start tick |
| pres-lasting | R3, D4 | with its effect | with its effect | ends with it | end tick vs its effect's end tick |

Named items to check first (known users of these classes): the Whispering Flask (op 146 casts SPPR201 Aid: its sparkle
and sound, 11.2), the Bone Charm (op 369 1 s sparkle: a moment), the potions and charms with op 98 regeneration, the
weapons with op 25 poison (S132), the thrown Ice Knife BDIKNIFE, the tattoos and rings (equipped: no clock, S131),
the Celestial Host scrolls, Abyssal Fury, Rune of Torment, Shackles of Light. Creature spells: DHELL, HOWL, LITANY,
SSHADOW (a creature's Shroud of Shadows: as 4.4), STR, the trap spells SPWI001-010, PRAYERB/G, SPWI108A.

### 4.8 Instant spells: visual timing only

Cure Light/Moderate/Serious/Critical Wounds, Heal, Raise Dead (SPPR502, SPIN108), Spiritual Hammer, Call Lightning,
Magic Missile, Tongues of Flame, Reign of Anger, Blood Bridge, Infernal Orb, Elysium's Tears, Ax of Torment, Fiery Rain,
Force Missiles, Elemental Strike, Fire and Ice, Chain Lightning Storm, Blade Storm, Meteor Storm Bombardment, Ignus'
Fury, Mechanus Cannon, Elysium's Fires, Abyssal Fury, Rune of Torment, Skull Mob (SPIN102), Identify, Knock, Remove
Curse, Speak with Dead, Stories-Bones-Tell. One rule for all: every picture and sound starts in C at the same tick as
in real time ±2 (A/B), every hit's picture is on its HP tick ±2, no picture or sound plays in a later turn, and C ends
only after the last one (`TurnWaitsForSpell`). Delayed sparkles and sounds (op 369/174 t4 5, 15) play on world time even
if C ends first. Speak with Dead, Knock, Remove Curse, Raise Dead, Hold Undead: set up first (corpse, lock, cursed item,
dead ally, undead), `BLOCKED` until then.

### 4.9 Spell by spell: the round-by-round timeline

Each spell has its own table. **C** = the cast turn (the caster's turn), **the hit** = the tick the spell lands
(its projectile arrives or the cast completes). "Own turn" = a turn of the creature the effect is on, counted from
the first one after it landed (D1). A cell with ticks in the real-time column is the vanilla reference, measured from
the hit; the A/B with `deploy -Remove` must give the same ticks ±1. Delays marked (F0) are in the unit F0 settles: in
ticks they play within a second of the hit, in seconds 15x later; fill the real number in after F0. A visual is one
of: **moment** (shorter than 72 ticks: plays out on world time, never into a later turn), **delayed** (starts that
long after the hit on world time, even if C has ended), **lasting** (shown while the effect lasts, animating in every
turn; ends as D5 says), **hit** (with an HP change: same tick ±2). What a spell's own SPL rows draw is named by opcode
(op 369/370/371/373 a picture, op 174 a sound, op 8/9 a glow, op 353 a screen tint, op 138 an animation, op 269 a
shake, op 347 the camera); the resources come from `ieres.py spl RES` at step 0.

##### 4.9.1 Timed buffs and debuffs

#### SPPR101 Blessing

On: allies in 70 ft, the caster too. Does: +1 to hit, +1 to all saves (HITBONUS +1, saves -1). Lasts 30 s = 450 ticks = **6 rounds** (N = 6).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C | 0: on | on at the hit, inside C; icon r6 | sparkle (op 369) and sound (op 174) on each ally, **delayed** +8 (F0), once; no lasting visual |
| Rest of C, and everyone's turns until its own | running down | stays on; its ticks do not run down while others act | nothing of it left to see once its moments and delayed pictures have played (world time) |
| Its 1st own turn (on any creature but the caster) | - | on, icon r6 (D1: no round taken off at the first own turn start after it landed) | as above |
| Its own turns 2 to 6 | - | on; icon r5 down to r1, one less at each own turn start | as above |
| Start of its own turn 7 | 450: off | gone at the turn start, before it acts; it has had exactly 6 own turns with it | nothing to see; the numbers change back on this tick |
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r6 | as above |
| The caster's own turns 2 to 6 | - | on; icon r5 down to r1 | as above |
| Start of the caster's own turn 7 | 450: off | gone before it acts (6 own turns in all, C included) | nothing to see; the numbers change back on this tick |

#### SPPR103 Curse

On: foes in 50 ft. Does: -1 to hit and damage, -1 saves; a second Curse does not add. Lasts 30 s = 450 ticks = **6 rounds** (N = 6).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C | 0: on | on at the hit, inside C; icon r6 | two pictures (op 369) and a sound (op 174) on each foe, **delayed** +8 (F0); no lasting visual |
| Rest of C, and everyone's turns until its own | running down | stays on; its ticks do not run down while others act | nothing of it left to see once its moments and delayed pictures have played (world time) |
| Its 1st own turn | - | on, icon r6 (D1: no round taken off at the first own turn start after it landed) | as above |
| Its own turns 2 to 6 | - | on; icon r5 down to r1, one less at each own turn start | as above |
| Start of its own turn 7 | 450: off | gone at the turn start, before it acts; it has had exactly 6 own turns with it | nothing to see; the numbers change back on this tick |

#### SPPR104 Detect Evil

On: the caster. Does: evil creatures in sight are highlighted (op 376; 50 s + 25 s/level, capped at 300 s). Lasts 300 s = 4500 ticks = **60 rounds** (N = 60).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r60 | op 354 at the hit; the evil highlight comes on at the hit on every evil creature in sight |
| Rest of C, and everyone else's turns | running down | stays on; nothing runs down while others act | the highlight stays on every evil creature in sight, in every turn, never flickers between turns |
| The caster's own turns 2 to 60 | - | on; icon r59 down to r1 | as above |
| Start of the caster's own turn 61 | 4500: off | gone before it acts (60 own turns in all, C included) | the highlight goes on this tick |

#### SPPR105 Halo of Lesser Revelation

On: hostiles in the area (projectile 259). Does: AC +2, no save (20 s/level). Lasts 4200 ticks = **56 rounds** (N = 56).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C | 0: on | on at the hit, inside C; icon r56 | area flash (op 373) at the hit; outline glow (op 9, 3 s = 45 ticks) is a **moment**: gone 45 ticks after the hit in both modes, never looping into a later turn |
| Rest of C, and everyone's turns until its own | running down | stays on; its ticks do not run down while others act | no lasting visual (the glow is a moment) |
| Its 1st own turn | - | on, icon r56 (D1: no round taken off at the first own turn start after it landed) | as above |
| Its own turns 2 to 56 | - | on; icon r55 down to r1, one less at each own turn start | as above |
| Start of its own turn 57 | 4200: off | gone at the turn start, before it acts; it has had exactly 56 own turns with it | nothing to see |

#### SPPR201 Aid

On: one creature. Does: +1 hit/damage/saves, +8 max HP and HP (10 s + 10 s/level). Lasts 150 s = 2250 ticks = **30 rounds** (N = 30).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C | 0: on | on at the hit, inside C; icon r30 | sparkle (op 369) **delayed** +5, sound (op 174) **delayed** +15 (F0) |
| Rest of C, and everyone's turns until its own | running down | stays on; its ticks do not run down while others act | nothing of it left to see once its moments and delayed pictures have played (world time) |
| Its 1st own turn (on any creature but the caster) | - | on, icon r30 (D1: no round taken off at the first own turn start after it landed) | as above |
| Its own turns 2 to 30 | - | on; icon r29 down to r1, one less at each own turn start | as above |
| Start of its own turn 31 | 2250: off | gone at the turn start, before it acts; it has had exactly 30 own turns with it | no visual; the 8 max HP and the HP above the new max go on this tick (not below 1 HP) |
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r30 | as above |
| The caster's own turns 2 to 30 | - | on; icon r29 down to r1 | as above |
| Start of the caster's own turn 31 | 2250: off | gone before it acts (30 own turns in all, C included) | no visual; the 8 max HP and the HP above the new max go on this tick (not below 1 HP) |

#### SPPR303 Prayer

On: friends and foes within 60 ft of the caster. Does: friends +1 hit/damage/saves, foes -1 hit/damage. An aura (op 378, 5 s/level = 70 s = 1050 ticks = **14 rounds**) that re-applies itself every round.

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: the aura starts; everyone in range gets it | aura on the caster, icon r14; everyone in range gets it at once, inside C (its first pulse is in C) | flash (op 373) and sparkle (op 369) **delayed** +5, sound (op 174) **delayed** +25 (F0) |
| Rest of C, others' turns | a pulse every 75 ticks | no pulse in anyone else's turn | - |
| The caster's own turns 2 to 14 | pulses at 75, 150 ...  | one pulse at each of the caster's turn starts: whoever is in range then gets it for that round, whoever left keeps it until the end of its pulse (as vanilla does: A/B) | - |
| Start of the caster's own turn 15 | 1050: off | aura gone; the last pulse's effects go with it | - |
| Count | 14 pulses | 14 pulses (the same as real time: must match) | - |

#### SPWI103 Minor Embalming

On: the Nameless One only (refused on others). Does: +2d4 HP, AC +1. Lasts 150 s = 2250 ticks = **30 rounds** (N = 30).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r30 | embalm animation (op 138), picture (op 369) and sound (op 174), **delayed** +15 (F0); the animation plays once and does not hold his turn |
| Rest of C, and everyone else's turns | running down | stays on; nothing runs down while others act | nothing of it left to see once its moments and delayed pictures have played (world time) |
| The caster's own turns 2 to 30 | - | on; icon r29 down to r1 | as above |
| Start of the caster's own turn 31 | 2250: off | gone before it acts (30 own turns in all, C included) | nothing to see; the numbers change back on this tick |

#### SPWI205 Greater Embalming

On: the Nameless One only. Does: +2 HP per level (40), AC -2. Lasts 300 s = 4500 ticks = **60 rounds** (N = 60).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r60 | as Minor Embalming, a second sound **delayed** +30 (F0) |
| Rest of C, and everyone else's turns | running down | stays on; nothing runs down while others act | nothing of it left to see once its moments and delayed pictures have played (world time) |
| The caster's own turns 2 to 60 | - | on; icon r59 down to r1 | as above |
| Start of the caster's own turn 61 | 4500: off | gone before it acts (60 own turns in all, C included) | nothing to see; the numbers change back on this tick |

#### SPWI104 Fist of Iron

On: the caster. Does: fists +3/+6 and 100 % spell failure (5 s + 5 s/level). Lasts 105 s = 1575 ticks = **21 rounds** (N = 21).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r21 | animation (op 138) **delayed** +5 and +20, picture (op 369) +15, sound (op 174) +9 (F0); fist glow (op 8, t3) comes on after its delay and is **lasting** |
| Rest of C, and everyone else's turns | running down | stays on; nothing runs down while others act | the lasting visual keeps animating on world time in every creature's turn (D3); moments and delayed pictures run out on world time |
| The caster's own turns 2 to 21 | - | on; icon r20 down to r1 | as above |
| Start of the caster's own turn 22 | 1575: off | gone before it acts (21 own turns in all, C included) | the fist glow ends on this tick; a cast now works again (it failed in every turn before) |

#### SPWI114 Friends

On: the caster. Does: CHR +2d4 (5-20 s + 5 s/level, random: 1650-1800 ticks). Lasts 1800 ticks = **24 rounds** (N = 24).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r24 | sparkle (op 369, t3) and glow (op 8, t3): **lasting**, from their delay to the end of the CHR bonus |
| Rest of C, and everyone else's turns | running down | stays on; nothing runs down while others act | the lasting visual keeps animating on world time in every creature's turn (D3); moments and delayed pictures run out on world time |
| The caster's own turns 2 to 24 | - | on; icon r23 down to r1 | as above |
| Start of the caster's own turn 25 | 1800: off | gone before it acts (24 own turns in all, C included) | sparkle and glow end on this tick, not before and not after (the fixed bug: the sparkle outlived it) |

#### SPWI117 Seeking Flames

On: foes (projectile 257). Does: -1 to hit, -1 saves. Lasts 30 s = 450 ticks = **6 rounds** (N = 6).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C | 0: on | on at the hit, inside C; icon r6 | flames picture (op 369, t3) and glow (op 9, t3) on each foe: **lasting**, 30 s with the debuff |
| Rest of C, and everyone's turns until its own | running down | stays on; its ticks do not run down while others act | the lasting visual keeps animating on world time in every creature's turn (D3); moments and delayed pictures run out on world time |
| Its 1st own turn | - | on, icon r6 (D1: no round taken off at the first own turn start after it landed) | as above |
| Its own turns 2 to 6 | - | on; icon r5 down to r1, one less at each own turn start | as above |
| Start of its own turn 7 | 450: off | gone at the turn start, before it acts; it has had exactly 6 own turns with it | flames and glow end on this tick (an icon of 48 rounds was seen once: check r6) |

#### SPWI118 Scripture of Steel

On: allies (projectile 256). Does: +1 to hit, +1 saves. Lasts 30 s = 450 ticks = **6 rounds** (N = 6).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C | 0: on | on at the hit, inside C; icon r6 | sparkle (op 369) **delayed** +8 (F0); no lasting visual |
| Rest of C, and everyone's turns until its own | running down | stays on; its ticks do not run down while others act | nothing of it left to see once its moments and delayed pictures have played (world time) |
| Its 1st own turn (on any creature but the caster) | - | on, icon r6 (D1: no round taken off at the first own turn start after it landed) | as above |
| Its own turns 2 to 6 | - | on; icon r5 down to r1, one less at each own turn start | as above |
| Start of its own turn 7 | 450: off | gone at the turn start, before it acts; it has had exactly 6 own turns with it | nothing to see; the numbers change back on this tick |
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r6 | as above |
| The caster's own turns 2 to 6 | - | on; icon r5 down to r1 | as above |
| Start of the caster's own turn 7 | 450: off | gone before it acts (6 own turns in all, C included) | nothing to see; the numbers change back on this tick |

#### SPWI214 Luck

On: one creature. Does: LUCK +2..8 (one of seven rows). Lasts 100 s = 1500 ticks = **20 rounds** (N = 20).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C | 0: on | on at the hit, inside C; icon r20 | op 354 at the hit; sparkle (op 369) and sound (op 174) **delayed** +15 (F0) |
| Rest of C, and everyone's turns until its own | running down | stays on; its ticks do not run down while others act | nothing of it left to see once its moments and delayed pictures have played (world time) |
| Its 1st own turn (on any creature but the caster) | - | on, icon r20 (D1: no round taken off at the first own turn start after it landed) | as above |
| Its own turns 2 to 20 | - | on; icon r19 down to r1, one less at each own turn start | as above |
| Start of its own turn 21 | 1500: off | gone at the turn start, before it acts; it has had exactly 20 own turns with it | nothing to see; the numbers change back on this tick |
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r20 | as above |
| The caster's own turns 2 to 20 | - | on; icon r19 down to r1 | as above |
| Start of the caster's own turn 21 | 1500: off | gone before it acts (20 own turns in all, C included) | nothing to see; the numbers change back on this tick |

#### SPWI216 Blur

On: the caster. Does: AC -3, saves +1, STATE_BLUR (15 s + 5 s/level). Lasts 115 s = 1725 ticks = **23 rounds** (N = 23).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r23 | the blur look (op 65) comes on at the hit: **lasting** |
| Rest of C, and everyone else's turns | running down | stays on; nothing runs down while others act | the lasting visual keeps animating on world time in every creature's turn (D3); moments and delayed pictures run out on world time |
| The caster's own turns 2 to 23 | - | on; icon r22 down to r1 | as above |
| Start of the caster's own turn 24 | 1725: off | gone before it acts (23 own turns in all, C included) | the blur look ends on this tick |

#### SPWI211 Strength

On: one creature (projectile 223). Does: STR +1d8 for a fighter (the engine's long duration: 1200 rounds). Lasts 90000 ticks = **1200 rounds** (N = 1200).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C | 0: on | on at the hit, inside C; icon r1200 | sparkle (op 369) at the hit, sparkle and sound **delayed** +5 (F0) |
| Rest of C, and everyone's turns until its own | running down | stays on; its ticks do not run down while others act | nothing of it left to see once its moments and delayed pictures have played (world time) |
| Its 1st own turn (on any creature but the caster) | - | on, icon r1200 (D1: no round taken off at the first own turn start after it landed) | as above |
| Its own turns 2 to 1200 | - | on; icon r1199 down to r1, one less at each own turn start | as above |
| Start of its own turn 1201 | 90000: off | gone at the turn start, before it acts; it has had exactly 1200 own turns with it | nothing to see; the numbers change back on this tick |
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r1200 | as above |
| The caster's own turns 2 to 1200 | - | on; icon r1199 down to r1 | as above |
| Start of the caster's own turn 1201 | 90000: off | gone before it acts (1200 own turns in all, C included) | nothing to see; the numbers change back on this tick |

#### SPWI219 Power of One

On: one creature (projectile 287). Does: STR +1d8+1 for a fighter (600 rounds); its effects have no parent: the icon must still say Power of One. Lasts 45000 ticks = **600 rounds** (N = 600).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C | 0: on | on at the hit, inside C; icon r600 | sound (op 174) and sparkle (op 369) at the hit, again **delayed** +5 (F0) |
| Rest of C, and everyone's turns until its own | running down | stays on; its ticks do not run down while others act | nothing of it left to see once its moments and delayed pictures have played (world time) |
| Its 1st own turn (on any creature but the caster) | - | on, icon r600 (D1: no round taken off at the first own turn start after it landed) | as above |
| Its own turns 2 to 600 | - | on; icon r599 down to r1, one less at each own turn start | as above |
| Start of its own turn 601 | 45000: off | gone at the turn start, before it acts; it has had exactly 600 own turns with it | nothing to see; the numbers change back on this tick |
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r600 | as above |
| The caster's own turns 2 to 600 | - | on; icon r599 down to r1 | as above |
| Start of the caster's own turn 601 | 45000: off | gone before it acts (600 own turns in all, C included) | nothing to see; the numbers change back on this tick |

#### SPWI406 Improved Strength

On: one creature (projectile 228). Does: STR + class dice (5 s/level). Lasts 100 s = 1500 ticks = **20 rounds** (N = 20).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C | 0: on | on at the hit, inside C; icon r20 | screen tint (op 353, 4 s = 60 ticks) is a **moment**; sparkle and sound (op 369, 174) at the hit |
| Rest of C, and everyone's turns until its own | running down | stays on; its ticks do not run down while others act | nothing of it left to see once its moments and delayed pictures have played (world time) |
| Its 1st own turn (on any creature but the caster) | - | on, icon r20 (D1: no round taken off at the first own turn start after it landed) | as above |
| Its own turns 2 to 20 | - | on; icon r19 down to r1, one less at each own turn start | as above |
| Start of its own turn 21 | 1500: off | gone at the turn start, before it acts; it has had exactly 20 own turns with it | nothing to see; the numbers change back on this tick |
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r20 | as above |
| The caster's own turns 2 to 20 | - | on; icon r19 down to r1 | as above |
| Start of the caster's own turn 21 | 1500: off | gone before it acts (20 own turns in all, C included) | nothing to see; the numbers change back on this tick |

#### SPWI311 Zerthimon's Focus

On: the caster. Does: critical chance +3 (op 301, t3; 5 s/level). Lasts 100 s = 1500 ticks = **20 rounds** (N = 20).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r20 | picture (op 369) **delayed** +7, sound +10 (F0); focus glow (op 8, t3) **lasting** from its delay |
| Rest of C, and everyone else's turns | running down | stays on; nothing runs down while others act | the lasting visual keeps animating on world time in every creature's turn (D3); moments and delayed pictures run out on world time |
| The caster's own turns 2 to 20 | - | on; icon r19 down to r1 | as above |
| Start of the caster's own turn 21 | 1500: off | gone before it acts (20 own turns in all, C included) | the glow ends on this tick; crit back to normal |

#### SPWI504 Enoll Eva's Duplication

On: the caster. Does: attacks per round x2 (op 1), op 357 and op 375 for 120 s (the SPL, not the text's 60). Lasts 120 s = 1800 ticks = **24 rounds** (N = 24).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r24 | screen tint (op 353, 3 s) a **moment**; whatever op 357/375 draw (`ieres.py spl SPWI504`): **lasting** |
| Rest of C, and everyone else's turns | running down | stays on; nothing runs down while others act | the lasting visual keeps animating on world time in every creature's turn (D3); moments and delayed pictures run out on world time |
| The caster's own turns 2 to 24 | - | on; icon r23 down to r1 | as above |
| Start of the caster's own turn 25 | 1800: off | gone before it acts (24 own turns in all, C included) | the lasting visual ends on this tick (D5) |
| Each own turn | - | it swings as its stat says (2, 3, 2 ...) in every one of its 24 turns | - |

#### SPWI308 Tasha's Unbearable Derisive Laughter

On: foes in the area (CPsSpellTashasLaughter). Does: a laugh that stops all action (op 356, 45 ticks), then AC +2, -2 hit, -2 damage (op 0/73/278, t3, 5 s/level = 100 s = 1500 ticks = **20 rounds**).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: laughing, cannot act for 45 ticks; the penalties start | laugh and penalties on at the hit, in C; icon r20 | tint (op 353, 12 s) on world time; laugh sound (op 174) **delayed** +45 (F0); glow (op 9) and picture (op 373) and sound **lasting / delayed** +45 / +90 (F0) on world time, they play to their end even in other creatures' turns |
| Its 1st own turn | - | **lost** (stop actions: R8) under D1, because the laugh landed on it after its last turn start (45 ticks round up to 1 round); penalties on, r20 | the laugh picture, if still playing, plays on |
| Its own turns 2 to 20 | - | it acts; penalties on, r19 down to r1 | - |
| Start of its own turn 21 | 1500: penalties off | penalties gone before it acts | the 90-tick pictures were over long ago |
| Open | - | today the laugh may cost no turn (N-1: 0) and the penalties once came ~160 ticks after the turn (SPELL_TEST_PLAN §4): both must be seen right | - |

#### SPWI207 Ice Knife (its cold)

On: each foe a knife hits and that fails its save. Does: 1d4 cold and -2 to hit for 3 s per caster level (60 s at 20); several knives stack. Lasts 60 s = 900 ticks = **12 rounds** (N = 12).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C | 0: on | on at the hit, inside C; icon r12 | each knife's hit picture (op 369) on its HP tick (**hit**); a missed knife lies on the ground until the caster's next turn start (R10, C4) |
| Rest of C, and everyone's turns until its own | running down | stays on; its ticks do not run down while others act | nothing of it left to see once its moments and delayed pictures have played (world time) |
| Its 1st own turn | - | on, icon r12 (D1: no round taken off at the first own turn start after it landed) | as above |
| Its own turns 2 to 12 | - | on; icon r11 down to r1, one less at each own turn start | as above |
| Start of its own turn 13 | 900: off | gone at the turn start, before it acts; it has had exactly 12 own turns with it | no visual; THAC0 back by 2 per knife on this tick |

##### 4.9.2 Disables

Under D1 a disable of N rounds costs exactly N of the victim's own turns, **rounded up, so even a 2-second stun costs
one whole turn** (Litany's stun, Stygian Ice Storm's paralysis, Tasha's laugh). Under today's rule the same stun costs
none (N-1 = 0). That is part of the D1 decision.

#### SPWI101 Chromatic Orb (paralysis)

On: one foe, save negates. Does: paralysed (op 109; at level 20 the 40 s row) plus 4d10. Lasts 40 s = 600 ticks = **8 rounds** (N = 8).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on at the hit, inside C; icon r8; the victim's pose/state shows at once | the orb's hit picture on the HP tick (**hit**) |
| Rest of C, others' turns | running down | stays on; no time runs off | the state's pose / glow stays, animating (D3) |
| Its own turns 1 to 8 | - | **lost**: the turn ends at its start, the card greys, log `cannot act: turn lost`; icon r8 down to r1 | the pose / glow on in every one of them |
| Start of its own turn 9 | 600: off | gone at the turn start (read 2 ticks in, LoseTurnCheck); it acts in this turn | the pose / glow ends on this tick; the creature goes back to its idle animation on this tick |

#### SPWI108 Pacify

On: the 2-8 creatures the engine picks (not the clicked one; level <= 6, not good, not undead). Does: stop fighting (op 109 + op 8, no save, 5 x (level + 8) s; SPL op 39/109/215/232 t0 140 with a save); a hit wakes it. Lasts 140 s = 2100 ticks = **28 rounds** (N = 28).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on at the hit, inside C; icon r28; the victim's pose/state shows at once | op 215 picture and op 8 glow on each pacified creature: **lasting** |
| Rest of C, others' turns | running down | stays on; no time runs off | the state's pose / glow stays, animating (D3) |
| Its own turns 1 to 28 | - | **lost**: the turn ends at its start, the card greys, log `cannot act: turn lost`; icon r28 down to r1 | the pose / glow on in every one of them |
| Start of its own turn 29 | 2100: off | gone at the turn start (read 2 ticks in, LoseTurnCheck); it acts in this turn | the pose / glow ends on this tick; the creature goes back to its idle animation on this tick |
| A hit on it in any turn | wakes at once | wakes on the hit tick, in whoever's turn it is; acts at its next own turn | its glow and picture end on the hit tick |

#### SPWI115 Blindness

On: one foe, save negates. Does: THAC0 +4, AC +4, STATE_BLIND (op 74). Lasts 60 s = 900 ticks = **12 rounds** (N = 12).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on at the hit, inside C; icon r12; the victim's pose/state shows at once | tint (op 353, 3 s) a **moment**; picture (op 369) **delayed** +15, sound (op 174) **delayed** +30 (F0) |
| Rest of C, others' turns | running down | stays on; no time runs off | the state's pose / glow stays, animating (D3) |
| Its own turns 1 to 12 | - | it acts, with the penalties; icon r12 down to r1 | the pose / glow on in every one of them |
| Start of its own turn 13 | 900: off | gone at the turn start (read 2 ticks in, LoseTurnCheck); it acts in this turn | no lasting visual; stats back on this tick |

#### SPWI120 Vilquar's Eye

On: one foe, save -1 negates. Does: blind (op 74). Lasts 30 s = 450 ticks = **6 rounds** (N = 6).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on at the hit, inside C; icon r6; the victim's pose/state shows at once | as Blindness |
| Rest of C, others' turns | running down | stays on; no time runs off | the state's pose / glow stays, animating (D3) |
| Its own turns 1 to 6 | - | it acts, with the penalties; icon r6 down to r1 | the pose / glow on in every one of them |
| Start of its own turn 7 | 450: off | gone at the turn start (read 2 ticks in, LoseTurnCheck); it acts in this turn | as Blindness |

#### SPWI213 Horror

On: non-undead in 30 ft, save negates. Does: panic (op 24): flees. Lasts 30 s = 450 ticks = **6 rounds** (N = 6).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on at the hit, inside C; icon r6; the victim's pose/state shows at once | fear sounds (op 174) **delayed** +10 and +25 (F0); our panic skull (statusfx) over the head, **lasting** |
| Rest of C, others' turns | running down | stays on; no time runs off | the state's pose / glow stays, animating (D3) |
| Its own turns 1 to 6 | - | the engine's AI moves it (flee / confusion roll / attack nearest); we order nothing; it never takes a player's order; icon r6 down to r1 | the pose / glow on in every one of them |
| Start of its own turn 7 | 450: off | gone at the turn start (read 2 ticks in, LoseTurnCheck); it acts in this turn | the pose / glow ends on this tick; the creature goes back to its idle animation on this tick |
| Each lost-control turn | - | moves away from the caster, 0 swings | - |

#### SPWI217 Ignus' Terror

On: as Horror, save -1. Does: panic (op 24). Lasts 30 s = 450 ticks = **6 rounds** (N = 6).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on at the hit, inside C; icon r6; the victim's pose/state shows at once | as Horror |
| Rest of C, others' turns | running down | stays on; no time runs off | the state's pose / glow stays, animating (D3) |
| Its own turns 1 to 6 | - | the engine's AI moves it (flee / confusion roll / attack nearest); we order nothing; it never takes a player's order; icon r6 down to r1 | the pose / glow on in every one of them |
| Start of its own turn 7 | 450: off | gone at the turn start (read 2 ticks in, LoseTurnCheck); it acts in this turn | the pose / glow ends on this tick; the creature goes back to its idle animation on this tick |

#### SPIN106 Horror (creature)

On: the party, cast by a foe. Does: panic 50 s. Lasts 50 s = 750 ticks = **10 rounds** (N = 10).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on at the hit, inside C; icon r10; the victim's pose/state shows at once | as Horror |
| Rest of C, others' turns | running down | stays on; no time runs off | the state's pose / glow stays, animating (D3) |
| Its own turns 1 to 10 | - | the engine's AI moves it (flee / confusion roll / attack nearest); we order nothing; it never takes a player's order; icon r10 down to r1 | the pose / glow on in every one of them |
| Start of its own turn 11 | 750: off | gone at the turn start (read 2 ticks in, LoseTurnCheck); it acts in this turn | the pose / glow ends on this tick; the creature goes back to its idle animation on this tick |

#### SPWI307 Hold Undead

On: 1d3 undead (CPsSpellHoldUndead), the living untouched. Does: held (op 109 + SPL op 185 t0 105-120 s by level). Lasts 120 s = 1800 ticks = **24 rounds** (N = 24).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on at the hit, inside C; icon r24; the victim's pose/state shows at once | tint (op 353, 5 s) a **moment**; the hold glow on each held undead, **lasting** |
| Rest of C, others' turns | running down | stays on; no time runs off | the state's pose / glow stays, animating (D3) |
| Its own turns 1 to 24 | - | **lost**: the turn ends at its start, the card greys, log `cannot act: turn lost`; icon r24 down to r1 | the pose / glow on in every one of them |
| Start of its own turn 25 | 1800: off | gone at the turn start (read 2 ticks in, LoseTurnCheck); it acts in this turn | the pose / glow ends on this tick; the creature goes back to its idle animation on this tick |
| Set-up | - | BLOCKED until a save with undead foes (Mortuary) | - |

#### SPWI401 Blacksphere

On: one foe (projectile 301). Does: 1d4 + level force at the hit, then asleep (op 39, its onset ~100 ticks later, then 150 ticks). Lasts 150 ticks = **2 rounds** (N = 2).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on at the hit, inside C; icon r2; the victim's pose/state shows at once | the black sphere in C; its 60-tick picture (op 371) plays out on world time; C waits ~100 ticks for the sleep onset, then the sleep pose |
| Rest of C, others' turns | running down | stays on; no time runs off | the state's pose / glow stays, animating (D3) |
| Its own turns 1 to 2 | - | **lost**: the turn ends at its start, the card greys, log `cannot act: turn lost`; icon r2 down to r1 | the pose / glow on in every one of them |
| Start of its own turn 3 | 150: off | gone at the turn start (read 2 ticks in, LoseTurnCheck); it acts in this turn | the pose / glow ends on this tick; the creature goes back to its idle animation on this tick |
| Count | - | loses exactly 2 own turns, acts at the 3rd (as seen 2026-11-25) | - |

#### SPWI402 Confusion

On: 1-4 + level creatures. Does: confused (op 128, t3; 10 s + 1 s/level). Lasts 30 s = 450 ticks = **6 rounds** (N = 6).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on at the hit, inside C; icon r6; the victim's pose/state shows at once | seven swirl glows (op 9, t3) and our confusion rings (statusfx) on each victim: **lasting**; picture (op 369) **delayed** +7, sounds +15 / +44 (F0) |
| Rest of C, others' turns | running down | stays on; no time runs off | the state's pose / glow stays, animating (D3) |
| Its own turns 1 to 6 | - | the engine's AI moves it (flee / confusion roll / attack nearest); we order nothing; it never takes a player's order; icon r6 down to r1 | the pose / glow on in every one of them |
| Start of its own turn 7 | 450: off | gone at the turn start (read 2 ticks in, LoseTurnCheck); it acts in this turn | the pose / glow ends on this tick; the creature goes back to its idle animation on this tick |
| Each confused turn | - | exactly one engine d10 roll, no order from us (`confusion_turns`) | - |

#### SPWI502 Cone of Cold (paralysis)

On: foes in the cone. Does: 10d4 + 10 cold at +100 ticks, paralysed 105 ticks (op 109 t0 7). Lasts 105 ticks = **2 rounds** (N = 2).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on at the hit, inside C; icon r2; the victim's pose/state shows at once | the cone; its frost burst (op 369) and sound (op 174) with the damage at +100 (**hit**, in C, C waits for it); tint (op 353, 10 s) on world time |
| Rest of C, others' turns | running down | stays on; no time runs off | the state's pose / glow stays, animating (D3) |
| Its own turns 1 to 2 | - | **lost**: the turn ends at its start, the card greys, log `cannot act: turn lost`; icon r2 down to r1 | the pose / glow on in every one of them |
| Start of its own turn 3 | 105: off | gone at the turn start (read 2 ticks in, LoseTurnCheck); it acts in this turn | the pose / glow ends on this tick; the creature goes back to its idle animation on this tick |
| Count | - | D1: loses 2 own turns (105 ticks round up to 2 rounds), acts at the 3rd; today it loses 1 | - |

#### SPWI603 Howl of Pandemonium

On: foes (CPsSpellHowlOfPandemonium). Does: stun (op 45) whose length the engine picks by HD. Lasts 150 ticks = **2 rounds** (N = 2).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on at the hit, inside C; icon r2; the victim's pose/state shows at once | the wind across the screen in C; tint (op 353, 10 s) on world time; picture and sound (op 369/174) at the hit |
| Rest of C, others' turns | running down | stays on; no time runs off | the state's pose / glow stays, animating (D3) |
| Its own turns 1 to 2 | - | **lost**: the turn ends at its start, the card greys, log `cannot act: turn lost`; icon r2 down to r1 | the pose / glow on in every one of them |
| Start of its own turn 3 | 150: off | gone at the turn start (read 2 ticks in, LoseTurnCheck); it acts in this turn | the pose / glow ends on this tick; the creature goes back to its idle animation on this tick |
| Length | read it | N = ceil(the stun's ticks / 75) read with PSTF_Effects per victim; the 150 above is a placeholder | - |

#### SPWI705 Stygian Ice Storm

On: foes in the area. Does: 8d8 cold at +75 with its visuals, paralysed 4 s (op 109 t0 4), and the projectile's confusion (op 128). Lasts 4 s = 60 ticks = **1 round** (N = 1).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on at the hit, inside C; icon r1; the victim's pose/state shows at once | ice drop (op 373) +65, shake (op 269) +70, sound (op 174) +70, damage +75 (F0 ticks): all inside C within 12 ticks of each other (**hit**) |
| Rest of C, others' turns | running down | stays on; no time runs off | the state's pose / glow stays, animating (D3) |
| Its own turns 1 to 1 | - | **lost**: the turn ends at its start, the card greys, log `cannot act: turn lost`; icon r1 down to r1 | the pose / glow on in every one of them |
| Start of its own turn 2 | 60: off | gone at the turn start (read 2 ticks in, LoseTurnCheck); it acts in this turn | the pose / glow ends on this tick; the creature goes back to its idle animation on this tick |
| Confusion | its own time | as Confusion, by its own length (read it) | as Confusion |

#### SPWI805 Power Word, Blind

On: creatures up to 100 HP in all (HP order). Does: blind (op 74) + glow (op 9). Lasts 1725 ticks = **23 rounds** (N = 23).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on at the hit, inside C; icon r23; the victim's pose/state shows at once | glow pulse (op 9) on each blinded creature at the hit |
| Rest of C, others' turns | running down | stays on; no time runs off | the state's pose / glow stays, animating (D3) |
| Its own turns 1 to 23 | - | it acts, with the penalties; icon r23 down to r1 | the pose / glow on in every one of them |
| Start of its own turn 24 | 1725: off | gone at the turn start (read 2 ticks in, LoseTurnCheck); it acts in this turn | the pose / glow ends on this tick; the creature goes back to its idle animation on this tick |
| Set-up | - | `-FoeHp 50` (r23 seen) | - |

#### SPIN101 Litany of Curses (Morte)

On: one foe, save negates. Does: berserk at Morte (attacks him), -2 AC/hit/damage for 10 s/level (140 s at 14); a 2 s stun at once. Lasts 140 s = 2100 ticks = **28 rounds** (N = 28).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on at the hit, inside C; icon r28; the victim's pose/state shows at once | the curse picture on the victim at the hit |
| Rest of C, others' turns | running down | stays on; no time runs off | the state's pose / glow stays, animating (D3) |
| Its own turns 1 to 28 | - | the engine's AI moves it (flee / confusion roll / attack nearest); we order nothing; it never takes a player's order; icon r28 down to r1 | the pose / glow on in every one of them |
| Start of its own turn 29 | 2100: off | gone at the turn start (read 2 ticks in, LoseTurnCheck); it acts in this turn | the pose / glow ends on this tick; the creature goes back to its idle animation on this tick |
| The stun (2 s = 30 ticks) | 0-30: stunned | D1: costs its 1st own turn (today none) | stun stars (statusfx) for that turn |
| Each berserk turn | - | it goes for Morte | - |

##### 4.9.3 Attached spell objects (op 375)

#### SPPR106 Protection from Evil

On: one creature. Does: AC -2, saves +2 (10 s/level). Lasts 140 s = 2100 ticks = **28 rounds** (N = 28).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C | 0: on | on at the hit, inside C; icon r28 | op 375's object comes on after its t4 15 delay (F0), with a sound (op 174) at the same delay; its picture is **lasting** |
| Rest of C, and everyone's turns until its own | running down | stays on; its ticks do not run down while others act | the lasting visual keeps animating on world time in every creature's turn (D3); moments and delayed pictures run out on world time |
| Its 1st own turn (on any creature but the caster) | - | on, icon r28 (D1: no round taken off at the first own turn start after it landed) | as above |
| Its own turns 2 to 28 | - | on; icon r27 down to r1, one less at each own turn start | as above |
| Start of its own turn 29 | 2100: off | gone at the turn start, before it acts; it has had exactly 28 own turns with it | the lasting visual ends on this tick (D5) |
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r28 | as above |
| The caster's own turns 2 to 28 | - | on; icon r27 down to r1 | as above |
| Start of the caster's own turn 29 | 2100: off | gone before it acts (28 own turns in all, C included) | the lasting visual ends on this tick (D5) |

#### SPPR302 Flamewalk

On: one creature. Does: +50 % fire resistance (10 s + 10 s/level). Lasts 150 s = 2250 ticks = **30 rounds** (N = 30).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C | 0: on | on at the hit, inside C; icon r30 | the flame aura (op 375, t4 5) and sound (op 174, t4 5): **lasting** from the delay (F0) |
| Rest of C, and everyone's turns until its own | running down | stays on; its ticks do not run down while others act | the lasting visual keeps animating on world time in every creature's turn (D3); moments and delayed pictures run out on world time |
| Its 1st own turn (on any creature but the caster) | - | on, icon r30 (D1: no round taken off at the first own turn start after it landed) | as above |
| Its own turns 2 to 30 | - | on; icon r29 down to r1, one less at each own turn start | as above |
| Start of its own turn 31 | 2250: off | gone at the turn start, before it acts; it has had exactly 30 own turns with it | the lasting visual ends on this tick (D5) |
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r30 | as above |
| The caster's own turns 2 to 30 | - | on; icon r29 down to r1 | as above |
| Start of the caster's own turn 31 | 2250: off | gone before it acts (30 own turns in all, C included) | the lasting visual ends on this tick (D5) |

#### SPWI102 Armor

On: the caster. Does: base AC 6 until enough damage breaks it (op 375 type 7, no time).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on at the hit, inside C; icon with no number | sparkle (op 369) and sound (op 174) **delayed** +5 (F0); the armour shimmer **lasting** |
| Every later turn | - | on, the icon has no rounds; it never runs out on its own | the shimmer, animating |
| The hit that breaks it | that tick: off | gone on that hit, in the hitter's turn | the shimmer ends on that tick |

#### SPWI111 Shield

On: the caster. Does: AC -3, saves +1, Magic Missile immunity (op 375 type 1, 25 s/level). Lasts 500 s = 7500 ticks = **100 rounds** (N = 100).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r100 | picture (op 369) and sound (op 174) **delayed** +15 (F0); the shield (op 375, t4 30) **lasting** from its delay |
| Rest of C, and everyone else's turns | running down | stays on; nothing runs down while others act | the lasting visual keeps animating on world time in every creature's turn (D3); moments and delayed pictures run out on world time |
| The caster's own turns 2 to 100 | - | on; icon r99 down to r1 | as above |
| Start of the caster's own turn 101 | 7500: off | gone before it acts (100 own turns in all, C included) | the lasting visual ends on this tick (D5) |
| Every own turn 1-100 | - | a Magic Missile at it is refused | - |

#### SPWI119 Submerge the Will

On: the caster. Does: AC -4, saves +1 (op 375 type 15, the engine's 12.5 s/level). Lasts 250 s = 3750 ticks = **50 rounds** (N = 50).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r50 | its 29-tick onset resolves **in C** (not round-clocked: F8); picture and sound (op 369/174) **delayed** +15 (F0); the shield **lasting** |
| Rest of C, and everyone else's turns | running down | stays on; nothing runs down while others act | the lasting visual keeps animating on world time in every creature's turn (D3); moments and delayed pictures run out on world time |
| The caster's own turns 2 to 50 | - | on; icon r49 down to r1 | as above |
| Start of the caster's own turn 51 | 3750: off | gone before it acts (50 own turns in all, C included) | the lasting visual ends on this tick (D5) |

#### SPWI203 Black-Barbed Shield

On: the caster. Does: AC -2; each melee hit on it costs the attacker 1d6 on the same tick (op 375 type 2, 10-30 s random). Lasts 450 ticks = **6 rounds** (N = 6).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r6 | tint (op 353, 3 s) a **moment**; the barbs **lasting** |
| Rest of C, and everyone else's turns | running down | stays on; nothing runs down while others act | the lasting visual keeps animating on world time in every creature's turn (D3); moments and delayed pictures run out on world time |
| The caster's own turns 2 to 6 | - | on; icon r5 down to r1 | as above |
| Start of the caster's own turn 7 | 450: off | gone before it acts (6 own turns in all, C included) | the lasting visual ends on this tick (D5) |
| A melee hit on it in a foe's turn | - | the attacker loses 1d6 on that same tick | the barbs' hit picture on that tick |
| Length | read it | the 450 above is a placeholder: read the rolled ticks | - |

#### SPWI209 Pain Mirror

On: the caster. Does: the first melee hit on it hurts the attacker as much (op 375 type 3), 5 s/level = 100 s = 1500 ticks = **20 rounds** or until that hit.

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on in C, icon r20 | the mirror **lasting** |
| Its own turns 2 to 20, or the first melee hit | - | on until then | - |
| The first melee hit on it (a foe's turn) | that tick: off | the attacker takes the same damage on that tick, the mirror is gone | the mirror ends on that tick |
| Start of its own turn 21 with no hit | 1500: off | gone before it acts | ends on this tick |

#### SPWI304 Cloak of Warding

On: the caster. Does: absorbs 3d4 + level damage (op 375 type 0), 100 s = 1500 ticks = **20 rounds** or until the pool is used.

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on in C, icon r20 | picture (op 369, 45 ticks) a **moment**; the cloak (op 375, t4 22) **lasting** from its delay (F0) |
| Each hit on it | - | absorbed up to the pool, in the hitter's turn | - |
| Pool used, or start of its own turn 21 | pool or 1500: off | gone on that hit, or before it acts | the cloak ends on that tick |

#### SPWI312 Infernal Shield

On: the caster. Does: fire resistance +150: fire heals it (op 375 type 14, 5 s/level). Lasts 100 s = 1500 ticks = **20 rounds** (N = 20).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r20 | picture (op 369, 45 ticks) a **moment**; the shield (op 375, t4 22) **lasting** from its delay (F0) |
| Rest of C, and everyone else's turns | running down | stays on; nothing runs down while others act | the lasting visual keeps animating on world time in every creature's turn (D3); moments and delayed pictures run out on world time |
| The caster's own turns 2 to 20 | - | on; icon r19 down to r1 | as above |
| Start of the caster's own turn 21 | 1500: off | gone before it acts (20 own turns in all, C included) | the lasting visual ends on this tick (D5) |

#### SPWI314 Balance in All Things

On: the caster. Does: each melee hit on it hurts the attacker as much, for level/4 = 5 hits or 100 s = 1500 ticks = **20 rounds** (op 375 type 16).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: on | on in C, icon r20 | the balance picture **lasting** |
| Hits 1 to 5 (foes' turns) | - | each reflected on its own tick | - |
| The 5th hit, or start of its own turn 21 | 5th hit or 1500: off | gone on that hit or before it acts | the picture ends on that tick |

#### SPWI601 Antimagic Shell

On: the caster. Does: immune to magic; the object re-applies 60-tick resistances (MR 100 ...) (op 375 type 8). Lasts 300 s = 4500 ticks = **60 rounds** (N = 60).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r60 | tint (op 353, 3 s) a **moment**; the shell **lasting** |
| Rest of C, and everyone else's turns | running down | stays on; nothing runs down while others act | the lasting visual keeps animating on world time in every creature's turn (D3); moments and delayed pictures run out on world time |
| The caster's own turns 2 to 60 | - | on; icon r59 down to r1 | as above |
| Start of the caster's own turn 61 | 4500: off | gone before it acts (60 own turns in all, C included) | the lasting visual ends on this tick (D5) |
| Every foe turn while it lasts | - | MR 100 up (`-During`); the resistances may lapse only inside the caster's own turn start step | - |

#### SPWI704 Guardian Mantle

On: the caster. Does: deflects physical attacks (op 375; 50 s + 5 s/level). Lasts 150 s = 2250 ticks = **30 rounds** (N = 30).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in the cast turn C (on the caster) | 0: on | on at the hit, inside C, which counts as its 1st own turn; icon r30 | tint (op 353, 5 s) a **moment**; picture (op 369) at the hit; the mantle (op 375, t4 30) **lasting** from its delay; seven sounds (op 174) **delayed** +15 ... +50 (F0) on world time, none held to a later turn |
| Rest of C, and everyone else's turns | running down | stays on; nothing runs down while others act | the lasting visual keeps animating on world time in every creature's turn (D3); moments and delayed pictures run out on world time |
| The caster's own turns 2 to 30 | - | on; icon r29 down to r1 | as above |
| Start of the caster's own turn 31 | 2250: off | gone before it acts (30 own turns in all, C included) | the lasting visual ends on this tick (D5) |
| Every foe turn while it lasts | - | melee and missile attacks on it are blocked | - |

#### SPWI902 Conflagration (the flames)

On: each foe the movie set alight, and creatures within 10 ft of a burning one (vanilla spread, the party too). Does: 2d6 fire per burn; the flames (op 375 kind 13) last 50 s = 750 ticks = **10 rounds**.

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The movie, in C | the movie | the movie belongs to C, from the first frame to the last (`tbc_conflagration.lua`) | not dark and frozen after it |
| Its own turns 1 to 10 | a burn every ROUND_LENGTH (51 ticks: F4) | one burn at each of its own turn starts (`PulseAfterShift`); a burning neighbour's turn may set it alight again (vanilla spread) | the flames burn, animating, on it in every turn; each burn's hit picture on its HP tick |
| Start of its own turn 11 | 750: off | no more burns | the flames end on this tick |
| Count (strict) | 750 / 51 = 14 burns | 10 burns: **not the same total**. Decide with F4 whether a turn-based round gives one burn (10) or the real-time count | - |

#### SPWI602 Globe of Invulnerability

On: the caster (CPsSpellGlobeOfInvulnerability). Does: spells of level 1-4 refused; the globe re-applies a 3 s protection (op 102 x4) while the caster is inside. Its time: read it from the class (F-row: add with F1-F3).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: globe up | globe up in C; one steady icon | tint (op 353, 7 s) on world time; the globe sphere **lasting** |
| Every turn while it lasts | - | paced as a lingering object (a round of ticks per caster round); a level-4 spell refused and a level-5 one lands in any turn | the sphere animates in every turn (D3), never frozen |
| The caster's turn start where its time is out | its time: off | gone before the caster acts | the sphere ends on this tick |

##### 4.9.4 Projectiles that stay in the world

#### SPWI212 Swarm Curse

On: one creature (CPsSpellSwarmCurse). Does: 3 hits of 1d4 + level/3 (7-10 at 20), 100 % spell failure for 15 s = 225 ticks = **3 rounds**. Timeline under D2; today's behaviour in brackets.

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The cast, in C | flies | flies in C | the swarm flies to the target (TRAVEL), op 370 pictures **delayed** +4 / +5 / +1 (F0), the 15 s op 370 picture starts |
| Landing, in C | 0: lands; spell failure on | lands in C; icon r3; spell failure on; **no hit**; C may end at once [today: C waits 75 ticks, then hit 1] | the insect cloud starts swirling round the victim |
| Rest of C, others' turns | - | nothing hits; the cloud is not frozen | swirling, animating every frame (D3) [suspect today: frozen] |
| Victim's own turn 1 start | 75: hit 1 | hit 1 at its turn start, then it acts; it cannot cast; r2 [today: hit 2 75 ticks into the caster's next turn] | hit picture and sound (S030SWEX) on the HP tick |
| Victim's own turn 2 start | 150: hit 2 | hit 2; cannot cast; r1 | as hit 1 |
| Victim's own turn 3 start | 225: hit 3; off | hit 3; then the swarm is over and **flies off on world time at once** (branch fix); it still cannot cast in this turn (note) | the cloud leaves and is gone within ~1 s; the 15 s op 370 picture ends with it, not a round later |
| Note (strict) | op 60's 15 s end at 225 | the op 60 spell failure is a timed effect (R1, 3 rounds, D1): it covers own turns 1-3 and is gone at the start of own turn 4. So in turn 3 the victim still cannot cast, in turn 4 it can | - |
| Count | 3 hits | 3 hits, each at a victim turn start, none in anyone else's turn | - |

#### SPWI408 Shroud of Shadows

On: the caster (CPsSpellShroudOfShadows). Does: AC -3 for a rolled 5-20 s + 10 s (15-30 s = 225-450 ticks = **3-6 rounds**; r4 seen; F1 gives the real rule).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The cast, in C | 0: shroud on, AC -3 | on at the cast in C; icon rN; the turn ends normally after the cast [main: held up to 300 ticks] | the shroud wraps the caster (SHROU03/05), creak sound (S048CRTR) at the start; tint (op 353, 4 s) a **moment** |
| Every turn while it lasts | - | AC -3; the shroud holds no turn | the shroud animates in every turn (D3) [main: it played its whole life on world time and was gone long before the AC] |
| The caster's own turns 2 to N | - | on, rN-1 down to r1 | shroud on |
| Start of the caster's own turn N+1 | rolled ticks: off | AC back before it acts | the shroud ends **on this same tick** (D5), not before |
| Real time (the report) | the shroud must last exactly as long as the AC, vanilla A/B | - | if the mod's shroud ends early, flickers or never shows: bisect modules (4.4) |

#### SPWI701 Acid Storm

On: the area (projectile 247, CProjectileArea). Does: acid for 30 s = 450 ticks = **6 rounds**.

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The hit, in C | 0: the cloud lands, no hit | lands in C, **no hit** in C | tint (op 353, 10 s) on world time; pictures (op 369) **delayed** +5 / +12, sound +4 (F0); the acid cloud starts |
| Each victim's own turn start 1 to 6, while it stands in it | a hit on each pulse | one acid step at each of its turn starts (r5 counting down from the first, as seen) | a splash on the HP tick; the cloud animates in every turn |
| After 450 ticks of its time | 450: gone | no more steps; the cloud gone at that round | the cloud ends then |
| Count (strict) | the real-time hit count | the same count per victim standing in it | - |

#### SPWI113 Missile of Patience

On: whatever the caster clicks (CPsSpellMissileOfPatience): 3 shots of 2d8 (save), then gone.

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The cast, in C | hovers | hovers over the caster | the missile hovers, animating |
| A later caster turn | a click fires | a shot only in the caster's turn, by a click | the shot flies and hits on its HP tick |
| Other creatures' turns | - | no shot | still hovering, animating (not frozen) |
| After the 3rd shot | gone | gone; an extra click does nothing | gone |

##### 4.9.5 Delayed hits and damage over time

#### SPWI201 Adder's Kiss

On: one foe. Does: 2-8 acid, then 2-8 every 5 s, 1 + level/3 = **7 hits** in all (op 374 and its series on 75-tick steps).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The cast, in C | the snake circles 60 ticks, flies | C waits for it (the snake circles ~60 ticks) | the snake circles and flies |
| The hit, in C | 0: hit 1 | hit 1 in C | hit picture on the HP tick |
| Victim's own turns 1 to 6 start | 75, 150 ... 450: hits 2-7 | hits 2-7, one at each of its turn starts | each hit's picture on its HP tick |
| After | - | no 8th hit; no icon (vanilla) | - |

#### SPWI202 Black-Barbed Curse

On: one foe. Does: 4d4 piercing after a 35-tick onset (resolves now).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The cast, in C | barbs +15, sounds +5 / +30, damage +35 (F0) | all in C; C waits for the damage | tint (op 353, 3 s) a **moment**; barbs (op 371) +15, sounds (op 174) +5 and +30, all on world time; damage on its tick (**hit**) |
| Later | - | nothing in any later turn | nothing left |

#### SPWI309 Vampiric Touch

On: one foe. Does: 1d6 per 2 levels (10d6) drained to the caster after 60 ticks (op 383, resolves now).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The cast, in C | drain +60; pictures +7 / +30 / +70, sounds +30 / +70 (F0) | the drain in C (both HP on the same tick); C waits for it | the drain pictures on world time; the last (+70) may finish after C has ended: allowed, but never waits for a later turn |
| Later | - | nothing | - |

#### SPWI505 Desert Hell

On: foes in the area. Does: four 1d10 fire hits at +30, +60, +90, +120 (one series), save 1/2.

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The cast, in C | hits at 30, 60, 90, 120; op 110 at 30-150 (F0) | all four hits in C (the series resolves with the first, F1 fix); C waits for the last | the heat wave with each hit; camera (op 347) at the hit; op 110's role: `ieres.py spl SPWI505` first |
| Later | - | nothing | - |

#### SPWI803 Deathbolt

On: one foe. Does: death on a failed save, else 10d6 (CPsSpellDeathBolt, ~280 ticks of flight; op 13 / 12 t4 15).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The cast, in C | flight ~280, then the result +15 (F0) | in C: the turn holds until its effects land (`kSpellLandTicks`; they once came in the next creature's turn) | the bolt, then the death or hit picture on the HP tick |
| Later | - | nothing | - |

#### SPWI909 Power Word, Kill

On: one creature of 120 HP or less. Does: death after its onset (op 13 t4 15).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The cast, in C | death at +15 (F0) | in C | tint (op 353, 10 s) on world time; the death animation (op 138) and shake (op 269) in C |
| Later | - | nothing | - |

#### SPWI301 Ball Lightning

On: up to 4 nearest foes. Does: the balls strike (op 374, CPsSpellBallLightning).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The cast, in C | the balls fly and strike | every ball strikes in C; C waits for the last | each strike's picture on its HP tick |
| Later | - | nothing | - |

#### SPIN104 Sensory Touch (Grace)

On: one ally. Does: takes 1d10 of its wounds onto Grace (onset).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The cast, in Grace's turn | both HP change on one tick | in her turn | - |
| Later | - | nothing | - |

#### SPIN107 Kiss (Grace)

On: one foe. Does: drains 2d4 to Grace, ignores weapon immunity (onset).

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The cast, in Grace's turn | both HP change on one tick | in her turn (nothing when Grace is unhurt: vanilla) | - |
| Later | - | nothing | - |

##### 4.9.6 Instant spells (one timeline for all of 4.8)

#### 4.8 every instant spell

Cures, Heal, missiles, storms, meteors, Spiritual Hammer, Call Lightning, Blood Bridge, Infernal Orb, Elysium's Tears and Fires, Ax and Rune of Torment, Fiery Rain, Fire and Ice, Chain Lightning Storm, Blade Storm, Meteor Storm Bombardment, Ignus' Fury, Mechanus Cannon, Celestial Host, Abyssal Fury, Skull Mob, Cloudkill, Raise Dead.

| When | Real time (ticks after the hit) | Turn-based | Visual and sound |
|---|---|---|---|
| The cast, in C | the A/B ticks | every picture and sound starts at the same tick after the cast as in real time (±2) | every hit's picture on its HP tick ±2 |
| Rest of C | - | C ends only after the last hit (`TurnWaitsForSpell`) | a delayed sparkle or sound (op 369/174 t4) plays on world time even if C has ended |
| Any later turn | - | **nothing**: no hit, no picture, no sound of this spell | - |


## 5. Order of work

1. F0-F4 (section 1), then fill the numbers they change into the rows.
2. P1, P2, P3 (section 3) with their unit tests and a CLAUDE.md line each; P4 to run a row in two commands.
3. The two reports first: 4.4 / 4.9.4 Swarm Curse and Shroud of Shadows, real time A/B vanilla, then turn-based on main, then
   on the branch `fix/hit-chance-swarm-shroud` (merge only after its rows pass). Decide D2 and D3 with the user from
   what the runs show.
4. D1, D5 and D6 with the user (D1 changes every disable and debuff row on a foe), then 4.2 and 4.1, each spell line by line through its 4.9 table.
5. 4.3, 4.5, 4.6.
6. 4.7: generate the TSV, then class by class (timed, disable, periodic first).
7. 4.8.
8. Every FAIL gets a unit test with the exact values (`spell_expect.h` row, or a new `tests/unit` case) when it is
   fixed, and its row is run again in both modes.

## 6. Findings

| Id | Row | Mode | What was seen (save, command, log lines) | Status |
|---|---|---|---|---|
| | | | | |

Seen while writing this plan (from the code and earlier reports, not yet run):

- **Swarm Curse is the only repeating hit on the caster's turn.** Adder's Kiss, Acid Storm and Conflagration hit at
  the victim's turn start; Swarm Curse hits 75 ticks into its caster's turns (`PulseBudget`), so its cast turn stands
  still for about 5 s after landing and then the hit comes. That matches the user's report. D2 decides it.
- **Swarm Curse's pictures and its hits run on two clocks.** Its SPL op 370 pictures are presentation (world time,
  R3), its hits are on the paced projectile: in a fight they drift apart by however long the turns between take.
- **Shroud of Shadows' turn-based fix is not on main** (branch `fix/hit-chance-swarm-shroud`, commit 5f521e0, unit
  tests only). The real-time report is a separate question: nothing in the turn layer runs out of a fight
  (`ProjectileRuns` returns early when no fight runs), so a real-time fault is vanilla or another module.
- **D1 (N rounds cost N-1 turns) is still open** and touches every disable and debuff on a foe in 4.1 and 4.2.
