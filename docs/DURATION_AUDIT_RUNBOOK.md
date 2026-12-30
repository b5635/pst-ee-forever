# Duration audit runbook: how to run docs/DURATION_AUDIT_PLAN.md step by step

Written 2026-12-28 so that a small model (Claude Haiku) can run the spell checks of the plan mechanically on the dev
PC, after a stronger model or the user has done the parts that need judgment. The plan says **what** must happen
(section 4.9: one turn-by-turn table per spell). This file says **how** to check it and **how to write the result**.

## 0. Who does what

| Part | Who | What | Done when |
|---|---|---|---|
| A | a strong model (Opus) with the user | settle the facts, build the tool, get the user's decisions | every box of the gate (section 1) is ticked |
| B | Claude Haiku (or anyone) | run every spell's command, compare the output with its 4.9 table line by line, write the results | every row of section 3.6 has a verdict |
| C | a strong model | read the FAIL lines, reproduce, fix (CLAUDE.md: reproduce, A/B, unit test), run the row again | no FAIL left |

Part B never fixes anything. It reports.

## 1. The gate: Part B starts only when every box is ticked

Tick a box by writing the date and the commit after it.

- [x] **A1 F0 settled** (plan section 1): the unit of a delayed duration — 2026-12-28, commit 910f068:
      **ticks in PST:EE** (`engine_mode=3`; `CGameEffect::ResolveEffect` lin 1DFD20 does not x15 timing 3/4
      delays; only non-EE modes do). `tools/duration_list.py` `DELAY_IN_TICKS = True` matches and its comment
      now cites the answer; the plan's F0 row is answered. The optional real-time confirmation (`PSTF_Effects`
      on Cone of Cold's op 12 after the cast) is still open as a check, not a requirement
      (`docs/DURATION_AUDIT_INVESTIGATION.md` §5).
- [ ] **A2 F1-F4 settled**: Shroud of Shadows' life, Swarm Curse's counter and pictures, the attached-object kinds,
      the engine round for pulses. Their answers go into plan section 1 and into the 4.9 rows they change.
- [x] **A3 The user's decisions D1-D6** (plan section 2) written in the plan: **2026-12-29 the user chose the
      defaults**. D1/D2 are implemented on `audit/duration-audit-review`; D3-D6 and the visual probes remain to be
      checked. The task is now to fix every row until the defaults hold, not to leave the choices open.
- [ ] **A4 `tools\duration_follow.ps1`** (plan P1-P4) built on top of `tools\spell_follow.ps1`, with its test, and
      listed in CLAUDE.md. It writes exactly the lines of section 2. Checked by running row 1 of 3.6 in all three modes
      (tb and rt ran 2026-12-28 on SPPR101, before the fixes of findings F-09, F-11 and F-12: run all three again. Right:
      tb has `STEP cast-turn on=1 icon=r6` and `END own-turn 7`; rt and vanilla go on at about 0.7 s and off at about 30.7 s).
      **2026-12-28:** row 1 now passes after F-09/F-11/F-12/F-13 in all three modes: tb has `STEP cast-turn on=1 icon=r6`
      and `END own-turn 7`; rt and vanilla go on at 0.7 s and off at 30.7 s, vanilla with `icon=none`. Still unticked
      for the FX lines: P1 (`PSTF_FxLog`) is not built, so the visual columns remain NO DATA.
- [x] **A5 The commands of 3.6 checked**: the innate numbers confirmed — 2026-12-28, commit 910f068:
      the engine's own `CGameAIBase::DecodeSpell` (lin 185E80 / win 140165180) maps a `SpellNoDec` number to
      a resource (1000-1999 `SPPR%03d`, 2000-2999 `SPWI%03d`, 3000-3999 `SPIN%03d`, 4000-4999 `SPCL%03d`),
      so SPIN101 3101, SPIN104 3104, SPIN106 3106, SPIN107 3107 are right; every player-spell number in 3.6
      also matches `tests/unit/spell_table.h`. (`tools/spell_vet.py` cannot confirm numbers — it never reads
      them; do not use it for this.) The BLOCKED set-ups are left BLOCKED (rows 26 and 31).
