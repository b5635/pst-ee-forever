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

The step-by-step version, with one command per spell, how to read the output and the results form (written so a
small model can run it once a stronger one has done the first part): `docs/DURATION_AUDIT_RUNBOOK.md`.

1. **Strict.** A row passes only when every check in it is seen, with the number logged. "Looked fine" is not a pass.
   A row that cannot be set up is `BLOCKED (why)`, never `ok`.
2. **Both modes, both sides.** Every row runs in real time (`PSTF_TBC_NOFIGHT=1`, the reason being this plan) and
   turn-based. Where a row says "A/B vanilla", it also runs with `tools\with_ini.ps1 -AllOff` on the same save and
   script (`tools\duration_follow.ps1 -Mode vanilla` does this): a difference from vanilla in real time is a mod bug
   unless the row says the mod changes it on purpose. `-AllOff`, not `deploy.ps1 -Remove`, for the numerical A/B:
   with the DLL removed there are no `PSTF_*` probes and no autoload, so no lines can be logged (audit finding F-05);
   `deploy -Remove` stays available for a visual-only recording.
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
| F0 | The unit of a delayed effect's duration (SPL timing 3 / 4): ticks or seconds? | The vetted rows read it as ticks (Cone of Cold's op 12 t4 100 and Black-Barbed Curse's t4 35 hit in the cast turn, Desert Hell's t4 30/60/90/120 "ticks"); `TBC_RESEARCH.md` 11.2 reads Aid's sparkle t4 5 as 5 s, and `spell_table.h` says seconds. Every visual delay in section 4 is one of these. | `python -P tools/re.py code CGameEffect::...` for the delayed branch of AddEffect/`ResolveEffect` (lin 1DFD20): what is multiplied by 15. Then one real-time look with `PSTF_Effects` at Cone of Cold's op 12 right after the cast (left ticks). Set `tools/duration_list.py DELAY_IN_TICKS` to match and re-run it. | **Ticks in PST:EE** (answered 2026-12-28, commit 910f068; `docs/DURATION_AUDIT_INVESTIGATION.md` F-03). The game's `engine.lua` sets `engine_mode=3` (`initEngineSettings` lin 156FF0 -> `CChitin::ENGINE_MODE`), and `CGameEffect::ResolveEffect` (lin 1DFD20) then uses a timing 3/4 delay **as-is** (`left = world time + delay`, no x15); only non-EE modes multiply by 15. Timing 0 is seconds (x15), timing 10 ticks, as always. `duration_list.py DELAY_IN_TICKS = True` is right; the `spell_table.h` comment ("seconds") was the wrong reading and is fixed in `tools/spell_list.py`. The optional real-time look (`PSTF_Effects` on Cone of Cold's op 12 after the cast) stays as a confirmation run, not a requirement. |
| F1 | Shroud of Shadows: what its projectile does over its life | The row (4.4) needs the engine's own end: the AC effect's duration, the visual's life, whether they are meant to end together | `re.py code CPsSpellShroudOfShadows::AIUpdate` and `::Fire` (Linux names): the counter, the AC effect it decodes (op 0, duration), when it removes itself | |
| F2 | Swarm Curse: counter start, pulse ticks, what each pulse applies, the SPL's op 370 visuals | The row (4.4) and decision D2 | `re.py code CPsSpellSwarmCurse::AIUpdate` (the counter at +0x3E6 Linux, `kSwarmLeftAt`), `ieres.py spl SPWI212` (op 370 t4 4/5/1, op 370 t0 15, op 60 t0 15 x2: what each picture is and who gets it) | |
| F3 | Which attached-object kinds (op 375 type) count down, which pulse, which end on hits only | 4.3 rows | `re.py code` of the op 375 apply and the attached object's AIUpdate (kinds 0-16 seen: 1 Shield, 2 Black-Barbed, 3 Pain Mirror, 7 Armor, 8 Antimagic, 13 Conflagration, 14 Infernal Shield, 15 Submerge, 16 Balance) | |
| F4 | Real-time length of an engine "round" for effects: is every per-round thing in PST:EE 75 ticks (5 s) or ROUND_LENGTH 51? | Attached pulses reset to ROUND_LENGTH (round_rules.h `PulseAfterShift`: 51 ticks), effects use 75 | Note which clock each row's real-time column uses; the plan uses 75 for effect time and 51 for the attached pulse | **Two lengths** (from the code, 2026-12-28; investigation section 3): effect time steps 75 ticks = 5 s per owner turn; attached pulses and the casting aura use ROUND_LENGTH, 51 ticks = 3.4 s, and in a fight such an object pulses once per owner round. World ticks run at 15 to a game second. |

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
| D2 | A lingering projectile's repeated hits (Swarm Curse): whose turn? | **The victim's turn start**, as Adder's Kiss and Conflagration already do: one hit per victim round, the first at the victim's first turn start after landing (in real time the first hit is 5 s after landing, never on landing). The caster's turn does not wait for them. | In the caster's turn: the first hit 75 ticks after landing (the caster's turn waits about 5 s doing nothing, so the hit looks "later in the same turn"), then 75 ticks into each later caster turn. Swarm Curse and Acid Storm are fixed (F-19: the cloud's cast-turn AIUpdate is held; its pulse runs at the victim's first turn; the caster no longer waits). The other CProjectileArea subclasses (Pacify, Tasha's, Globe, Hold Undead) are NOT yet moved: a broad hold of all six left their resolving onsets pending and failed the all-spells suite; scoped back to Acid Storm's base class (pulse reload 100). |
| D3 | A projectile or picture held by the turn layer between rounds (Swarm Curse around its victim, a cloud): frozen or moving? | **Its animation keeps playing on world time**; only its counter, its arrival and its hits are held. Nothing visibly freezes in mid-air. | The AIUpdate gate stops it whole (a held swarm should show frozen; to confirm in 4.4) |
| D4 | A lasting visual of a timed effect (shroud, globe, swarm cloud, glow of a buff) vs its effect | **Starts within 2 ticks of the effect, ends within 2 ticks of it, both modes.** A visual that outlives its effect or ends before it is a FAIL. | Friends' sparkle outlived it once (fixed 2026-11-25); Shroud's ends long before its AC in a fight (branch) |
| D5 | How a lasting visual ends when its effect ends at a turn start | **On that same tick.** If the engine plays an ending for it in real time (a fade or a closing cycle of its BAM), that ending starts on that tick and plays on world time, and it is over before the creature's first action of that turn; else the picture is cut on that tick. Never a round later, never before the effect. | Not checked anywhere |
| D6 | Repeated hits and pulses: how many in a fight | **The same total as real time** for the same duration (a DOT of 3 hits gives 3 hits in a fight too), one per round | Conflagration: 10 burns in a fight vs about 14 in real time (F4); the others not counted |

**Decision (2026-12-29, user): implement the defaults D1-D6.** D1 and D2 are implemented on
`audit/duration-audit-review` (D1: an effect that lands outside its owner's turn covers N of its own turns; D2/D3 for
Swarm Curse: hits at the victim's turn starts and world-time animation; see investigation F-15..F-17 and checkpoint
9). D3 for the other lingering clouds, D4-D6 and the visual probes P1/P3 still have to be verified before the rows
can be called done. The `SPWI212` 4.9 icon column is to be read with D1: a 3-round cannot-cast effect is r3, r2, r1
on the victim's turns 1-3 and gone at turn 4.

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
| P4 | **no** | `tools\duration_follow.ps1 -Res RES -Caster X -Cast '...' -Owner self\|foe\|hit\|NAME -Turns N -Mode tb\|rt\|vanilla [...]`: the runbook's interface (docs/DURATION_AUDIT_RUNBOOK.md sections 2-3): one run per mode, writes `build\duration\RES.owner.mode.txt`. The STEP/END/RT lines come from the probes that exist; the FX lines need P1 and stay out until it is built | the whole row in three commands |

## 4. The rows