- [x] **A6 The branch `fix/hit-chance-swarm-shroud`**: **merged** into the audit branch 2026-12-28 (merge commit
      13dcfe1; hit chance after a weapon switch, Swarm Curse leaves on world time, Shroud of Shadows on caster rounds).

## 2. What `tools\duration_follow.ps1` writes (Part A builds it to this, Part B reads it)

One file per run: `build\duration\<RES>.<owner>.<mode>.txt`. Modes: `tb` turn-based, `rt` real time with the mod,
`vanilla` real time with the mod dormant. One event per line:

> **What `-Mode vanilla` does, and why not `deploy -Remove`:** it runs the same real-time driver through
> `tools\with_ini.ps1 -AllOff` — every 0/1 switch off, which is the repository's "behaves exactly like vanilla"
> path — so the game's own clock decides. A true `deploy -Remove` run cannot
> produce the `RT` lines below at all: with no DLL there are no probes and no `launch.ps1` autoload, so the file
> would be empty. Use `deploy -Remove` only for the visual A/B (a recording, judged by eye); the numerical
> equality check of 3.3 runs against the `-AllOff` file. (Audit finding F-05, 2026-12-28.)
>
> With every switch off there are no status icons, so `icon=none` on every line of the vanilla file is right: compare the
> `on` column and the seconds. (Finding F-12: until 2026-12-28 this mode could not run at all. The fix has not been run in
> game yet, so gate A4 checks it first.)

| Line | Meaning |
|---|---|
| `STEP cast-turn on=<0 or 1> icon=<rN or none> state=<hex> hp=<n> stats=[<v,v,..>]` | the owner at the end of the cast turn |
| `STEP other-turn <name> on=.. icon=.. hp=..` | the owner during another creature's turn (once per such turn) |
| `STEP own-turn <K> on=.. icon=.. state=.. hp=.. hits=<HP lost at this turn start> acted=<0 or 1> lost=<0 or 1> stats=[..] att=[kind:ticks;..]` | the owner at the start of its own turn K (after the round clock stepped), and whether it then acted or lost the turn |
| `END own-turn <K>` | the first own turn start where the effect is gone (`END other-turn <name>` if it went then; an effect that was over within the cast turn has no END, only `on=0` at `STEP cast-turn`) |
| `FX START <res> <kind> on <who> at <step>` | a visual or sound of the spell starts (`<step>` = `cast-turn`, `other-turn <name>` or `own-turn <K>`) |
| `FX STOP <res> <kind> on <who> at <step>` | it is gone |
| `FX FROZEN <res> at <step>` | a visual of it did not move during a whole turn of another creature, while it should animate (D3) |
| `RT <seconds> on=.. icon=.. hp=.. stats=[..]` | real-time modes only: the owner once a second from the cast, and at every change |
| `RT-FX <seconds> START or STOP <res> <kind> on <who>` | real-time modes only: the visuals with their second |
| `DONE` / `ERROR <why>` | the run finished / could not run |

`<kind>` is one word: `picture`, `glow`, `tint`, `sound`, `shield`, `aura`, `swarm`, `shroud`, `highlight`, `pose`,
`flames`, `cloud`, `missile`, `animation`, `camera`, `shake`.

## 3. Part B: the procedure

### 3.1 Once, before the first spell

1. `tools\install_test_saves.ps1` (the all-spells save 000000990 must be there).
2. `tools\check.ps1` must end without errors; then `tools\deploy.ps1`.
3. Make sure nobody is playing: `Get-Process Torment` must show nothing.
4. Open `docs/DURATION_RESULTS.md`; if it does not exist, create it from the 3.5 template (the header and one
   section per spell).

### 3.2 For each row of section 3.6, in order

1. Check nobody is playing (3.1 step 3). Run the command three times, adding `-Mode tb`, then `-Mode rt`, then
   `-Mode vanilla`.
2. If a run ends with `ERROR` or has no `DONE`, run it once more. If it fails again, write `BLOCKED (<the ERROR
   line>)` for the whole spell and go to the next row.
3. Open the spell's table in `docs/DURATION_AUDIT_PLAN.md` section 4.9 (search for `#### <RES>`).
4. For **every** line of that table and **every** one of its five columns (What happens, Real time, Visual start,
   Visual constant, Visual end), find the evidence in the output files by the rules of 3.3, and write one result line
   (3.5). N/A cells are checked too (last row of 3.3).
5. After every five spells, commit `docs/DURATION_RESULTS.md` with the message `Duration audit results: <first RES>
   to <last RES>`, and push.

### 3.3 How to check each column

| Column | Where to look | Pass when | Otherwise |
|---|---|---|---|
| What happens, the "Cast turn" line | `STEP cast-turn` in the tb file | `on=1` (or `on=0` where the table says nothing is on yet), and the icon the table names | FAIL |
| What happens, "Other creatures' turns" | every `STEP other-turn` | `on` and `icon` the same as at the end of the cast turn; `hp` unchanged unless the table says a hit | FAIL |
| What happens, "Its turn K" or "Its turns 1 to N" | `STEP own-turn K` for each K in the range | `on=1`; the icon counts down (for "icon N down to 1", own turn K shows `r<N-K+1>`); `lost=1` where the table says turn lost; `acted=1` where it says it acts; `hits` above 0 where it says a hit, 0 where it does not | FAIL, naming the first K that differs |
| What happens, "Start of its turn N+1" | the `END` line | exactly `END own-turn <N+1>` | FAIL with what it says (`END own-turn 6` for an N of 6 = one turn short: the D1 case) |
| What happens, a "Count" line | the `hits` values above 0 | as many as the table says | FAIL with the count |
| Real time | `RT` lines of the rt file and of the vanilla file | the effect goes (`on=0`) at the table's time ±0.1 s in **both** files, and they differ by 0.1 s or less | FAIL; if rt and vanilla agree with each other but not with the table, write `VANILLA` |
| Visual start | `FX START` at `cast-turn` | a START of the kind the table describes, on the creature it names; "plays once" = its STOP is also at `cast-turn` and no START of the same res comes later | FAIL |
| Visual constant | `FX` lines between the start and the end | no STOP of that visual and no `FX FROZEN` before the end step | FAIL with the step of the STOP or FROZEN |
| Visual end | the `FX STOP` of the constant visual | at the same step as the `END` line | FAIL with its step (earlier = ended too soon, later = outlived its effect) |
| A cell that says N/A | the same lines | nothing of that kind: no visual still on after the cast turn for an N/A constant, no STOP at the end step for an N/A end | FAIL if something is there |
| A cell that says "a moment after the landing" | `RT-FX` in the rt file | any time inside the cast turn passes; write the seconds you saw in Seen | - |

Rows whose note says "long": only own turns 1 to 4 are followed in tb. Check those, check the end in the rt and
vanilla files only (add `-RtSeconds 520` to those two runs: they stop at 200 s otherwise; SPWI211 and SPWI219 last 50 minutes
and more, so their end is `NO DATA`), and write `END: real time only` in Seen on the "Start of its turn N+1" line.

Rows whose note says BLOCKED: write `BLOCKED (<the note>)` and do not run them.

### 3.4 Rules for Part B

- Never change code, the plan's expected values or the commands. If one looks wrong, say so in the Note and go on.
- Never mark a line `ok` without the output line that shows it. Copy that line (or its step and values) into Seen.
- Do not guess. If the output has no line for a check, the verdict is `NO DATA`, not ok.
- One spell at a time, in the order of 3.6. Do not skip rows.
- At the end, post a short summary: how many lines are ok, FAIL, VANILLA, NO DATA and BLOCKED, and the FAIL lines by
  spell.