How to read a row. **Times it**: the SPL features that last (op/timing/duration from `tests/unit/spell_table.h`, the
suite casters: mage level 20, priest level 14) or the projectile class. **Real time**: what vanilla does, the reference.
**Turn-based**: what must happen, round by round (C = the cast turn; "owner T1, T2..." = the owner's own turns after the
cast). **Visual**: what is drawn or played, on whom, from when to when, in each mode. **Checks**: what the run logs and
compares. **Known**: what earlier runs saw, and what to suspect.

The tables in 4.1-4.8 are the overview, with the engine numbers. **4.9 has each spell's own table, turn by turn**, in
plain words with no ticks: what happens in each turn, the same in real time, and its visual start, constant and end.
A run checks the 4.9 table line by line, and a line that does not happen as written is a FAIL.

### 4.1 Timed buffs and debuffs (R1, R9)

| Res | Spell | Times it | Real time | Turn-based | Visual | Checks | Known |
|---|---|---|---|---|---|---|---|
| SPPR101 | Blessing | op 130 t0 30 s; op 369 + 174 t4 8 | allies in 70 ft get +1 hit, +1 saves (HITBONUS 151 +1, saves -1) for 450 ticks | on in C; r6 icon; D1: covers 6 own turns of every ally, self cast: C + 5, gone at the 7th turn start; foes untouched | sparkle (op 369) and sound (op 174) at +8 (F0) on each ally, world time, in C, no wait for them | stats at C, at each owner turn start, the tick they go; icon r6..r1 then none; sparkle start tick vs the bonus tick | vetted 2026-11-25 (self: gone at the 7th start) |
| SPPR103 | Curse | op 379 t0 30 s; two op 369 + op 174 t4 8 | foes in 50 ft -1 hit/damage 450 ticks; a second cast does not stack | on in C on foes only; r6 debuff; D1: covers 6 foe turns (today 5) | as Blessing, on each foe | as Blessing; second cast: no -2 | vetted (decay checked on self-side timing only: D1 case) |
| SPPR104 | Detect Evil | op 376 t0 10 (engine: 50 s + 25 s/level, capped 300 s), op 354 t1 | evil creatures highlighted 300 s at 14 | r60 buff; highlight on through all turns, gone at the caster's 61st turn start | the highlight itself: on from C to the end, on every evil creature in sight, never flickers between turns | highlight visible on an evil foe in C, in a foe's turn, after 60 rounds gone | vetted, highlight never looked at |
| SPPR105 | Halo of Lesser Revelation | projectile 259 (CProjectileInstantAreaFade) makes AC +2 on hostiles, 20 s/level = 4200 ticks; op 373 t1, op 9 t0 3 s | hostiles' AC +2 for 280 s, outline glow | r56 debuff on each hostile; D1: 56 of each foe's turns | area flash in C; the outline glow (op 9, 3 s) is a moment: world time, gone 45 ticks after the cast in both modes, never looping until the next turn | AC at C, at 56/57; glow stop tick | vetted (icon fix) |
| SPPR201 | Aid | op 129 t0 150 s (+1 hit/dmg/saves, +8 max HP); op 174 t4 15, op 369 t4 5 | 2250 ticks; HP goes up by 8 and back down at the end (not below 1) | r30 buff; D1 30 own turns; the max HP drop at the end lands at the owner's turn start | sparkle at +5 and sound at +15 (F0), world time | max HP and HP at the end tick in both modes | vetted |
| SPPR303 | Prayer | op 378 t0 70 s aura; op 174 t4 25, 369 t4 5, 373 t4 5 | the caster's 70 s aura pulses once a round; friends hit/damage +1 and saves -1 (better), foes hit/damage -1; the 6 s op 379/130 is re-applied each pulse while in range | aura pulses once per owner round (R4); caster aura icon r14; the foe's 6 s op 379 is r2, refreshed every caster round (its icon can vanish while the newest effect is active: row 9 uses -EffectOp 379); a foe that walks out keeps it only until its next pulse | sparkle/flash at +5, sound at +25 (F0) | both sides' stats each round; pulses per round = 1 | vetted caster side (icon r14); foe side engine-checked 2026-12-29 |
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
| Real time (A/B vanilla) | It flies (TRAVEL) to the target and lands. Its counter starts (F2: 225 at level 20 = 15 s). Hits at +75, +150, +225 ticks after landing: 1d4 + level/3 each (7-10 at 20), none on landing. The victim cannot cast for 15 s (op 60, 100 %). Then the insects fly off and are gone. | P1: landing tick, each hit tick (HP log) and the S030SWEX/hit picture tick; the op 370 pictures' start ticks; op 60 end tick. Mod vs `-Mode vanilla` (`with_ini -AllOff`) on the same save: every tick equal ±1 (`deploy -Remove` is visual-only: no DLL, no probes) | The user sees the visual "at a wrong time, or delayed" in real time too: compare the op 370 pictures' delays (4, 5, 1: F0 unit) with the landing tick. If they are timed from the cast and not from the landing they play while the swarm is still flying, in vanilla too (then note `vanilla`) |
| Turn-based, cast turn | The cast and the flight in C; it lands in C. Under D2 no hit in C, and the caster's turn ends as soon as it landed (no 75-tick wait). Icon r3 debuff on the victim from the landing. | C length after landing (ticks); HP of the victim through C = no change | **Today: the first hit comes 75 ticks after landing inside C, the caster's turn waits for it: the user's "hits later in the same turn".** Not wrong by the old rule, wrong by D2 |
| Turn-based, rounds 1-3 | One hit at each of the victim's turn starts (T1, T2, T3), the same dice; the victim cannot cast in T1-T3 and can in T4; icon r3, r2, r1, gone after the 3rd hit | hits = 3, each at a victim turn start (combat.log), 0 in anyone else's turn; a cast attempt in T3 fails, in T4 works | Today: hits 75 ticks into each caster turn |
| Turn-based, the end | After the 3rd hit the swarm flies off on world time at once (no wait for the caster's next turn) | the projectile gone within ~1 s of the last hit | Fixed on branch `fix/hit-chance-swarm-shroud` (not on main), not run in game |
| Visual, both modes | The insect cloud swirls around the victim from landing to the flight off, animating every frame in every creature's turn (D3); each hit's picture and sound (S030SWEX) on the hit tick ±2; the op 370 15-second picture ends with the swarm, not before and not a round after | P3: frame index advancing in a foe's turn; P1 hit picture tick = HP tick | Suspect: the gate (`SetProjectileGate`) stops its AIUpdate whole, so the cloud freezes in other turns; its SPL pictures run on world time (R3) while the hits are round-clocked, so they drift apart: the user's "visual at the wrong time" |

**SPWI408 Shroud of Shadows** (CPsSpellShroudOfShadows, projectile 229; SPL op 353 t0 4: a 4 s tint).

| Mode | Expected (strict) | Checks | Known / suspect |
|---|---|---|---|
| Real time (A/B vanilla) | The shroud (its resources per `resources/re/pssum.md`: SHROU03, SHROU05, S048CRTR) wraps the caster from the cast; AC -3 (op 0 from the projectile, F1: 5-20 s + 10 s, random) for its rolled time; the shroud stays exactly as long as the AC and goes on the same tick; the tint is a 60-tick moment | P1 shroud start/stop ticks, `PSTF_Effects` op 0 end tick; mod vs `-Mode vanilla` (`with_ini -AllOff`): same ticks ±1, same look (`deploy -Remove` is visual-only: no DLL, no probes) | **The user's report: looks broken in real time.** First find out whether vanilla does the same (A/B). If only the mod: suspects are things that touch effect pictures outside a fight: HD effects (`[hires] effects`), effect lighting/glow (`vfxglow.tsv`, `[lighting]`), `block_vfx`, the spell area preview, cast chants (SSHADOW in `cast_chant_table.h`). Bisect with `tools\with_ini.ps1 -Set` one module off at a time |
| Turn-based | Cast in C, the turn ends normally after the cast (the shroud holds no turn). AC -3 covers N = ceil(rolled/5) of the caster's own turns (r4 seen); the shroud is drawn in every turn of everyone, animating, and disappears at the same caster turn start the AC goes | log `stays on its caster`, C length, AC at each own turn start, shroud gone tick = AC gone tick | Main: the projectile counted as in flight, held the caster's turn up to the 300-tick cap and played its whole life on world time: the shroud ended long before the AC. Branch fix not on main, not run in game |

**Other lingering / staying projectiles**

| Res | Spell | Real time | Turn-based | Visual | Checks | Known |
|---|---|---|---|---|---|---|
| SPWI701 | Acid Storm (projectile 247, CProjectileArea) | acid cloud: no hit at the landing tick; the first acid hit ~1 s after landing, then every 5 s (RT 2026-12-29: +5.3 s after the cast, icon r6) | D2 target: no hit in the cast turn; one acid step at each victim turn start, r5 counting from the first step | the cloud stays and animates over the area in every turn; each step's splash with its HP change | steps per victim round = 1; cloud gone with the last step | F-19 fixed 2026-12-29: TB cast-turn hp 1000, the cloud pulses at the victim's first turn, END own-turn 7 (D4 cloud-picture lifetime still a visual check) |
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

### 4.9 Spell by spell, turn by turn

One table per spell, read top to bottom as the fight goes. **Cast turn** = the caster's turn in which it casts.
**Its turn 1, 2 ...** = the turns of the creature the effect is on, counted from the first one after the spell
landed (a spell cast on yourself: the cast turn is your turn 1). The **icon** number is the rounds the status icon
shows. **Real time** gives the same spell in seconds without a fight, the vanilla reference (A/B with `-Mode vanilla`, i.e. `with_ini -AllOff`; `deploy -Remove` is visual-only — no DLL, no probes).
Visual columns: **start** = what plays when the spell lands (a flash, a sparkle, a sound; "plays once" means it is
gone by itself within the cast turn and never comes back later); **constant** = what stays on the creature for the
whole time (a shield, an aura, a glow, a swarm), animating in every turn, never frozen (D3); **end** = what happens
to it when the effect ends. N/A = nothing of that kind. "A moment after the landing" is a delay whose length F0
settles (under a second, or several seconds); the run writes the measured value in.

##### 4.9.1 Timed buffs and debuffs

#### SPPR101 Blessing

**On:** allies within 70 ft, the caster too. **Does:** +1 to hit, +1 to all saves. **Lasts:** 30 s = **6 rounds**. Cast on the caster itself, the cast turn counts as its turn 1, so it is gone at the start of the caster's turn 7 counting the cast turn.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 6 | on at the cast | a sparkle and a chime on each ally, a moment after the landing; plays once | N/A | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | N/A | N/A |
| Its turns 1 to 6 | on; icon 6 down to 1 | - | N/A | N/A | N/A |
| Start of its turn 7 | gone before it acts | off 30 s after the cast | N/A | N/A | N/A |

#### SPPR103 Curse

**On:** foes within 50 ft. **Does:** -1 to hit and damage, -1 saves; a second Curse does not add. **Lasts:** 30 s = **6 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 6 | on at the cast | a dark picture and a sound on each foe, a moment after the landing; plays once | N/A | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | N/A | N/A |
| Its turns 1 to 6 | on; icon 6 down to 1 | - | N/A | N/A | N/A |
| Start of its turn 7 | gone before it acts | off 30 s after the cast | N/A | N/A | N/A |

#### SPPR104 Detect Evil

**On:** the caster. **Does:** evil creatures in sight are highlighted. **Lasts:** 5 min = **60 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (counts as its turn 1) | on at once; icon 60 | on at the cast | the highlight comes on around every evil creature in sight | the evil highlight on every evil creature in sight, steady in every turn | N/A |
| Other creatures' turns | stays on; does not count down | - | N/A | the evil highlight on every evil creature in sight, steady in every turn | N/A |
| Its turns 2 to 60 | on; icon 59 down to 1 | - | N/A | the evil highlight on every evil creature in sight, steady in every turn | N/A |
| Start of its turn 61 | gone before it acts | off 5 min after the cast | N/A | N/A | the highlights go |

#### SPPR105 Halo of Lesser Revelation

**On:** hostiles in the area. **Does:** AC 2 worse, no save. **Lasts:** 280 s = **56 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 56 | on at the cast | an area flash, and an outline glow on each foe that fades by itself after 3 s (plays once, never loops into a later turn) | N/A | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | N/A | N/A |
| Its turns 1 to 56 | on; icon 56 down to 1 | - | N/A | N/A | N/A |
| Start of its turn 57 | gone before it acts | off 280 s after the cast | N/A | N/A | N/A |

#### SPPR201 Aid

**On:** one creature. **Does:** +1 to hit, damage and saves; +8 maximum HP and HP. **Lasts:** 150 s = **30 rounds**. Cast on the caster itself, the cast turn counts as its turn 1, so it is gone at the start of the caster's turn 31 counting the cast turn.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 30 | on at the cast | a sparkle a moment after the landing and a sound a little later; play once | N/A | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | N/A | N/A |
| Its turns 1 to 30 | on; icon 30 down to 1 | - | N/A | N/A | N/A |
| Start of its turn 31 | gone before it acts | off 150 s after the cast | N/A | N/A | no visual; the 8 extra HP go (never below 1 HP) |

#### SPPR303 Prayer

**On:** friends and foes within 60 ft of the caster, again every round. **Does:** friends +1 to hit, damage and saves; foes -1 to hit and damage. **Lasts:** 70 s = **14 rounds**, an aura on the caster.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (the caster's turn 1) | the aura starts; everyone in range gets the 6 s op 379/130 at once; the caster's aura icon 14, the target's op icon r2 | starts at the cast | a flash and a sparkle a moment after the landing, a sound later; play once | N/A | N/A |
| Other creatures' turns | no new pulse; what they have stays on | - | N/A | N/A | N/A |
| The caster's turns 2 to 14 | one pulse at the start of each: whoever is in range now gets it, whoever left keeps it until that pulse (as in real time: A/B) | one pulse every 5 s | N/A | N/A | N/A |
| Start of the caster's turn 15 | the caster's aura is gone; the target's latest 6 s pulse can remain until it expires (its icon can vanish while a refreshed op 379 is active) | off 70 s after the cast | N/A | N/A | N/A |
| Count | 14 pulses in all, the same as real time | 14 pulses | N/A | N/A | N/A |

#### SPWI103 Minor Embalming

**On:** the Nameless One only (refused on anyone else). **Does:** +2d4 HP, AC 1 better. **Lasts:** 150 s = **30 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (counts as its turn 1) | on at once; icon 30 | on at the cast | his embalming animation, a picture and a sound a moment after the landing; the animation plays once and holds no turn | N/A | N/A |
| Other creatures' turns | stays on; does not count down | - | N/A | N/A | N/A |
| Its turns 2 to 30 | on; icon 29 down to 1 | - | N/A | N/A | N/A |
| Start of its turn 31 | gone before it acts | off 150 s after the cast | N/A | N/A | N/A |

#### SPWI205 Greater Embalming

**On:** the Nameless One only. **Does:** +2 HP per level (40), AC 2 better. **Lasts:** 5 min = **60 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (counts as its turn 1) | on at once; icon 60 | on at the cast | as Minor Embalming, with a second sound a little later; plays once | N/A | N/A |
| Other creatures' turns | stays on; does not count down | - | N/A | N/A | N/A |
| Its turns 2 to 60 | on; icon 59 down to 1 | - | N/A | N/A | N/A |
| Start of its turn 61 | gone before it acts | off 5 min after the cast | N/A | N/A | N/A |

#### SPWI104 Fist of Iron

**On:** the caster. **Does:** fists hit harder; 100 % spell failure while it lasts. **Lasts:** 105 s = **21 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (counts as its turn 1) | on at once; icon 21 | on at the cast | an animation, a picture and a sound a moment after the landing; play once | the glow on the fists | N/A |
| Other creatures' turns | stays on; does not count down | - | N/A | the glow on the fists | N/A |
| Its turns 2 to 21 | on; icon 20 down to 1 | - | N/A | the glow on the fists | N/A |
| Start of its turn 22 | gone before it acts | off 105 s after the cast | N/A | N/A | the glow on the fists: gone at this turn start, before the creature acts (D5) |
| Any of its turns 1 to 21 | a cast fails | - | N/A | N/A | N/A |
| Its turn 22 | a cast works again | - | N/A | N/A | N/A |

#### SPWI114 Friends

**On:** the caster. **Does:** CHR +2d4. **Lasts:** 110-120 s (rolled) = **24 rounds**. The length is rolled: read it with `PSTF_Effects`; the rows below take the longest, 24 rounds.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (counts as its turn 1) | on at once; icon 24 | on at the cast | a sparkle and a glow come on a moment after the landing | the sparkle and the glow | N/A |
| Other creatures' turns | stays on; does not count down | - | N/A | the sparkle and the glow | N/A |
| Its turns 2 to 24 | on; icon 23 down to 1 | - | N/A | the sparkle and the glow | N/A |
| Start of its turn 25 | gone before it acts | off when its time is up | N/A | N/A | the sparkle and the glow: gone at this turn start, before the creature acts (D5) |

#### SPWI117 Seeking Flames

**On:** foes. **Does:** -1 to hit, -1 saves. **Lasts:** 30 s = **6 rounds**. An icon of 48 rounds was seen once: it must show 6.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 6 | on at the cast | flames and a glow come on each foe a moment after the landing | the flames and the glow on each foe | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | the flames and the glow on each foe | N/A |
| Its turns 1 to 6 | on; icon 6 down to 1 | - | N/A | the flames and the glow on each foe | N/A |
| Start of its turn 7 | gone before it acts | off 30 s after the cast | N/A | N/A | the flames and the glow on each foe: gone at this turn start, before the creature acts (D5) |

#### SPWI118 Scripture of Steel

**On:** allies, the caster too. **Does:** +1 to hit, +1 saves. **Lasts:** 30 s = **6 rounds**. Cast on the caster itself, the cast turn counts as its turn 1, so it is gone at the start of the caster's turn 7 counting the cast turn.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 6 | on at the cast | a sparkle a moment after the landing; plays once | N/A | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | N/A | N/A |
| Its turns 1 to 6 | on; icon 6 down to 1 | - | N/A | N/A | N/A |
| Start of its turn 7 | gone before it acts | off 30 s after the cast | N/A | N/A | N/A |

#### SPWI214 Luck

**On:** one creature. **Does:** LUCK +2 to +8 (one of seven rolls). **Lasts:** 100 s = **20 rounds**. Cast on the caster itself, the cast turn counts as its turn 1, so it is gone at the start of the caster's turn 21 counting the cast turn.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 20 | on at the cast | a sparkle and a sound a moment after the landing; play once | N/A | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | N/A | N/A |
| Its turns 1 to 20 | on; icon 20 down to 1 | - | N/A | N/A | N/A |
| Start of its turn 21 | gone before it acts | off 100 s after the cast | N/A | N/A | N/A |

#### SPWI216 Blur

**On:** the caster. **Does:** AC 3 better, saves +1, blurred. **Lasts:** 115 s = **23 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (counts as its turn 1) | on at once; icon 23 | on at the cast | the blur comes on at once | the caster drawn blurred | N/A |
| Other creatures' turns | stays on; does not count down | - | N/A | the caster drawn blurred | N/A |
| Its turns 2 to 23 | on; icon 22 down to 1 | - | N/A | the caster drawn blurred | N/A |
| Start of its turn 24 | gone before it acts | off 115 s after the cast | N/A | N/A | the caster is drawn sharp again at this turn start (D5) |

#### SPWI211 Strength

**On:** one creature. **Does:** STR +1d8 for a fighter (the engine's long time). **Lasts:** 100 min = **1200 rounds**. Cast on the caster itself, the cast turn counts as its turn 1, so it is gone at the start of the caster's turn 1201 counting the cast turn.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 1200 | on at the cast | a sparkle at once and another with a sound a moment later; play once | N/A | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | N/A | N/A |
| Its turns 1 to 1200 | on; icon 1200 down to 1 | - | N/A | N/A | N/A |
| Start of its turn 1201 | gone before it acts | off when its time is up | N/A | N/A | N/A |

#### SPWI219 Power of One

**On:** one creature. **Does:** STR +1d8+1 for a fighter; its effects have no parent, the icon must still say Power of One. **Lasts:** 50 min = **600 rounds**. Cast on the caster itself, the cast turn counts as its turn 1, so it is gone at the start of the caster's turn 601 counting the cast turn.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 600 | on at the cast | a sound and a sparkle at once, again a moment later; play once | N/A | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | N/A | N/A |
| Its turns 1 to 600 | on; icon 600 down to 1 | - | N/A | N/A | N/A |
| Start of its turn 601 | gone before it acts | off when its time is up | N/A | N/A | N/A |

#### SPWI406 Improved Strength

**On:** one creature. **Does:** STR up by the class's dice. **Lasts:** 100 s = **20 rounds**. Cast on the caster itself, the cast turn counts as its turn 1, so it is gone at the start of the caster's turn 21 counting the cast turn.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 20 | on at the cast | a 4 s screen tint, a sparkle and a sound at once; play once | N/A | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | N/A | N/A |
| Its turns 1 to 20 | on; icon 20 down to 1 | - | N/A | N/A | N/A |
| Start of its turn 21 | gone before it acts | off 100 s after the cast | N/A | N/A | N/A |

#### SPWI311 Zerthimon's Focus

**On:** the caster. **Does:** critical hit chance +3. **Lasts:** 100 s = **20 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (counts as its turn 1) | on at once; icon 20 | on at the cast | a picture and a sound a moment after the landing (play once); the glow comes on | the focus glow | N/A |
| Other creatures' turns | stays on; does not count down | - | N/A | the focus glow | N/A |
| Its turns 2 to 20 | on; icon 19 down to 1 | - | N/A | the focus glow | N/A |
| Start of its turn 21 | gone before it acts | off 100 s after the cast | N/A | N/A | the focus glow: gone at this turn start, before the creature acts (D5) |

#### SPWI504 Enoll Eva's Duplication

**On:** the caster. **Does:** twice the attacks per round (the SPL's 120 s, not the text's 60). **Lasts:** 2 min = **24 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (counts as its turn 1) | on at once; icon 24 | on at the cast | a 3 s screen tint, plays once; the duplicate image comes on (what its op 357/375 draw: check `ieres.py spl SPWI504`) | the duplicate image | N/A |
| Other creatures' turns | stays on; does not count down | - | N/A | the duplicate image | N/A |
| Its turns 2 to 24 | on; icon 23 down to 1 | - | N/A | the duplicate image | N/A |
| Start of its turn 25 | gone before it acts | off 2 min after the cast | N/A | N/A | the duplicate image: gone at this turn start, before the creature acts (D5) |
| Each of its 24 turns | it swings as its stat says (2, 3, 2 ...) | - | N/A | N/A | N/A |

#### SPWI308 Tasha's Unbearable Derisive Laughter

**On:** foes in the area. **Does:** a laugh that stops all action for 3 s, then AC 2 worse, -2 to hit, -2 damage. **Lasts:** the laugh 3 s = **1 round**; the penalties 100 s = **20 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | laugh and penalties on at once; icon 20 | on at the cast | a 12 s screen tint, the laugh's picture, glow and sound, partly a moment after the landing; they play to their end even into other creatures' turns, once | N/A | N/A |
| Its turn 1 | **turn lost** to the laugh (D1); penalties on | - | N/A | N/A | N/A |
| Its turns 2 to 20 | it acts; penalties on; icon 19 down to 1 | - | N/A | N/A | N/A |
| Start of its turn 21 | penalties gone before it acts | off 100 s after the cast | N/A | N/A | N/A |
| Watch for | today the laugh may cost no turn (D1), and once the penalties came only after the cast turn: both must be as above | - | N/A | N/A | N/A |

#### SPWI207 Ice Knife (the cold)

**On:** each foe a knife hits that fails its save. **Does:** -2 to hit per knife (they add up), 60 s at level 20. **Lasts:** 60 s = **12 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 12 | on at the cast | each knife's hit picture with its damage | N/A | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | N/A | N/A |
| Its turns 1 to 12 | on; icon 12 down to 1 | - | N/A | N/A | N/A |
| Start of its turn 13 | gone before it acts | off 60 s after the cast | N/A | N/A | N/A |
| Caster's next turn start | a knife that missed and lay on the ground melts | - | N/A | a missed knife lies on the ground until then | it melts |

##### 4.9.2 Disables

Under D1 a disable costs exactly as many of the victim's turns as it has rounds, rounded up, so even a 2 s stun
costs one whole turn (Litany's stun, Stygian Ice Storm's paralysis, Tasha's laugh). Under today's rule the same stun
costs no turn. That is part of the D1 decision.

#### SPWI101 Chromatic Orb (paralysis)

**On:** one foe, a save negates. **Does:** paralysed (the level 20 row: 40 s), and 4d10 damage. **Lasts:** 40 s = **8 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 8 | on at the cast | the orb hits with its damage; the victim freezes in place | the paralysed victim stands still, and our yellow paralysis pulse | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | the paralysed victim stands still, and our yellow paralysis pulse | N/A |
| Its turns 1 to 8 | **turn lost**: it ends at its start, the card greys, nothing is done; icon 8 down to 1 | - | N/A | the paralysed victim stands still, and our yellow paralysis pulse | N/A |
| Start of its turn 9 | gone before it acts; it acts normally in this turn | off 40 s after the cast | N/A | N/A | it all ends at this turn start, before it acts: the creature moves again, its glow and marks go (D5) |

#### SPWI108 Pacify

**On:** the 2-8 creatures the engine picks (not the clicked one: level 6 or less, not good, not undead). **Does:** stop fighting; a hit wakes them. **Lasts:** 140 s = **28 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 28 | on at the cast | a picture and a glow on each pacified creature | the glow and the picture on each pacified creature | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | the glow and the picture on each pacified creature | N/A |
| Its turns 1 to 28 | **turn lost**: it ends at its start, the card greys, nothing is done; icon 28 down to 1 | - | N/A | the glow and the picture on each pacified creature | N/A |
| Start of its turn 29 | gone before it acts; it acts normally in this turn | off 140 s after the cast | N/A | N/A | it all ends at this turn start, before it acts: the creature moves again, its glow and marks go (D5) |
| A hit on it in any turn | wakes at once; acts at its next turn | wakes on the hit | N/A | N/A | its glow and picture go on the hit |

#### SPWI115 Blindness

**On:** one foe, a save negates. **Does:** to hit 4 worse, AC 4 worse, blind. **Lasts:** 60 s = **12 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 12 | on at the cast | a 3 s screen tint (plays once); a picture a moment after the landing and a sound a little later; play once | our blind glints (statusfx) | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | our blind glints (statusfx) | N/A |
| Its turns 1 to 12 | acts, with the penalties on; icon 12 down to 1 | - | N/A | our blind glints (statusfx) | N/A |
| Start of its turn 13 | gone before it acts; it acts normally in this turn | off 60 s after the cast | N/A | N/A | it all ends at this turn start, before it acts: the creature moves again, its glow and marks go (D5) |

#### SPWI120 Vilquar's Eye

**On:** one foe, a save at -1 negates. **Does:** blind. **Lasts:** 30 s = **6 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 6 | on at the cast | as Blindness | our blind glints (statusfx) | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | our blind glints (statusfx) | N/A |
| Its turns 1 to 6 | acts, with the penalties on; icon 6 down to 1 | - | N/A | our blind glints (statusfx) | N/A |
| Start of its turn 7 | gone before it acts; it acts normally in this turn | off 30 s after the cast | N/A | N/A | it all ends at this turn start, before it acts: the creature moves again, its glow and marks go (D5) |

#### SPWI213 Horror

**On:** creatures within 30 ft that are not undead, a save negates. **Does:** panic: flees. **Lasts:** 30 s = **6 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 6 | on at the cast | fear sounds a moment after the landing and again later; play once | our violet skull over the head (statusfx) | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | our violet skull over the head (statusfx) | N/A |
| Its turns 1 to 6 | the engine's AI moves it (no orders from us, none from the player); icon 6 down to 1 | - | N/A | our violet skull over the head (statusfx) | N/A |
| Start of its turn 7 | gone before it acts; it acts normally in this turn | off 30 s after the cast | N/A | N/A | it all ends at this turn start, before it acts: the creature moves again, its glow and marks go (D5) |
| Each of its turns 1 to 6 | runs away, never swings | - | N/A | N/A | N/A |

#### SPWI217 Ignus' Terror

**On:** as Horror, a save at -1. **Does:** panic: flees. **Lasts:** 30 s = **6 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 6 | on at the cast | as Horror | our violet skull over the head | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | our violet skull over the head | N/A |
| Its turns 1 to 6 | the engine's AI moves it (no orders from us, none from the player); icon 6 down to 1 | - | N/A | our violet skull over the head | N/A |
| Start of its turn 7 | gone before it acts; it acts normally in this turn | off 30 s after the cast | N/A | N/A | it all ends at this turn start, before it acts: the creature moves again, its glow and marks go (D5) |

#### SPIN106 Horror (creature)

**On:** the party, cast by a foe. **Does:** panic: flees. **Lasts:** 50 s = **10 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 10 | on at the cast | as Horror | our violet skull over the head | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | our violet skull over the head | N/A |
| Its turns 1 to 10 | the engine's AI moves it (no orders from us, none from the player); icon 10 down to 1 | - | N/A | our violet skull over the head | N/A |
| Start of its turn 11 | gone before it acts; it acts normally in this turn | off 50 s after the cast | N/A | N/A | it all ends at this turn start, before it acts: the creature moves again, its glow and marks go (D5) |

#### SPWI307 Hold Undead

**On:** 1d3 undead (the living are untouched). **Does:** held. **Lasts:** 105-120 s by level = **24 rounds**. Needs a save with undead foes (the Mortuary): BLOCKED until set up.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 24 | on at the cast | a 5 s screen tint, plays once | the hold glow on each held undead | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | the hold glow on each held undead | N/A |
| Its turns 1 to 24 | **turn lost**: it ends at its start, the card greys, nothing is done; icon 24 down to 1 | - | N/A | the hold glow on each held undead | N/A |
| Start of its turn 25 | gone before it acts; it acts normally in this turn | off when its time is up | N/A | N/A | it all ends at this turn start, before it acts: the creature moves again, its glow and marks go (D5) |

#### SPWI401 Blacksphere

**On:** one foe. **Does:** force damage when it lands, then asleep for 10 s (the sleep sets in a moment later; the cast turn waits for it). **Lasts:** 10 s = **2 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 2 | on at the cast | the black sphere with the damage; its picture plays out by itself in the cast turn | the victim lies asleep | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | the victim lies asleep | N/A |
| Its turns 1 to 2 | **turn lost**: it ends at its start, the card greys, nothing is done; icon 2 down to 1 | - | N/A | the victim lies asleep | N/A |
| Start of its turn 3 | gone before it acts; it acts normally in this turn | off 10 s after the cast | N/A | N/A | it all ends at this turn start, before it acts: the creature moves again, its glow and marks go (D5) |

#### SPWI402 Confusion

**On:** 1-4 + level creatures. **Does:** confused. **Lasts:** 30 s = **6 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 6 | on at the cast | a picture a moment after the landing and two sounds later; play once | seven swirl glows and our confusion rings (statusfx) on each victim | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | seven swirl glows and our confusion rings (statusfx) on each victim | N/A |
| Its turns 1 to 6 | the engine's AI moves it (no orders from us, none from the player); icon 6 down to 1 | - | N/A | seven swirl glows and our confusion rings (statusfx) on each victim | N/A |
| Start of its turn 7 | gone before it acts; it acts normally in this turn | off 30 s after the cast | N/A | N/A | it all ends at this turn start, before it acts: the creature moves again, its glow and marks go (D5) |
| Each of its turns 1 to 6 | exactly one confusion roll by the engine; no orders | - | N/A | N/A | N/A |

#### SPWI502 Cone of Cold (paralysis)

**On:** foes in the cone. **Does:** 10d4 + 10 cold a moment after the cast (the cast turn waits for it), then paralysed 7 s. **Lasts:** 7 s = **2 rounds**. Today it loses 1 turn; under D1 it loses 2 and acts on its turn 3.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 2 | on at the cast | the cone; the frost burst and its sound with the damage; a 10 s screen tint, plays once | the paralysed victim stands still | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | the paralysed victim stands still | N/A |
| Its turns 1 to 2 | **turn lost**: it ends at its start, the card greys, nothing is done; icon 2 down to 1 | - | N/A | the paralysed victim stands still | N/A |
| Start of its turn 3 | gone before it acts; it acts normally in this turn | off 7 s after the cast | N/A | N/A | it all ends at this turn start, before it acts: the creature moves again, its glow and marks go (D5) |

#### SPWI603 Howl of Pandemonium

**On:** foes. **Does:** stunned; the engine picks the length by HD. **Lasts:** the engine's, by HD (read it with `PSTF_Effects`) = **2 rounds**. The rows take 2 rounds as an example: use each victim's own length.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 2 | on at the cast | the howl's wind across the screen, a 10 s tint, a picture and a sound; play once | our stun stars and lightning (statusfx) | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | our stun stars and lightning (statusfx) | N/A |
| Its turns 1 to 2 | **turn lost**: it ends at its start, the card greys, nothing is done; icon 2 down to 1 | - | N/A | our stun stars and lightning (statusfx) | N/A |
| Start of its turn 3 | gone before it acts; it acts normally in this turn | off when its time is up | N/A | N/A | it all ends at this turn start, before it acts: the creature moves again, its glow and marks go (D5) |

#### SPWI705 Stygian Ice Storm

**On:** foes in the area. **Does:** 8d8 cold with its ice, paralysed 4 s, and the storm's confusion. **Lasts:** 4 s = **1 round**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 1 | on at the cast | the ice drops, the screen shakes, the sound and the damage all together in the cast turn | the paralysed victim stands still | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | the paralysed victim stands still | N/A |
| Its turn 1 | **turn lost**: it ends at its start, the card greys, nothing is done; icon 1 | - | N/A | the paralysed victim stands still | N/A |
| Start of its turn 2 | gone before it acts; it acts normally in this turn | off 4 s after the cast | N/A | N/A | it all ends at this turn start, before it acts: the creature moves again, its glow and marks go (D5) |
| Confusion | as Confusion, for its own length (read it) | - | N/A | as Confusion | as Confusion |

#### SPWI805 Power Word, Blind

**On:** creatures up to 100 HP in all. **Does:** blind. **Lasts:** the engine's (115 s seen) = **23 rounds**. Set-up: a foe of 50 HP.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 23 | on at the cast | a glow pulse on each blinded creature | our blind glints | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | our blind glints | N/A |
| Its turns 1 to 23 | acts, with the penalties on; icon 23 down to 1 | - | N/A | our blind glints | N/A |
| Start of its turn 24 | gone before it acts; it acts normally in this turn | off when its time is up | N/A | N/A | it all ends at this turn start, before it acts: the creature moves again, its glow and marks go (D5) |

#### SPIN101 Litany of Curses (Morte)

**On:** one foe, a save negates. **Does:** berserk at Morte, AC, to hit and damage 2 worse; a 2 s stun at once. **Lasts:** 140 s = **28 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 28 | on at the cast | the curse picture on the victim | N/A | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | N/A | N/A |
| Its turns 1 to 28 | the engine's AI moves it (no orders from us, none from the player); icon 28 down to 1 | - | N/A | N/A | N/A |
| Start of its turn 29 | gone before it acts; it acts normally in this turn | off 140 s after the cast | N/A | N/A | N/A |
| The stun | costs its turn 1 under D1 (today none) | 2 s | N/A | our stun stars for that turn | they go with the stun |
| Each berserk turn | it goes for Morte | - | N/A | N/A | N/A |

##### 4.9.3 Spell objects that stay on the creature (op 375)

#### SPPR106 Protection from Evil

**On:** one creature. **Does:** AC 2 better, saves +2. **Lasts:** 140 s = **28 rounds**. Cast on the caster itself, the cast turn counts as its turn 1, so it is gone at the start of the caster's turn 29 counting the cast turn.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 28 | on at the cast | the protection comes on a moment after the landing, with a sound | the protection glow | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | the protection glow | N/A |
| Its turns 1 to 28 | on; icon 28 down to 1 | - | N/A | the protection glow | N/A |
| Start of its turn 29 | gone before it acts | off 140 s after the cast | N/A | N/A | the protection glow: gone at this turn start, before the creature acts (D5) |

#### SPPR302 Flamewalk

**On:** one creature. **Does:** +50 % fire resistance. **Lasts:** 150 s = **30 rounds**. Cast on the caster itself, the cast turn counts as its turn 1, so it is gone at the start of the caster's turn 31 counting the cast turn.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on at once (when the spell lands); icon 30 | on at the cast | the flame aura comes on a moment after the landing, with a sound | the flame aura | N/A |
| Other creatures' turns before its own | stays on; does not count down | - | N/A | the flame aura | N/A |
| Its turns 1 to 30 | on; icon 30 down to 1 | - | N/A | the flame aura | N/A |
| Start of its turn 31 | gone before it acts | off 150 s after the cast | N/A | N/A | the flame aura: gone at this turn start, before the creature acts (D5) |

#### SPWI102 Armor

**On:** the caster. **Does:** base AC 6. **Lasts:** until enough damage breaks it (no time limit).

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | on; the icon has no number | on at the cast | a sparkle and a sound a moment after the landing; the shimmer comes on | the armour shimmer | N/A |
| Every later turn | on; it never runs out by itself | - | N/A | the armour shimmer | N/A |
| The hit that breaks it (anyone's turn) | gone on that hit | gone on that hit | N/A | N/A | the shimmer disappears on that hit |

#### SPWI111 Shield

**On:** the caster. **Does:** AC 3 better, saves +1, immune to Magic Missile. **Lasts:** 500 s = **100 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (counts as its turn 1) | on at once; icon 100 | on at the cast | a picture and a sound a moment after the landing; the shield comes on | the shield | N/A |
| Other creatures' turns | stays on; does not count down | - | N/A | the shield | N/A |
| Its turns 2 to 100 | on; icon 99 down to 1 | - | N/A | the shield | N/A |
| Start of its turn 101 | gone before it acts | off 500 s after the cast | N/A | N/A | the shield: gone at this turn start, before the creature acts (D5) |
| Any of its turns 1 to 100 | a Magic Missile at it is refused | - | N/A | N/A | N/A |

#### SPWI119 Submerge the Will

**On:** the caster. **Does:** AC 4 better, saves +1 (the engine's 12.5 s per level). **Lasts:** 250 s = **50 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (counts as its turn 1) | on at once; icon 50 | on at the cast | the shield comes on in the cast turn, not a turn later; a picture and a sound a moment after the landing | the shield | N/A |
| Other creatures' turns | stays on; does not count down | - | N/A | the shield | N/A |
| Its turns 2 to 50 | on; icon 49 down to 1 | - | N/A | the shield | N/A |
| Start of its turn 51 | gone before it acts | off 250 s after the cast | N/A | N/A | the shield: gone at this turn start, before the creature acts (D5) |

#### SPWI203 Black-Barbed Shield

**On:** the caster. **Does:** AC 2 better; every melee hit on it costs the attacker 1d6 at once. **Lasts:** 10-30 s (rolled) = **6 rounds**. The length is rolled: the rows take the longest (6 rounds); read it.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (counts as its turn 1) | on at once; icon 6 | on at the cast | a 3 s screen tint (plays once); the barbs come on | the barbs | N/A |
| Other creatures' turns | stays on; does not count down | - | N/A | the barbs | N/A |
| Its turns 2 to 6 | on; icon 5 down to 1 | - | N/A | the barbs | N/A |
| Start of its turn 7 | gone before it acts | off when its time is up | N/A | N/A | the barbs: gone at this turn start, before the creature acts (D5) |
| A melee hit on it in a foe's turn | the attacker loses 1d6 on that hit | - | the barbs' hit picture | N/A | N/A |

#### SPWI209 Pain Mirror

**On:** the caster. **Does:** the first melee hit on it hurts the attacker as much. **Lasts:** 100 s = **20 rounds**, or until that hit.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (its turn 1) | on; icon 20 | on at the cast | the mirror comes on | the mirror | N/A |
| Its turns 2 to 20 | on until the first melee hit | - | N/A | the mirror | N/A |
| The first melee hit on it (a foe's turn) | the attacker takes the same damage; the mirror is gone | the same | N/A | N/A | the mirror disappears on that hit |
| Start of its turn 21, if nobody hit it | gone before it acts | off 100 s after the cast | N/A | N/A | the mirror disappears |

#### SPWI304 Cloak of Warding

**On:** the caster. **Does:** absorbs 3d4 + level damage. **Lasts:** 100 s = **20 rounds**, or until the damage is used up.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (its turn 1) | on; icon 20 | on at the cast | a picture for 3 s (plays once); the cloak comes on a moment after the landing | the cloak | N/A |
| Each hit on it (anyone's turn) | absorbed until the pool is used | - | N/A | the cloak | N/A |
| Pool used, or start of its turn 21 | gone on that hit, or before it acts | the same, or off 100 s after | N/A | N/A | the cloak disappears |

#### SPWI312 Infernal Shield

**On:** the caster. **Does:** fire heals it instead of hurting. **Lasts:** 100 s = **20 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (counts as its turn 1) | on at once; icon 20 | on at the cast | a picture for 3 s (plays once); the shield comes on a moment after the landing | the fire shield | N/A |
| Other creatures' turns | stays on; does not count down | - | N/A | the fire shield | N/A |
| Its turns 2 to 20 | on; icon 19 down to 1 | - | N/A | the fire shield | N/A |
| Start of its turn 21 | gone before it acts | off 100 s after the cast | N/A | N/A | the fire shield: gone at this turn start, before the creature acts (D5) |

#### SPWI314 Balance in All Things

**On:** the caster. **Does:** each melee hit on it hurts the attacker as much, for 5 hits (level / 4). **Lasts:** 100 s = **20 rounds**, or 5 hits.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (its turn 1) | on; icon 20 | on at the cast | the balance picture comes on | the balance picture | N/A |
| Hits 1 to 5 (foes' turns) | each one reflected on that hit | - | N/A | the balance picture | N/A |
| The 5th hit, or start of its turn 21 | gone on that hit, or before it acts | the same, or off 100 s after | N/A | N/A | the picture disappears |

#### SPWI601 Antimagic Shell

**On:** the caster. **Does:** immune to magic (it re-applies short resistances). **Lasts:** 5 min = **60 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (counts as its turn 1) | on at once; icon 60 | on at the cast | a 3 s screen tint (plays once); the shell comes on | the shell | N/A |
| Other creatures' turns | stays on; does not count down | - | N/A | the shell | N/A |
| Its turns 2 to 60 | on; icon 59 down to 1 | - | N/A | the shell | N/A |
| Start of its turn 61 | gone before it acts | off 5 min after the cast | N/A | N/A | the shell: gone at this turn start, before the creature acts (D5) |
| Every foe turn while it lasts | magic resistance 100 is up | - | N/A | N/A | N/A |

#### SPWI704 Guardian Mantle

**On:** the caster. **Does:** deflects melee and missile attacks. **Lasts:** 150 s = **30 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (counts as its turn 1) | on at once; icon 30 | on at the cast | a 5 s screen tint and a picture (play once); the mantle comes on a moment after the landing; seven sounds spread over the next seconds, each once | the mantle | N/A |
| Other creatures' turns | stays on; does not count down | - | N/A | the mantle | N/A |
| Its turns 2 to 30 | on; icon 29 down to 1 | - | N/A | the mantle | N/A |
| Start of its turn 31 | gone before it acts | off 150 s after the cast | N/A | N/A | the mantle: gone at this turn start, before the creature acts (D5) |
| Every foe turn while it lasts | attacks on it are blocked | - | N/A | N/A | N/A |

#### SPWI902 Conflagration (the flames)

**On:** each foe the movie sets alight, and anyone within 10 ft of a burning creature (vanilla spread, the party too). **Does:** 2d6 fire per burn. **Lasts:** 50 s = **10 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | the movie plays inside the cast turn, first frame to last; the flames start | the movie, then the flames | the movie; the flames light up on each victim | the flames on each victim | N/A |
| Its turns 1 to 10 | one burn at the start of each, then it acts | a burn every 3.4 s (the engine's round) | each burn's hit picture with its damage | the flames | N/A |
| Start of its turn 11 | no more burns | off 50 s after | N/A | N/A | the flames go out |
| Count | 10 burns: not real time's total (D6, F4) | about 14 burns | N/A | N/A | N/A |

#### SPWI602 Globe of Invulnerability

**On:** the caster. **Does:** spells of level 1-4 are refused while it stands inside. **Lasts:** its own time (read it from the engine with F1-F3).

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | the globe is up; one steady icon | up at the cast | a 7 s screen tint (plays once); the globe forms | the globe sphere | N/A |
| Every turn while it lasts | a level 4 spell at it is refused, a level 5 one lands, in anyone's turn | - | N/A | the globe sphere | N/A |
| The caster's turn start where its time is out | gone before the caster acts | gone when its time is up | N/A | N/A | the globe disappears |

##### 4.9.4 Projectiles that stay in the world

#### SPWI212 Swarm Curse

**On:** one creature. **Does:** 3 hits of 1d4 + level/3 (7-10 at level 20); it cannot cast for 15 s. **Lasts:** 15 s = **3 rounds**. As D2 asks; what main does today is in brackets.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | the swarm flies and lands; no hit; it cannot cast; icon 3; the cast turn may end at once [today: the turn waits 5 s, then hit 1] | lands at the cast, no hit | the swarm flies to the victim and settles on it; its pictures play a moment after the landing | the insect cloud swirling round the victim | N/A |
| Other creatures' turns | no hit | - | N/A | the cloud keeps swirling, not frozen [suspect today: frozen] | N/A |
| Its turn 1 | hit 1 at the start, then it acts; cannot cast; icon 3 (D1: the 3-round cannot-cast effect covers its first turn too) [today: hit 2, in the caster's next turn] | hit 1, 5 s after landing | hit 1's picture and sound with the damage | the cloud | N/A |
| Its turn 2 | hit 2 at the start; cannot cast; icon 2 | hit 2, 10 s after | hit 2's picture and sound | the cloud | N/A |
| Its turn 3 | hit 3 at the start; then the swarm is over; it still cannot cast in this turn; icon 1 | hit 3, 15 s after; over | hit 3's picture and sound | N/A | the swarm flies off at once and is gone within a second; its 15 s picture ends with it |
| Its turn 4 | it can cast again; the cannot-cast effect is gone | - | N/A | N/A | N/A |
| Count | 3 hits, each at the start of one of its turns, none in anyone else's | 3 hits | N/A | N/A | N/A |

#### SPWI408 Shroud of Shadows

**On:** the caster. **Does:** AC 3 better. **Lasts:** a rolled 15-30 s = **3-6 rounds** (4 seen; F1 gives the rule). The rows use N for the rolled number.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn (its turn 1) | on at once; icon N; the turn ends as usual after the cast [main: held up to 20 s] | on at the cast | the shroud wraps the caster, with a creaking sound; a 4 s screen tint (plays once) | the shroud around the caster | N/A |
| Other creatures' turns | stays on; holds no turn | - | N/A | the shroud, animating [main: it played its whole life out in real time and was gone long before the AC] | N/A |
| Its turns 2 to N | on; icon N-1 down to 1 | - | N/A | the shroud | N/A |
| Start of its turn N+1 | AC back before it acts | off when the rolled time is up | N/A | N/A | the shroud disappears at this same moment, not before |
| Real time (the report) | - | the shroud must stay exactly as long as the AC bonus, as in vanilla (A/B) | N/A | N/A | N/A |

#### SPWI701 Acid Storm

**On:** creatures standing in the area. **Does:** acid. **Lasts:** 30 s = **6 rounds**.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | the cloud lands; no hit yet | lands at the cast, no hit | a 10 s screen tint, pictures and a sound a moment after the landing (play once); the acid cloud forms | the acid cloud over the area | N/A |
| Its turns 1 to 6, while it stands in it | one acid hit at the start of each | a hit every 5 s | each hit's splash with its damage | the acid cloud | N/A |
| After 6 rounds | no more hits | gone after 30 s | N/A | N/A | the cloud disappears |
| Count | the same number of hits as real time | - | N/A | N/A | N/A |

#### SPWI113 Missile of Patience

**On:** whatever the caster clicks. **Does:** 3 shots of 2d8 (a save). **Lasts:** until the 3rd shot.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | the missile hovers | hovers | the missile appears | the missile hovers over the caster | N/A |
| Other creatures' turns | no shot | - | N/A | still hovering, not frozen | N/A |
| Any later turn of the caster | a click fires one shot | a click fires | the shot flies and hits with its damage | the missile | N/A |
| After the 3rd shot | gone; another click does nothing | gone | N/A | N/A | the missile is gone |

##### 4.9.5 Delayed hits and damage over time

#### SPWI201 Adder's Kiss

**On:** one foe. **Does:** 2-8 acid, then 2-8 again every round, 7 hits in all at level 20.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | the snake circles, flies and bites: hit 1; the turn waits for it | hit 1 at the bite | the snake circles over the caster, then flies; hit 1's picture | N/A | N/A |
| Its turns 1 to 6 | one hit at the start of each (hits 2-7), then it acts | a hit every 5 s | each hit's picture with its damage | N/A | N/A |
| Its turn 7 on | no more hits; no icon (vanilla) | - | N/A | N/A | N/A |

#### SPWI202 Black-Barbed Curse

**On:** one foe. **Does:** 4d4 piercing a moment after the cast.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | the barbs strike; the turn waits for the damage | the barbs strike a moment after the cast | a 3 s screen tint, the barbs, two sounds, the damage, all in the cast turn; play once | N/A | N/A |
| Later turns | nothing | - | N/A | N/A | N/A |

#### SPWI309 Vampiric Touch

**On:** one foe. **Does:** 10d6 drained to the caster a moment after the cast.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | the drain: both HP change at the same moment; the turn waits for it | the drain a moment after the cast | the drain pictures and sounds; the last one may finish just after the turn: allowed, once | N/A | N/A |
| Later turns | nothing | - | N/A | N/A | N/A |

#### SPWI505 Desert Hell

**On:** foes in the area. **Does:** four 1d10 fire hits in quick succession, save for half.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | all four hits; the turn waits for the last | four hits within the first seconds | the camera moves, the heat wave with each hit; play once | N/A | N/A |
| Later turns | nothing | - | N/A | N/A | N/A |

#### SPWI803 Deathbolt

**On:** one foe. **Does:** death on a failed save, else 10d6.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | the bolt flies for a long while, then the result; the turn waits for it (it once came in the next creature's turn) | the result when the bolt arrives | the bolt, then the death or the hit | N/A | N/A |
| Later turns | nothing | - | N/A | N/A | N/A |

#### SPWI909 Power Word, Kill

**On:** one creature of 120 HP or less. **Does:** death.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | it dies in the cast turn | dies a moment after the cast | a 10 s screen tint, the death animation and a shake; play once | N/A | N/A |
| Later turns | nothing | - | N/A | N/A | N/A |

#### SPWI301 Ball Lightning

**On:** up to 4 nearest foes. **Does:** the balls strike.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | every ball strikes; the turn waits for the last | the balls strike | each strike's picture with its damage | N/A | N/A |
| Later turns | nothing | - | N/A | N/A | N/A |

#### SPIN104 Sensory Touch (Grace)

**On:** one ally. **Does:** Grace takes 1d10 of its wounds.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Grace's turn | both HP change at the same moment | the same | N/A | N/A | N/A |
| Later turns | nothing | - | N/A | N/A | N/A |

#### SPIN107 Kiss (Grace)

**On:** one foe. **Does:** drains 2d4 to Grace (nothing when Grace is unhurt: vanilla).

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Grace's turn | both HP change at the same moment | the same | N/A | N/A | N/A |
| Later turns | nothing | - | N/A | N/A | N/A |

##### 4.9.6 Instant spells (one table for all of 4.8)

#### All instant spells

Cures, Heal, missiles, storms and meteors, Spiritual Hammer, Call Lightning, Blood Bridge, Infernal Orb, Elysium's Tears and Fires, Ax and Rune of Torment, Fiery Rain, Fire and Ice, Chain Lightning Storm, Blade Storm, Ignus' Fury, Mechanus Cannon, Celestial Host, Abyssal Fury, Skull Mob, Cloudkill, Raise Dead.

| Turn | What happens (turn-based) | Real time | Visual start | Visual constant | Visual end |
|---|---|---|---|---|---|
| Cast turn | every hit lands; the turn ends only after the last one | the same moments after the cast (A/B) | every picture and sound at the same moment as in real time; each hit's picture with its damage | N/A | a delayed sparkle or sound may finish just after the turn: allowed |
| Any later turn | nothing of this spell | - | N/A | N/A | N/A |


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

- **The repeating hits on the caster's turn are Swarm Curse and the CProjectileArea clouds.** Adder's Kiss and
  Conflagration hit at the victim's turn start; Swarm Curse hits 75 ticks into its caster's turns (`PulseBudget`),
  so its cast turn stands still for about 5 s after landing and then the hit comes. Acid Storm does the same: the
  TB cast turn was held for its acid, and the first hits landed before the victim's turn (F-19, 2026-12-29). D2
  decides both; the Swarm and Acid Storm are fixed (F-19 had written the Linux offsets on Windows; with
  0x3EE/0x3EC/0x3E6 the cast-turn hit is gone and Acid's cloud pulses at the victim's first turn). The other
  CProjectileArea subclasses stay on the engine path until their own run; the broad hold failed the all-spells suite.
- **Swarm Curse's pictures and its hits run on two clocks.** Its SPL op 370 pictures are presentation (world time,
  R3), its hits are on the paced projectile: in a fight they drift apart by however long the turns between take.
- **Shroud of Shadows' turn-based fix is not on main** (branch `fix/hit-chance-swarm-shroud`, commit 5f521e0, unit
  tests only). The real-time report is a separate question: nothing in the turn layer runs out of a fight
  (`ProjectileRuns` returns early when no fight runs), so a real-time fault is vanilla or another module.
- **D1 (N rounds cost N-1 turns) is still open** and touches every disable and debuff on a foe in 4.1 and 4.2.