### 3.5 The results file `docs/DURATION_RESULTS.md`

It starts with `# Duration audit results`, the date, the commit of main that was tested, and whether the branch
`fix/hit-chance-swarm-shroud` was in (gate A6). Then one block per row of 3.6:

```
## <row #> <RES> <spell name> (owner: <owner>)

| Turn (as in 4.9) | Column | Expected (copied from 4.9) | Seen (from the output) | Verdict | Note |
|---|---|---|---|---|---|
```

The verdict is exactly one of `ok`, `FAIL`, `VANILLA`, `NO DATA`, `BLOCKED`. A worked example, Blessing on the caster
(the resource names are made up: use the ones the output gives):

```
## 1 SPPR101 Blessing (owner: self)

| Turn (as in 4.9) | Column | Expected (copied from 4.9) | Seen (from the output) | Verdict | Note |
|---|---|---|---|---|---|
| Cast turn (counts as its turn 1) | What happens | on at once; icon 6 | STEP cast-turn on=1 icon=r6 | ok | |
| Cast turn (counts as its turn 1) | Real time | on at the cast | RT 0.0s on=1 (rt and vanilla) | ok | |
| Cast turn (counts as its turn 1) | Visual start | a sparkle and a chime on each ally, a moment after the landing; plays once | FX START SPARKLE picture at cast-turn; FX START CHIME sound at cast-turn; FX STOP SPARKLE at cast-turn; RT-FX 0.6s START SPARKLE | ok | 0.6 s after the landing |
| Cast turn (counts as its turn 1) | Visual constant | N/A | no FX line after cast-turn | ok | |
| Other creatures' turns | What happens | stays on; does not count down | STEP other-turn Morte on=1 icon=r6; STEP other-turn thug on=1 icon=r6 | ok | |
| Its turns 2 to 6 | What happens | on; icon 5 down to 1 | own-turn 2 r5, 3 r4, 4 r3, 5 r2, 6 r1, all on=1 | ok | |
| Start of its turn 7 | What happens | gone before it acts | END own-turn 7 | ok | |
| Start of its turn 7 | Real time | off 30 s after the cast | RT 30.0s on=0 (rt), RT 30.0s on=0 (vanilla) | ok | |
| Start of its turn 7 | Visual end | N/A | no FX STOP at own-turn 7 | ok | |
```

### 3.6 The commands, one row per run

Caster levels as the spell suite has them: Grace (priest) 14, the Nameless One (mage) 20. Owner `Morte` = cast on
another party member; owner `foe` = the Hive thug the script makes hostile (it always fails its saves unless
`-Saves pass` is added).

| # | Spell | Turns | Command (add `-Mode tb`, `-Mode rt`, `-Mode vanilla` for the three runs) | Note |
|---|---|---|---|---|
| 1 | SPPR101 | 8 | `tools\duration_follow.ps1 -Res SPPR101 -Caster Grace -Cast 'SpellNoDec(Myself,1101)' -Owner self -Turns 8 -Level 14 -Stats 9,10,11,12,13,50,151` |  |
| 2 | SPPR101 | 8 | `tools\duration_follow.ps1 -Res SPPR101 -Caster Grace -Cast 'SpellNoDec(Myself,1101)' -Owner Morte -Turns 8 -Level 14 -Stats 9,10,11,12,13,50,151` | second run: on another creature |
| 3 | SPPR103 | 8 | `tools\duration_follow.ps1 -Res SPPR103 -Caster Grace -Cast 'SpellNoDec(NearestEnemyOf(Myself),1103)' -Owner foe -Turns 8 -Level 14 -Stats 50,151` |  |
| 4 | SPPR104 | 4 | `tools\duration_follow.ps1 -Res SPPR104 -Caster Grace -Cast 'SpellNoDec(Myself,1104)' -Owner self -Turns 4 -Level 14` | long |
| 5 | SPPR105 | 4 | `tools\duration_follow.ps1 -Res SPPR105 -Caster Grace -Cast 'SpellNoDec(NearestEnemyOf(Myself),1105)' -Owner foe -Turns 4 -Level 14 -Stats 2` | long |
| 6 | SPPR201 | 32 | `tools\duration_follow.ps1 -Res SPPR201 -Caster Grace -Cast 'SpellNoDec(Myself,1201)' -Owner self -Turns 32 -Level 14 -Stats 1,7,9,10,11,12,13,50` |  |
| 7 | SPPR201 | 32 | `tools\duration_follow.ps1 -Res SPPR201 -Caster Grace -Cast 'SpellNoDec("Morte",1201)' -Owner Morte -Turns 32 -Level 14 -Stats 1,7,9,10,11,12,13,50` | second run |
| 8 | SPPR303 | 16 | `tools\duration_follow.ps1 -Res SPPR303 -Caster Grace -Cast 'SpellNoDec(Myself,1303)' -Owner self -Turns 16 -Level 14 -Stats 9,10,11,12,13,50,151` |  |
| 9 | SPPR303 | 16 | `tools\duration_follow.ps1 -Res SPPR303 -Caster Grace -Cast 'SpellNoDec(Myself,1303)' -Owner foe -Turns 16 -Level 14 -Stats 50,151 -EffectOp 379` | second run: the foe's side; the 6 s op 379 is refreshed every caster round and its icon can vanish while the newest effect is still active (use -EffectOp 379) |
| 10 | SPWI103 | 32 | `tools\duration_follow.ps1 -Res SPWI103 -Caster Nameless -Cast 'SpellNoDec(Myself,2103)' -Owner self -Turns 32 -Level 20 -Stats 1,2` |  |
| 11 | SPWI205 | 4 | `tools\duration_follow.ps1 -Res SPWI205 -Caster Nameless -Cast 'SpellNoDec(Myself,2205)' -Owner self -Turns 4 -Level 20 -Stats 1,2` | long |
| 12 | SPWI104 | 23 | `tools\duration_follow.ps1 -Res SPWI104 -Caster Nameless -Cast 'SpellNoDec(Myself,2104)' -Owner self -Turns 23 -Level 20 -Stats 51,52` |  |
| 13 | SPWI114 | 26 | `tools\duration_follow.ps1 -Res SPWI114 -Caster Nameless -Cast 'SpellNoDec(Myself,2114)' -Owner self -Turns 26 -Level 20` | rolled length: read N from the first PSTF_Effects line |
| 14 | SPWI117 | 8 | `tools\duration_follow.ps1 -Res SPWI117 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2117)' -Owner foe -Turns 8 -Level 20 -Stats 50,151` |  |
| 15 | SPWI118 | 8 | `tools\duration_follow.ps1 -Res SPWI118 -Caster Nameless -Cast 'SpellNoDec(Myself,2118)' -Owner self -Turns 8 -Level 20 -Stats 9,10,11,12,13,50,151` |  |
| 16 | SPWI214 | 22 | `tools\duration_follow.ps1 -Res SPWI214 -Caster Nameless -Cast 'SpellNoDec(Myself,2214)' -Owner self -Turns 22 -Level 20` |  |
| 17 | SPWI216 | 25 | `tools\duration_follow.ps1 -Res SPWI216 -Caster Nameless -Cast 'SpellNoDec(Myself,2216)' -Owner self -Turns 25 -Level 20 -Stats 2,9,10,11,12,13` |  |
| 18 | SPWI211 | 4 | `tools\duration_follow.ps1 -Res SPWI211 -Caster Nameless -Cast 'SpellNoDec(Myself,2211)' -Owner self -Turns 4 -Level 20` | long |
| 19 | SPWI219 | 4 | `tools\duration_follow.ps1 -Res SPWI219 -Caster Nameless -Cast 'SpellNoDec(Myself,2219)' -Owner self -Turns 4 -Level 20` | long |
| 20 | SPWI406 | 22 | `tools\duration_follow.ps1 -Res SPWI406 -Caster Nameless -Cast 'SpellNoDec(Myself,2406)' -Owner self -Turns 22 -Level 20` |  |
| 21 | SPWI311 | 22 | `tools\duration_follow.ps1 -Res SPWI311 -Caster Nameless -Cast 'SpellNoDec(Myself,2311)' -Owner self -Turns 22 -Level 20 -Stats 146` |  |
| 22 | SPWI504 | 26 | `tools\duration_follow.ps1 -Res SPWI504 -Caster Nameless -Cast 'SpellNoDec(Myself,2504)' -Owner self -Turns 26 -Level 20 -Stats 8 -CasterAttacks` |  |
| 23 | SPWI308 | 22 | `tools\duration_follow.ps1 -Res SPWI308 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2308)' -Owner foe -Turns 22 -Level 20 -Stats 2,50,151` |  |
| 24 | SPWI207 | 14 | `tools\duration_follow.ps1 -Res SPWI207 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2207)' -Owner foe -Turns 14 -Level 20 -Stats 7` | aim knives 2-5 by hand or accept 1 knife (CLAUDE.md: a scripted cast may throw one) |
| 25 | SPWI101 | 10 | `tools\duration_follow.ps1 -Res SPWI101 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2101)' -Owner foe -Turns 10 -Level 20` |  |
| 26 | SPWI108 | 30 | `tools\duration_follow.ps1 -Res SPWI108 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2108)' -Owner foe -Turns 30 -Level 20` | BLOCKED until Part A gives a set-up the engine picks |
| 27 | SPWI115 | 14 | `tools\duration_follow.ps1 -Res SPWI115 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2115)' -Owner foe -Turns 14 -Level 20 -Stats 2,7` |  |
| 28 | SPWI120 | 8 | `tools\duration_follow.ps1 -Res SPWI120 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2120)' -Owner foe -Turns 8 -Level 20 -Stats 2,7` |  |
| 29 | SPWI213 | 8 | `tools\duration_follow.ps1 -Res SPWI213 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2213)' -Owner foe -Turns 8 -Level 20` |  |
| 30 | SPWI217 | 8 | `tools\duration_follow.ps1 -Res SPWI217 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2217)' -Owner foe -Turns 8 -Level 20` |  |
| 31 | SPWI307 | 26 | `tools\duration_follow.ps1 -Res SPWI307 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2307)' -Owner foe -Turns 26 -Level 20` | BLOCKED until an undead save |
| 32 | SPWI401 | 4 | `tools\duration_follow.ps1 -Res SPWI401 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2401)' -Owner foe -Turns 4 -Level 20` |  |
| 33 | SPWI402 | 8 | `tools\duration_follow.ps1 -Res SPWI402 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2402)' -Owner foe -Turns 8 -Level 20` |  |
| 34 | SPWI502 | 4 | `tools\duration_follow.ps1 -Res SPWI502 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2502)' -Owner foe -Turns 4 -Level 20` |  |
| 35 | SPWI603 | 4 | `tools\duration_follow.ps1 -Res SPWI603 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2603)' -Owner foe -Turns 4 -Level 20` | N = the stun's own length (read it) |
| 36 | SPWI705 | 3 | `tools\duration_follow.ps1 -Res SPWI705 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2705)' -Owner foe -Turns 3 -Level 20` |  |
| 37 | SPWI805 | 25 | `tools\duration_follow.ps1 -Res SPWI805 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2805)' -Owner foe -Turns 25 -Level 20 -FoeHp 50` |  |
| 38 | SPIN101 | 30 | `tools\duration_follow.ps1 -Res SPIN101 -Caster Morte -Cast 'SpellNoDec(NearestEnemyOf(Myself),3101)' -Owner foe -Turns 30 -Stats 2,50,151` | innate number: Part A confirms 3101 |
| 39 | SPIN106 | 12 | `tools\duration_follow.ps1 -Res SPIN106 -Caster Morte -Cast 'SpellNoDec(NearestEnemyOf(Myself),3106)' -Owner foe -Turns 12` | needs a foe caster: Part A writes the set-up |
| 40 | SPPR106 | 30 | `tools\duration_follow.ps1 -Res SPPR106 -Caster Grace -Cast 'SpellNoDec(Myself,1106)' -Owner self -Turns 30 -Level 14 -Stats 2,9,10,11,12,13` |  |
| 41 | SPPR302 | 32 | `tools\duration_follow.ps1 -Res SPPR302 -Caster Grace -Cast 'SpellNoDec("Morte",1302)' -Owner Morte -Turns 32 -Level 14 -Stats 14,84` |  |
| 42 | SPWI102 | 6 | `tools\duration_follow.ps1 -Res SPWI102 -Caster Nameless -Cast 'SpellNoDec(Myself,2102)' -Owner self -Turns 6 -Level 20 -Stats 2 -FoeAttacks Player1 -FoePre 'ChangeStat(Myself,THAC0,0,SET)'` | no timer effect: follows 6 turns with no END, then watch for the breaking hit (an END line if the foe's swings break it) |
| 43 | SPWI111 | 4 | `tools\duration_follow.ps1 -Res SPWI111 -Caster Nameless -Cast 'SpellNoDec(Myself,2111)' -Owner self -Turns 4 -Level 20 -Stats 2,9,10,11,12,13` | long |
| 44 | SPWI119 | 4 | `tools\duration_follow.ps1 -Res SPWI119 -Caster Nameless -Cast 'SpellNoDec(Myself,2119)' -Owner self -Turns 4 -Level 20 -Stats 2,9,10,11,12,13` | long |
| 45 | SPWI203 | 8 | `tools\duration_follow.ps1 -Res SPWI203 -Caster Nameless -Cast 'SpellNoDec(Myself,2203)' -Owner self -Turns 8 -Level 20 -Stats 2 -FoeAttacks Player1 -FoePre 'ChangeStat(Myself,THAC0,0,SET)'` | rolled length |
| 46 | SPWI209 | 22 | `tools\duration_follow.ps1 -Res SPWI209 -Caster Nameless -Cast 'SpellNoDec(Myself,2209)' -Owner self -Turns 22 -Level 20 -FoeAttacks Player1 -FoePre 'ChangeStat(Myself,THAC0,0,SET)'` |  |
| 47 | SPWI304 | 22 | `tools\duration_follow.ps1 -Res SPWI304 -Caster Nameless -Cast 'SpellNoDec(Myself,2304)' -Owner self -Turns 22 -Level 20 -FoeAttacks Player1 -FoePre 'ChangeStat(Myself,THAC0,0,SET)'` |  |
| 48 | SPWI312 | 22 | `tools\duration_follow.ps1 -Res SPWI312 -Caster Nameless -Cast 'SpellNoDec(Myself,2312)' -Owner self -Turns 22 -Level 20 -Stats 14` |  |
| 49 | SPWI314 | 22 | `tools\duration_follow.ps1 -Res SPWI314 -Caster Nameless -Cast 'SpellNoDec(Myself,2314)' -Owner self -Turns 22 -Level 20 -FoeAttacks Player1 -FoePre 'ChangeStat(Myself,THAC0,0,SET)'` |  |
| 50 | SPWI601 | 4 | `tools\duration_follow.ps1 -Res SPWI601 -Caster Nameless -Cast 'SpellNoDec(Myself,2601)' -Owner self -Turns 4 -Level 20 -Stats 2,7,42,51,52,73 -During` | long |
| 51 | SPWI704 | 32 | `tools\duration_follow.ps1 -Res SPWI704 -Caster Nameless -Cast 'SpellNoDec(Myself,2704)' -Owner self -Turns 32 -Level 20 -FoeAttacks Player1` |  |
| 52 | SPWI902 | 12 | `tools\duration_follow.ps1 -Res SPWI902 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2902)' -Owner foe -Turns 12 -Level 20` |  |
| 53 | SPWI602 | 22 | `tools\duration_follow.ps1 -Res SPWI602 -Caster Nameless -Cast 'SpellNoDec(Myself,2602)' -Owner self -Turns 22 -Level 20 -During` | 75 ticks a level: the cast turn and 19 more |
| 54 | SPWI212 | 5 | `tools\duration_follow.ps1 -Res SPWI212 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2212)' -Owner foe -Turns 5 -Level 20 -Stats 51,52` |  |
| 55 | SPWI408 | 8 | `tools\duration_follow.ps1 -Res SPWI408 -Caster Nameless -Cast 'SpellNoDec(Myself,2408)' -Owner self -Turns 8 -Level 20 -Stats 2` | rolled 3-6 |
| 56 | SPWI701 | 8 | `tools\duration_follow.ps1 -Res SPWI701 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2701)' -Owner foe -Turns 8 -Level 20` |  |
| 57 | SPWI113 | 5 | `tools\duration_follow.ps1 -Res SPWI113 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2113)' -Owner foe -Turns 5 -Level 20` | do not run the command: the missiles need real clicks; run `tests\ingame\tbc_mop.lua` instead (it clicks the shots) and mark the row from its output |
| 58 | SPWI201 | 9 | `tools\duration_follow.ps1 -Res SPWI201 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2201)' -Owner foe -Turns 9 -Level 20` |  |
| 59 | SPWI202 | 3 | `tools\duration_follow.ps1 -Res SPWI202 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2202)' -Owner foe -Turns 3 -Level 20` |  |
| 60 | SPWI309 | 3 | `tools\duration_follow.ps1 -Res SPWI309 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2309)' -Owner foe -Turns 3 -Level 20` |  |
| 61 | SPWI505 | 3 | `tools\duration_follow.ps1 -Res SPWI505 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2505)' -Owner foe -Turns 3 -Level 20` |  |
| 62 | SPWI803 | 3 | `tools\duration_follow.ps1 -Res SPWI803 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2803)' -Owner foe -Turns 3 -Level 20` | the foe may die: then only the cast turn counts |
| 63 | SPWI909 | 3 | `tools\duration_follow.ps1 -Res SPWI909 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2909)' -Owner foe -Turns 3 -Level 20 -FoeHp 100` |  |
| 64 | SPWI301 | 3 | `tools\duration_follow.ps1 -Res SPWI301 -Caster Nameless -Cast 'SpellNoDec(NearestEnemyOf(Myself),2301)' -Owner foe -Turns 3 -Level 20` |  |
| 65 | SPIN104 | 3 | `tools\duration_follow.ps1 -Res SPIN104 -Caster Grace -Cast 'SpellNoDec("Morte",3104)' -Owner Morte -Turns 3 -Level 14 -OwnerHp 5` |  |
| 66 | SPIN107 | 3 | `tools\duration_follow.ps1 -Res SPIN107 -Caster Grace -Cast 'SpellNoDec(NearestEnemyOf(Myself),3107)' -Owner foe -Turns 3 -Level 14` |  |

Items, creature spells and EFF files (plan 4.7) are not in this list yet: a Part A model adds their rows here, in the
same form, once `docs/duration_audit.tsv` exists.

### 3.7 When all rows are done

1. Commit and push `docs/DURATION_RESULTS.md`.
2. Post the summary (3.4, last rule).
3. Part C takes the FAIL lines; each fix ends with that spell's row run again in all three modes.
