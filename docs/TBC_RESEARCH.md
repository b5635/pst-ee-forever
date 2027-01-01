# Turn-based combat: research notes, probes and tests

Companion to `TURN_BASED_COMBAT_EXTENSION_PLAN.md` (design) for the `tbc` module. This file records
**what the 3.2.2 engine actually does**, **how to find out more**, and **how each fact is asserted**.
Target: BG3-style turns (initiative order, one action + movement + one reaction per turn, explicit
End Turn, shared party initiative) on top of PST's own rules.

Status (2026-11-21, later): **turn-based combat runs in the game** (section 8). The notes below
were written first; section 8 describes what is now implemented and tested.

Status (2026-11-21, first pass):
- Done: pure core (`src/modules/tbc/`) with 12 unit cases; 12 new manifest entries checked statically;
  a dev Lua bridge (`[dev] lua=1`) verified in the running game.
- Not wired yet: the director does not take over creatures in game. Section 7 lists the hook points
  still to confirm.

---

## 1. The ways in (cheapest first)

| Layer | Tool | What it can tell you | Asserted by |
|---|---|---|---|
| L0 pure | `tools\check.ps1` -> `pstf_tests` | turn flow, budgets, APR, initiative, path clip, time maths | `tests/unit/test_tbc.cpp` |
| L0 static | `tools\check.ps1` -> `pstf_verify` | engine code bytes, RIP-relative targets (globals), static `.data` values | `src/engine/symbols.h`, `tools/pstf_verify.cpp` |
| RE lookup | `python -P tools/re.py ...`, `python -I tools/exe_bytes.py VA N [--rel32|--u32]` | logic (Linux), addresses/bytes (Windows) | becomes a manifest entry + test |
| **L1 scripted** | `tools\launch.ps1 -Lua tests\ingame\X.lua -Close` | loads a save with no input, runs X.lua in the engine state when the world is up; exit code = result | log lines; `error()` in X.lua fails the run |
| L1 startup Lua | `luaAuto.cfg` in the game folder (vanilla mechanism, §2.3) | runs our `PSTF_*` probes at boot (too early for options) | `pst_forever\logs\pst_forever.log` |
| L1 console | Ctrl+Space Lua console (§2) | anything during play: `PSTF_*`, `C:Eval(...)`, engine bindings | log lines `lua: NAME -> value` |
| L2 pipe (planned) | `tools\pstf.py` over `\\.\pipe\pst_forever` | same as console, but scriptable without a keyboard | not built yet |

Agent loop for an engine fact: find it with `re.py` (Linux logic, then Windows asm), dump the bytes
with `exe_bytes.py`, add a manifest entry plus a `pstf_verify` cross-check, read it at runtime
through `src/engine/` and expose it as a `PSTF_*` Lua probe. Then assert it in `PSTF_SelfTest`.

---

## 2. The in-game Lua console (vanilla engine feature)

### 2.1 Turning it on
`CScreenWorld::OnKeyDown` (lin 4337F0) opens the `cheatConsole` menu (key code 32, space) only when
`CInfGame` option `Cheats` **or** `Debug Mode` is set (CInfGame +0xB94C / +0xB960 on Linux:
`*((_DWORD*)v3 + 11859 / 11864)`). Both are read from
`Documents\Planescape Torment - Enhanced Edition\Baldur.lua`:

```lua
SetPrivateProfileString('Game Options','Cheats','1')         -- CInfGame::LoadOptions
SetPrivateProfileString('Program Options','Debug Mode','1')  -- CBaldurChitin::LoadOptions (also sets a debug flag on the world screen)
SetPrivateProfileString('Program Options','Logging On','1')  -- CChitin::m_bUseLogs (engine log)
```

On this machine `Baldur.lua` has neither (checked 2026-11-21); not changed without the owner's OK.
The usual EE binding is **Ctrl+Space**; confirm the modifier on first use.
The console text box is `luaEditArea`; input goes to `Infinity_LuaConsoleInput`.

### 2.2 What the console can do
- **Raw Lua 5.2** in the engine's single global state (the same state the `.menu` UI uses).
  The standard libs are `_G, table, string, bit32, math, debug` (no `io`, `os`, `package`; see IESDP
  `file_formats/ie_formats/lua_globals.htm`).
- **`C:Eval('<BCS action>')`** (`CLUAConsole::Eval(CString,int)`, lin 27BFE0): parses the text with
  `CAIScriptFile::ParseResponseString` and queues the actions on a creature through its
  `InsertAction` vtable slot. Parse errors show as "Action Errors:" overhead text. This is the
  cheapest way to **stage combat**: `C:Eval('Attack(NearestEnemyOf(Myself))')`,
  `C:Eval('ChangeEnemyAlly(Myself,ENEMY)')`, `C:Eval('CreateCreature("...",[x.y],0)')`.
- Other `C:` methods (Linux names): `CreateCreature, CreateItem, AddGold, SetGlobal, GetGlobal,
  MoveToArea, ExploreArea, AdvanceRealTime(ticks), SetHour, EnableCheatKeys, PlaySound,
  DisplayText, WriteScript, TestAllDialog, StrrefOn/Off, LogMessages`. Cheats: `CLUACheats::*`
  (`CowKill, DrizztAttacks, DrizztDefends, Hans, Midas, FirstAid, CriticalItems`).
- Engine objects from the tolua chunk: `game`, `timer = game:GetWorldTimer()`, `worldScreen`, ...
  (IESDP lua_globals; BG:EE-derived, confirm per method on PST:EE).
- Output: `Infinity_DisplayString(tostring(x))` (overhead/log text) and `Infinity_Log(...)` both exist
  in PST:EE's `uiLoadFunctions`. Our probes also log every result, so the console never has to be read.

### 2.3 `luaAuto.cfg` / `luaAutoS.cfg`
`CLUAConsole::LuaInit` (lin 27AAB0, win 140226220) runs `luaL_loadfilex("luaAuto.cfg")` + `pcall`
right after the engine bindings and `C` exist; `LuaUninit` runs `luaAutoS.cfg` at shutdown. Both are
read from the working directory (the game folder). A missing file is silently ignored.
- **Order fact (measured in game 2026-11-21):** `luaAuto.cfg` runs **before**
  `CInfGame::LoadOptions`. `ROUND_LENGTH` is still its static 100 at that point, so round-length
  checks must run later (console or a later hook). The game object already exists.
- Test use: drop a `luaAuto.cfg` that calls `PSTF_*` probes, launch, read our log, delete the file.
  That is how the 2026-11-21 check below ran.

### 2.4 Loading a save with no input (`tools\launch.ps1`)
- `CScreenStart::OnContinueGame` (lin 40F4C0, win 1403459A0) loads the save Baldur.lua names in
  `'Game Options','Last Save PST'` (`GetContinueSaveGameName`: `"Last Save %s"` + campaign "PST").
- `launch.ps1` writes that key, starts the game with `PSTF_AUTOLOAD=1`; the `dev` module ticks every frame
  (redirected `call CChitin::SynchronousUpdate` in `CBaldurChitin::SynchronousUpdate`, win 140144254), waits
  30 frames on the start screen, calls `OnContinueGame`, waits 60 frames on the world screen, then runs
  `PSTF_RUN_LUA` through `luaL_loadfilex` + `lua_pcallk` on `g_lua`. Logic: `autoload_logic.h` (unit-tested).
- Active screen = `chitin+0x260` compared with start `+0x1138`, world `+0x1148`, load `+0x1110`.
- Measured 2026-11-21: start screen at frame 1 (movies off), Continue at frame 30, world at frame 31,
  script at frame 90, about 3 s after launch. Engine switches `+loadgame`/`+newgame` exist in
  `CChitin::ParseCommandLine` but only set flags (multiplayer path); not used.
- Movies: `'Program Options','Disable Movies'` makes `CBaldurProjector::PlayMovie` return at once (all movies).

### 2.5 Our probes (`[dev] lua=1`, `src/modules/dev/lua_bridge.cpp`)
Registered at the `luaAuto.cfg` call site (win 14022627A, redirected through a near trampoline).
They only read engine state, on the game thread.

| Function | Returns | Verified |
|---|---|---|
| `PSTF_Version()` | build string | in game |
| `PSTF_EngineMode()` | `CChitin::ENGINE_MODE` (3 = PST:EE) | in game: 3 |
| `PSTF_RoundLength()` | `CGameAnimationType::ROUND_LENGTH` ticks | in game: 100 at luaAuto time, **51 with a save loaded** |
| `PSTF_Screen()` | active screen: start/load/world/other/none | in game: world |
| `PSTF_WorldTime()` | `ticks, running` (`CInfGame::m_worldTime`) | static only |
| `PSTF_RoundsForSeconds(s)` | effect rounds at the live round length | in game: 15 s -> 3 at 100 ticks |
| `PSTF_TbcSim(seed)` | director fight summary at the live round length | in game: `winner=party rounds=3 swings=10 clock=200` |
| `PSTF_SelfTest()` | `"ok"` or a list of failed engine-fact checks | in game: `ok` with a save loaded |

Console recipe (once Cheats is on): `Infinity_DisplayString(PSTF_SelfTest())`, then
`Infinity_DisplayString(PSTF_RoundLength())` -> expect `ok` / `51`.
Measure ticks per real second: call `PSTF_WorldTime()` twice about 10 s apart and compare the log
lines (expected 15 per second at normal speed, unpaused).

---

## 3. Engine facts for turn-based combat (3.2.2)

`lin` = Linux EA (logic), `win` = Windows EA (hook/bytes). "Static" = asserted by `pstf_verify`.

### 3.1 Time
| Fact | Evidence | Asserted |
|---|---|---|
| 15 game ticks per game second | `CGameAIBase::Wait` (lin 60E9B0) `*15`; effect `AddEffect` paths `/0xF`; IESDP "7 AI updates = 7/15 s" | unit (`kTicksPerSecond`) |
| Day = 108000 ticks (24 h x 300 s x 15) | `CTimerWorld::UpdateTime` (lin 345D00, win 1402B3490) `% 0x1A5E0` | unit |
| **PST round = 51 ticks (3.4 s)**, other EE = 100 | `CInfGame::LoadOptions` (lin 3679E0 L326-331; win 1402E775C/776A/777D): `"Round Length"` default `ENGINE_MODE==3 ? 51 : 100` | static (bytes + RIP targets + `.data`=100) |
| `ROUND_LENGTH` global | win 14071F5FC (Linux E6A174); user-overridable in Baldur.lua | static + `PSTF_RoundLength` |
| `ENGINE_MODE` | win 1407CB718 (bss), set by `initEngineSettings` from `engine.lua` `engine_mode=3` | static + in game (3) |
| World clock | `[[g_pBaldurChitin 14072C278] + 0x10C8] + 0x7820` = `CTimerWorld` {+0 u32 ticks, +4 u8 running} | static (28-byte chain at 14035432E) |
| Real-time render rate | `CChitin::TIMER_UPDATES_PER_SECOND` = "Maximum Frame Rate" (10..90, default 30; this machine 40) | not yet |

> **Plan correction.** `TURN_BASED_COMBAT_EXTENSION_PLAN.md` says "a combat round is 5 seconds".
> The engine's PST:EE round is 51 ticks = 3.4 game seconds. A 15 s debuff is 225 ticks, which is
> `RoundsForSeconds(15, 51)` = 5 rounds (4.41 rounded up). The plan's "3 rounds" only holds for a
> 5 s round. Decide with the owner which one the turn clock uses; the code takes the engine value.

> **Layout warning.** The Windows `CBaldurChitin` has the game pointer at +0x10C8; Linux has it at
> +0x1118 (`g_pBaldurChitin[547]`). Linux offsets in this class are **not** valid on Windows.
> `CInfGame` offsets checked so far agree (+0x7820 timer, +0xA178/+0xA180 area list).

### 3.2 Attacks, initiative, rounds
- APR is stored as a short: 0..5 attacks, 6..10 = 0.5..4.5 (`v - 5.5`), >10 = 0
  (`CDerivedStats::NumAttacksShortToFloat`, lin 17EA10). Unit-tested in `AprHalvesFromStat`.
- The engine already has **per-swing initiative** inside the attack round: `CGameSprite::Swing`
  (lin 4EAC10 L377-403) sets a delay = weapon speed (ability byte 18) minus a stat, plus
  `rand(INITIATIVE_RANGE) - INITIATIVE_RANGE/2`, clamped 0..10, stored at sprite +0x484C (`this+9254*2`).
  The director must let this play out (or zero it) inside our turn. **Find out:**
  `re.py data "CGameSprite::INITIATIVE_RANGE"`, then `re.py code CGameSprite::Swing --lines 370-410 --win`.
- `Swing` raises `AttackedBy`/`HitBy` triggers itself (L230-231): a turn that drives the engine's
  own `Attack` action keeps the script-visible side effects for free. Prefer issuing real actions
  (`C:Eval`-style `InsertAction`) and gating *when* they run over re-implementing swings.
- Callers of `Swing`: `Attack`, `AttackReevaluate`, `RunAwayFrom`, `ProtectPoint`, `ProtectObject`.

### 3.3 "Are we in combat?" (combat start/end signals)
- Area battle music: `CGameArea::AIUpdate` (lin 1B8840) decrements a counter at area +0xFC4
  (`this+1009*4`, Linux) and drops song 3 (battle) when it reaches 0. `CGameSprite::Attack` /
  `AttackReevaluate` and `CMessageStartCombatMusic::Run` call `PlaySong(3)`. Candidate start/end
  signal that matches what the player hears. **Confirm the Windows offset** in `re.py code CGameArea::AIUpdate --win`.
- `CInfGame::CanRestParty` / `CGameArea::PSTCanRestParty` scan for nearby hostiles ("cannot rest").
  That is the engine's own definition of "enemies near".
- Hostility: `CAIObjectType::IsEnemyOf` (lin 5E4CC0, win 14012B7A0), `GetEnemyOf`. EA lives in the
  sprite's `CAIObjectType` at sprite +0x30 (`this+48`).

### 3.4 Taking a creature over
- Per-sprite update: `CGameSprite::AIUpdate` (lin 53A510, win 1403B4330, vtable): effects
  (`ProcessEffectList`), walking (`AIUpdateWalk`), animation, bounce, markers.
  Script and action processing: `CGameSprite::ProcessAI` (lin 4FA830, win 140421830, vtable).
  **Plan:** gate `ProcessAI` and `AIUpdateWalk` for director-owned ids only; keep animation running.
  **Find out:** the vtable slot of each on Windows (`re.py xref CGameSprite::ProcessAI --win`; it has no
  direct callers: it is called through the vtable from `CGameArea::AIUpdate`).
- `CGameSprite::SetActiveAI(int)` (lin 522DE0) is the engine's own deactivation: it frees the path and
  marks the pending `CSearchRequest` stale. It is too heavy for takeover (it also leaves the search
  map) but shows what a clean stop has to drop.
- **Pathfinding runs on its own thread** (`SearchThreadMain`, lin 341660, win 1402AEAB0). Requests are
  `CSearchRequest` with states WAITING/PROCESSING/STALE. A path preview is therefore asynchronous:
  queue a request on the game thread, wait for the result event, then `ClipPath`. Never touch the
  request from our code off the game thread. (This is the PST:EE form of the fork's "stale cache" lesson.)
- Pause: `CScreenWorld::TogglePauseGame` (lin 42F250, win 1403678A0), `CTimerWorld::StopTime/StartTime`.
  Pausing stops the whole world, so a "pause between turns" design breaks hard requirement 2. Keep it
  only as a fallback prototype.

### 3.5 Names the port got wrong
- The Lua API block, `CString`, `CAIAction` and the other labels EEex disagreed on are right since 2026-12-02
  (`manual_names.tsv`, plan phase 5). What is still off:
- win 14061BAE0 "`CAIAction::~CAIAction`" is an unwind stub: Torment inlines the CAIAction destructor as five CString
  destructors.
- The Windows `CInfGame::LoadOptions` pseudocode is cut short by `__noreturn`: read `re.py asm ... --all`.

### 3.6 Facts from the EEex Torment port (confirmed in our dumps; full list `docs/EEEX_FINDINGS.md` §6)
- **CheckSave roll arguments** are (death, wands, poly, breath, spell, magic resistance): lin 1FBED0 L318 bit 0x04
  -> `a3` vs stats +0x14, L341 bit 0x08 -> `a4` +0x16, L361 bit 0x10 -> `a5` +0x18 (`src/engine/save_rolls.h`).
- **Roll bytes** sprite +0x49A0..+0x49A8 (death, wands, poly, breath, spell, MR, probability, wild level, wild surge)
  are re-rolled by every `ProcessEffectList` pass (win 1404231E0 L173), `AIUpdate` (L230) and `QuickLoad` (L254).
  A held combatant re-evaluates effects every tick, so its rolls change every tick; one spell's effects share a roll
  only when they land in the same pass.
- **Hit** (lin 4C29F0, win 1404147B0): threshold = THAC0 - AC, +3 vs a PC while the party holds NTOKEN and the
  attacker's animation is 0x7703/0xF04E/0xF04F (L171-L176), +4 for an undead non-PC attacking a PC while
  `Dead_Truce` == 1 (L178-L190); roll d20 + luck (stats +0x42) clamped 1..20 (L154-L167); + the target's AC modifier
  for the ability's damage type (ability +0x1C, L200-L266); + HitMod (stats +0x200, L272); further terms from L275;
  halved when sprite byte +0x48B0 is set (L613); hit = total >= threshold (L565); `FeedBack(4, total, hit, roll, ..)`
  (L638) does not carry the threshold. The hover chance runs this function dry with a forced d20 (`engine::HitNeeds`:
  d20 call 1404148C2, `ApplyCriticals` 1404154F8 / 1404156D0 skipped, verbose rolls CInfGame +0xB990 off), never a copy
  of its terms.
- **Renderable flag**, sprite +0x3910 (PST only): `CGameSprite::Render` returns early when it is 0 (win 1403DD820
  L194); GetNearest/GetAllInRange/GetAllInPoly/GetAllTypeInArea/GetCharacterCriteria/Spell/GroupAttack skip such
  sprites; Abyssal Fury, Celestial Host, Conflagration and Death Bolt read and write it; `CMessageSetRenderable::Run`
  sets it. The fourth value of our `ActiveFlags` probe.
  The action `SetRenderable(object, bool)` (467) works from scripts. Celestial Host hides the whole street, caster and
  party included, for about 40 s (`cinematic.lua`). We draw nothing for such a creature (`engine::HiddenSprite`), and one
  that is not in the fight yet neither starts nor joins one.
- **CInfinity +0x45C**: a cinematic spell drives the camera; `SetScrollDest` stops clamping (win 140309478). Celestial
  Host keeps it set from start to end. `engine::CinematicCamera()`: follow camera, turn pan and key scroll wait.
- **Pausing turns the clock back**: `CTimerWorld::StopTime` (lin 346150, win 1402B33C0) does `gameTime - 1` every time it
  runs: the pause key, a description window opened from the hotbar, a dialogue, a container. `now < last` alone is no
  sign of a loaded game (it ended fights until 2026-12-02): `ClockSaysLoaded` (round_rules.h) wants more than 8 ticks.
- **Menu screens and the clock**: every screen pauses the world (`TogglePauseGame`) but the map: `CScreenMap::EngineActivated`
  (lin 401860) calls `StartTime`, so the world runs behind it. Each change from one screen to the next is one more `StopTime`, a tick
  back. In a single player fight `MenuTick` (tbc_module.cpp) stops the clock on any menu screen (`engine::HoldWorldTime`: the
  running byte only, no tick back) and moves the held effects with what it still did. The engine starts it again with the world screen.
  So "the clock is lower than at the last look" is no sign of a loaded game: ask `ClockSaysLoaded` (over 8 ticks back). `AttributeOrphans`
  did not, and a Curse (op 379 with no parent) lost its spell, its icon and got the wear-off sound in every menu.
- **Runtime script strings** (`C:Eval`, `PSTF_EvalAs`) lose spaces and most punctuation, compiled BCS keep them (EEex):
  use names without spaces and compare strings loosely.
- **StartDialog crash** (vanilla, EEex): a dialogue started while a party member is between areas (`m_pArea` null) crashes
  `CScreenWorld::StartDialog` (PT 0x3658A1). Tests must not start one while members travel one by one.
- **Stagger**: `AIUpdate` runs some per-sprite work when `(worldTime & 7) == (id & 7)` (L403), some every 16 ticks
  (L1006); mask byte 7 at 0x14062C8AB (BG2EE: 1).
- **Scripted rest**: `RestParty()` and `RestPartyEx(Gold,HpBonus,DisableMovie)` are both action 230; ExecuteAction
  case 0xE6 (lin 197460 L1536) passes `HpBonus + (ENGINE_MODE != 3)`, so a bare `RestParty()` heals 0 per pass in PST
  and hangs the game while someone stays hurt (EEex reproduced it). Use `RestPartyEx(0,10,FALSE)` in tests, as the
  inn dialogues do.

---

## 4. How the BG3 turn maps onto PST (implemented in the director)

| BG3 | Here | Code |
|---|---|---|
| Initiative once per fight | `d10 - dex reaction bonus`, lower first; ties: the player's party, roll, kind, id | `Initiative`, `InitBefore` |
| Shared initiative for adjacent party members | the player's own party members next to each other in the order act at the same time (`[tbc] shared_turns`), each with its own turn state; the player's orders go to one of them (`g.focus`), a click on a card, portrait or body moves them; the foe goes once all have ended. Neutral or allied NPCs on the party's side (`Recruit::player` false) act on their own place in the order and split the party's run like a foe | `Director::SetShared`, `FormSwarm`, `GiveFocus`, `SwitchByPlayer`, `MoveFocusOn` |
| Swarm AI: weak foes act at once | hostile neighbours in the order of one kind (`swarm.h`: same name, no spells, few HP and little XP beside the party, one view) act together, 4 at most; each has its own turn state. Neutral or allied NPCs never swarm | `Director::FormSwarm`, `Acting`, `ActAs` |
| Action | one action: attack round **or** cast **or** use item/swap | `BeginSwing`, `BeginAction` |
| Extra Attack | native APR: 3/2 = 2 swings, then 1, alternating per own round | `AttacksThisRound` |
| Movement | pixel budget; path clipped once and reused for preview and walk | `ClipPath`, `BeginMove` |
| Reaction | one opportunity attack, refreshed at its own turn start | `Reaction`, `LeavesReach` |
| End Turn | explicit, or automatic when nothing is left; never while moving/swinging/casting | `EndTurn`, `MaybeAutoEnd` |
| Late joiners | wait until next round if their slot already passed | `Director::Join` |
| Bonus action | **PST has none.** Open decision: none (default), or quick-slot items | - |

---

## 5. Tests

### 5.1 Exist (run by `tools\check.ps1`)
- `tests/unit/test_tbc.cpp`: time maths, APR encoding, initiative order/ties, RNG determinism, path
  clipping, opportunity check, director turn flow, 3/2 APR over two rounds, group switching, groups
  split by a hostile or an allied NPC, reactions, late joiners, removal/death/end, deterministic sim.
- `pstf_verify`: Lua API bytes; the `luaAuto.cfg` call goes to `luaL_loadfilex`; LoadOptions
  round-length bytes plus RIP targets (ENGINE_MODE, ROUND_LENGTH); static ROUND_LENGTH = 100;
  world-clock chain: chitin global, +0x10C8, +0x7820, call to `UpdateTime`.

### 5.2 To build next (cheapest layer that can catch it)
1. ~~Console run of `PSTF_SelfTest`~~ done via `launch.ps1 -Lua tests/ingame/smoke.lua`: `ok`, round length 51.
2. **Real ticks per second**: two `PSTF_WorldTime()` samples; assert ~15/s unpaused and 0 paused.
3. **Effect duration census** (static/RE): every `ROUND_LENGTH` user (39 refs:
   `re.py data CGameAnimationType::ROUND_LENGTH`) and every `m_worldTime` reader on sprites, so the
   combat clock knows what to rebase on handback.
4. **Trigger parity** (in game, plan §2.4): stage one attack, one cast and one kill with `C:Eval`,
   in real time and under the director, and compare `LastAttackerOf`, `AttackedBy`, `HitBy`, `Die`
   and the kill variables. Needs a variable dump probe (`PSTF_Global(name)`).
5. **Takeover probe**: `PSTF_Own(id)` / `PSTF_Release(id)` gating `ProcessAI`/`AIUpdateWalk` for one
   creature. Assert it stops (no position change across N ticks) while a townsperson keeps walking.
6. **Pipe + `tools\pstf.py`** for live queries during a session (scripted runs already work through `launch.ps1`).

---

## 6. Open questions and how to answer each

| Question | How to find out |
|---|---|
| Which vtable slots hold `ProcessAI` / `AIUpdate` on Windows? | `re.py asm` on `CGameArea::AIUpdate --win`, look for `call qword ptr [rax+N]` on sprites; cross-check with `vtscan.py` output |
| Windows offset of the area battle counter (Linux +0xFC4) | `re.py code CGameArea::AIUpdate --win --lines ...` near `PlaySong(..,256,4,1)` |
| Sprite action queue / current action offsets | `re.py code CGameAIBase::SetCurrAction --win`, `ClearActions`, `InsertAction` (vtable +280 on Linux, per `CLUAConsole::Eval`) |
| Does the console need Ctrl? | try in game with Cheats=1; or `re.py code CScreenWorld::OnKeyDown --lines 3180-3300` |
| How does `C:Eval` pick the creature (`a3` slot vs selection)? | `re.py code CLUAConsole::Eval --lines 60-140` |
| Weapon-speed delay inside the director turn | `re.py code CGameSprite::Swing --lines 370-410`; observe a 2-APR swing in game |
| Exact real-time rate of AI ticks vs "Maximum Frame Rate" | `PSTF_WorldTime()` samples at 30 and 40 fps |

---

## 7. Next implementation steps
1. Confirm `ProcessAI` and `AIUpdateWalk` hook points (section 6), add them to the manifest, and add a
   `tbc` module with `[tbc] enabled=0`. Install no hooks when it is off.
2. Ownership set (actor ids, never pointers) -> gate both functions for owned ids only. Probes:
   `PSTF_Own/Release`.
3. Combat start: area battle counter or the first hostile `Attack` on a party member -> `Director::Start`.
4. Drive turns by issuing the engine's own actions (`InsertAction`, as `C:Eval` does) and completing
   them on action-done events. Feed `MoveFinished`/`SwingResolved`/`ActionResolved`.
5. Combat clock + handback rebase (census from 5.2.3).
6. HUD: Lua `.menu` reading `PSTF_*` snapshots (turn order, budgets), End Turn button.

---

## 8. Implemented: turn-based combat in the game (module `tbc`, `[tbc] enabled=1`)

### 8.1 Model
- **Start**: a hostile (EA >= 200) within `start_radius` (450) of a living party member, measured
  with the engine's own isometric ellipse (`dx^2 + 16*dy^2/9 <= r^2`, from `CInfGame::CanRestParty`).
  Party members, allies (EA <= 30) and hostiles within `join_radius` (650) of the party join.
  Initiative is rolled once per fight (d10, lower first, party wins ties).
- **Hold**: only the creature whose turn it is runs `CGameSprite::ProcessAI` (scripts + actions) and
  `AIUpdateWalk`. For every other combatant the hooks return at once. Animation, effects and incoming
  triggers keep running, and creatures outside the fight are untouched.
  - Hooks: vtable slot 35 of `CGameSprite` (win 140649440 -> our function) and the two
    `call AIUpdateWalk` sites in `CGameSprite::AIUpdate` (1403B6211, 1403B677F).
- **A turn** is one engine round of the creature's own activity (`turn_clock.h`): `ROUND_LENGTH`
  (51) ticks of *busy* time, meaning it has a current or queued action.
  - The engine does the rules and the timing: attack rounds with native APR and weapon speed,
    casting, walking speed. So movement plus attacks share one round, as in AD&D.
  - Party turns wait for orders (thinking costs nothing) and end on the budget or the **End** key
    (`end_turn_key`).
  - AI turns end when the creature goes idle (after acting, or after 2 s without picking anything),
    or at a hard cap.
- **Turn end**: `CGameSprite::ClearAI(0)` + `DropPath`, so no action, path or queue leaks into other
  turns. Triggers raised while it waits (being hit) arrive afterwards and are read on its next turn.
- **Join/leave** every frame: newcomers near the party join (they wait for the next round if their
  slot passed); the dead, those who leave the area and hostiles beyond `leave_radius` (1100) leave.
  The fight ends when one side is empty, on an area change, or when the world screen goes away.
- **Feedback**: `Infinity_DisplayString` messages ("Combat!", "Round N: X's turn", "Combat over")
  and `tbc:` log lines with HP after every turn.
- **Party AI** (`auto_party=1` or env `PSTF_TBC_AUTOPARTY=2`): the party plans its own turns, see [PARTY_AI.md](PARTY_AI.md).
  Orders go to one certain creature: `engine::OrderAt` queues an action and then writes the target's instance into the object of the
  queued `CAIAction` (+0x20), as a click does.
- **Test AI** (env `PSTF_TBC_AUTOPARTY=1`): party turns queue
  `Attack(NearestEnemyOf(Myself))` through `C:Eval(text, slot)` and end when idle. Note that
  `NearestEnemyOf` only finds enemies the creature can see.

### 8.2 Verified in game (2026-11-21)
`tools\launch.ps1 -Lua tests\ingame\tbc_fight.lua -Env @{PSTF_TBC_AUTOPARTY='1'} -Until 'tbc: fight 1 over' -Close`
-> exit 0. The log shows:
1. fight 1 starts, 3 combatants, order "party member 1, enemy 50005, party member 2";
2. each turn ends on its 51-tick budget, or on idle for the party member with no target in sight;
3. "enemy 50005 leaves the fight (dead, hp 0)" in round 2, then "Combat over".

Screenshots (`PSTF_SHOT_DIR`) showed the active creature walking while the others stood still.
An earlier run without staging started when the hostile walked up on its own, and ran 12+ rounds.

### 8.3 Known gaps (next work)
- Effects and timers run on world time. In a fight with N combatants a round takes about N x 51
  ticks of world time, so durations elapse up to N times faster per round. The combat clock and
  handback rebase (section 5.2.3 census) are not done.
- No opportunity attacks or reaction prompts yet (`Director::Reaction` exists, not wired).
- ~~No on-screen turn order bar or movement preview~~: done in section 9. No hit-chance preview yet.
- Dialogue/cutscenes during a fight are not special-cased. Dialogue pauses world time, so turns
  simply wait, but this is untested.
- Initiative ignores Dexterity (bonus 0) until the DEX stat offset is confirmed on Windows.
- The active party member is not auto-selected; click its portrait.
- Neutral creatures that turn hostile join only once they are within `join_radius`.

---

## 9. Implemented: BG3 action economy + HUD (`[tbc] move_feet=31`, `hud=1`)

### 9.1 Economy (`src/modules/tbc/economy.h`, replaces the 51-busy-tick turn for both sides)
| Budget | Rule | Engine fact |
|---|---|---|
| Movement 31 ft | feet = sqrt((dx/16)^2 + (dy/12)^2) of the per-frame position delta; 0 left -> skip `AIUpdateWalk`, cancel a path that wants more | cell 16x12 px (`GRID_SQUARE_SIZEX/Y` .rdata 14062E588) |
| One action | a non-move action (ACTION.IDS, move set in `IsMoveAction`) running with no walk path | current action u16 sprite +0x3F0, path +0x4470 |
| Attack | one round of ticks from the first non-walking tick, then `ClearAI` | `ROUND_LENGTH` 51 |
| Cast / item | ends when the engine finishes the action | action id back to 0 |
| End | party: action used + 0 ft, or End Turn (key / HUD button / `PSTF_EndTurn`); AI: also idle or cap | |

### 9.2 HUD (`src/modules/tbc/hud.cpp`, `src/engine/menu.cpp`)
- Menus are added in memory to the UI.MENU text (`uiLoadMenu` win 140459E00 copies it with
  `call 1404842C0` at 140459EC3; we return UI.MENU + our text and keep a reference alive).
- Each fight frame the module runs `pstfTbc = {...}` (BuildHudLua) + `pstfTbcLayout()`, which places
  every element with `Infinity_SetArea`. The menu is pushed on fight start and popped on fight end.
- Card picture: animation type (sprite +0x3950, vtable 1406470B0 = PST character) +0x1D0C bestiary
  index -> Lua `bestiary[k].index` -> `imageKnown` (or the `global`/`iglobal` variant, as
  `getBestiaryImage`). Name: strref sprite +0x558 via `Infinity_FetchString`. Max HP: derived stats +4.
- Movement line: path cells from index +0x44F0 to count +0x4478, decoded as `AIUpdateWalk`;
  world -> UI = (p - view + viewport rect) / zoom, as `CGameAreaNotes::UpdateButtonPositions`.

### 9.3 Hover preview, line, turn control (done)
- Line: `CVidMode::DrawLine2d` (win 14049D870) after `CGameArea::Render` inside `RenderZoomed` (zoom-scaled);
  args (vid, x1, y1, x2, y2, CRect* clip = area+0x650, uint 0xBBGGRR (alpha >= 0xAA), half_width, start_trim,
  end_trim, dash (-1 solid), gap, textured); draw space = world - (area+0x698 view - rect left/top).
- Preview: A* (`path_preview.h`) on `CSearchBitmap::GetCost` (area+0xA38; terrain = sprite vtbl+0x148();
  personal space as `SetTarget`), cursor = area+0x25C - rect + view. Not `CPathSearch`: the search thread
  uses snapshots; ours reads the live bitmap on the game thread (read-only).
- Selection lock: sprite +0x3914 selected flag; `UnselectAll`/`SelectCharacter(id,0)`/`SelectToolbar`.
- Party AI off during fights: Lua `game:GetPartyAI()` / `game:ToggleAI()`; party turn start = `ClearAI`.

### 9.4 Open
- Camera follow on turn start (`CInfinity::SetViewPosition`, win 140309630, unconfirmed).

---

## 10. Implemented: round clock, spells in turns, AI orchestration, BG3 HUD (2026-11-21, later)

### 10.1 Effect time in rounds (`engine/combat.cpp`, `round_rules.h`)
| Engine fact | Evidence | Use |
|---|---|---|
| `ProcessEffectList` runs per tick from `ProcessAI` | lin 4FA830 L686/845/972 | held creatures: `HeldEffectsTick` (+0x3A0 tick counter, then the call) |
| Persistent effects only while the timer runs | win 140425C36 `cmp byte [game+7824h],0` | call stub: also "skip" for combatants |
| `HandlePersistantEffects(int ticks)` catch-up | lin 4A46D0 (CompressTime), win 140413BF0 | 75 ticks at the owner's turn start |
| Timed/delayed effects compare world time | ResolveEffect lin 1DFD20: +0x24 type, +0x28 tick | shifted by every frame's dt; -75 at turn start |
| Natural regeneration | ProcessEffectList win 140423487: (now - [+0x4B6C]) / HPCONBON rate; TNO column REGENERATION_RATE_NAMELESS (ticks; CON 20 = 75) | stamp shifted like effects |
| Effects re-evaluated at once | +0x48BC = 1 (AIUpdate 1403B43D1) | after the step |
Rule: a delayed effect seen with `left` ticks: `OnsetResolvesNow(left)` (not on a 75-tick step and < 112)
runs on world time inside the caster's turn; otherwise round-clocked. After a step, 1..3 ticks left
become 4 (no expiry during someone else's turn).

### 10.2 Spells and projectiles
- Projectiles are objects of type 0 with the caster at +0x68 (DeliverEffects win 140282F3F); AIUpdate is
  vtable slot 3 for every class. `WatchProjectiles` hooks each class met (slot 1 must be
  `CGameObject::GetObjectType` 140173050); a projectile of a waiting combatant does not move.
- Turn waits (cap 120 ticks) while the caster has projectiles, while resolving onsets are pending, and
  25 ticks after its action ends (the projectile appears up to a second after the cast animation).
- PST:EE `ForceSpell` fails silently below the SPL header's minimum caster level (Ax 5, Cloudkill and
  Cone of Cold 9); `ReallyForceSpellLevel` casts at a given level. Cloudkill/Ax/CoC hit only enemies of
  the caster (PST hardcoded projectiles).

### 10.3 AI orchestration
- Free actions (`IsIdleAction`): 0, 17, 30, 33, 36, 61, 63, 83, 84, 86, 130, 151, 262, 269, 292, 311, 342, 346, 368.
- Nudge after 18 ticks (a script pass comes every 16) with nothing chosen: `ClearAI`, `EvalAs(id, "Attack(PlayerN)")` (party slot 0 holds
  the creature for that synchronous `C:Eval`), SetInterrupt(FALSE) set directly (sprite +0x560 bit 31,
  ExecuteAction case 86 win 14040CDA9; ProcessAI clears it when the queue is empty). Gives up after 20
  idle ticks.

### 10.4 HUD
- Hotbar: `const.ACTIONBAR_STATE_{WEAPONS,SPELLS,ITEMS,SPECIAL_ABILITES}` (115/116/117/...), slot =
  CInfGame+0x79C0 + 0x2A0 i, icon +0x128, disabled +0x29C; click = SetState + OnLButtonPressed(slot).
- Hit chance: the engine's own Hit, run dry (§3.6); with `[tbc] hover_engine_hits=0` THAC0 - AC (derived stats +0x10 /
  +0x06, Hit win 140414888), 5..95 %.
- Dice: attack = FeedBack(this, 4, total, hit, roll) at 140415759; target from the three Swing -> Hit calls;
  saves = CheckSave inline hook (flags effect +0x40, bonus +0x44; rolls in the per-type bytes).

## 11. Lingering spells, item follow-ups, waits, sight (2026-11-21, evening)

### 11.1 Lingering spells pulse once per caster round
- PST:EE has no PRO files: Swarm Curse is `CPsSpellSwarmCurse` (AIUpdate lin 2F8E30, win 1402783F0), clouds,
  Pacify and Tasha's are `CProjectileArea` (AIUpdate lin 308680, win 140262180). Both fly until "arrived"
  (+0x3E8 on Windows, both AIUpdates test it first), then count down one tick per AIUpdate. Swarm Curse
  damages when its duration counter (+0x3E6) is a multiple of 75 (`-13981 * v <= 0x369`).
- Before: they ran in world time during the whole caster turn (the user's log: three swarm hits 75 ticks
  apart in Dak'kon's long turn). Now `PulseBudget` (`round_rules.h`): 75 ticks from landing, then 75
  ticks from each of the caster's turn starts (75 from landing too: any 75 ticks hold exactly one swarm
  pulse; 120 gave two in the cast round); the AIUpdate gate (`SetProjectileGate`) skips it once spent.
  Verified: one pulse per thug per round, in Dak'kon's turns (`tbc_hive.lua`).
- A turn never ends before its spell has finished for the round (`TurnWaitsForSpell`, economy.h): still casting,
  a projectile about to appear (25 ticks) or flying (Adder's Kiss circles 60 ticks before it flies), a landed
  cloud with this round's pulse left, an onset that resolves now. One safety cap, 4 rounds after the end was asked
  (log `WARNING spell hold cap`; spell_suite.ps1 fails on it). Before: lingering spells and onsets were cut at 120.

- Adder's Kiss was deferred a round (the user's report): its op374 casting feature sits 3 ticks out (type
  7), and the onset rule's "within 3 ticks of a 75-tick step" read that as step 0. Now <= 3 ticks = now.

### 11.2 Presentation onsets play on world time
- Aid (SPPR201, from the Whispering Flask's op146) has its sparkle as op369 with a 5 s delay and its
  sound as op174 15 s later. On a 75-tick step the onset rule round-clocked them (shown a round late).
  `OnsetKind(left, opcode)`: glow/colour/sound/BAM opcodes (9, 50-52, 61, 140, 141, 174, 215, 369-373) are
  presentation: world time, nobody waits for them.

### 11.3 Items and their follow-up casts
- `CGameSprite::UseItem` (lin 4D5180, win 140436690) / `UseItemPoint` (lin 4D6CB0, win 140437B90) run each
  tick the action is current; a quick item can start and end between two frames, so a 5-byte inline hook
  notes the user and the economy takes the action (UseItem = 34).
- op146 makes the user `ForceSpell` (113) the item's spell: the economy saw a second action and stopped it
  (no Aid, no sparkle). `IsForcedCast` (113, 114, 181, 337) within 30 ticks of the action is the same action.
  Not after an AI's attack: that `ForceSpell` is its script's next action (Encounters' casters: AttackReevaluate, then
  ForceSpell when their timer runs out) and waits for its next turn. An attack that never swung gives its action to it.
- A `ForceSpell` never showed up in `CurrentSpell` (in-game log, Tiefling Hexer), so `cast_live` misses it. Its cast is
  known from the feedback count against the turn's start (`start_casts`); before that the action was refunded as "spent"
  and the caster attacked as well.

### 11.4 Waits, walking in place, cursor mode, sight
- Waits (63, 83, 85, 130, 200, 368, 410, 411) on AI turns: no action yet (also after walking or fleeing:
  RunAwayFromNoLeaveArea 355, ReturnToSavedPlace 449 are moves) = attack order; else the turn ends.
- Walking in place: `CGameSprite::DropPath` keeps the walk sequence; `CMessageDropPath::Run` (lin 293C30,
  win 1402355D0) also sets SEQ_READY (7) when the sequence (+0x4428) is SEQ_WALK (10). `engine::DropPath`
  now does the same through `SetSequence` (lin 50A270, win 1403E8800).
- Cursor mode: `CInfGame::SetState` (win 1402F3240) stores it at CInfGame+0x78B0; non-zero = aiming a spell,
  ability or item: no hover path line then.
- Sight: `CGameSprite::Render` draws a sprite only if the vis-map tile under it (area+0xB88: tiles, +8
  width; 32 px tiles) has EXPLORED 0x8000 and a VISIBILITY_MASK 0x7FFF bit (one per character slot 0-14).
  In a fight the tiles within 96 px of each non-party combatant get bit 14 (no party member's) + explored;
  last frame's marks lose bit 14 again; all cleared at the fight's end.

### 11.5 Saves
- The dice panel is off (`dice_panel=0`). The save sound plays in the frame `CheckSave` ran: CheckSave
  itself posts the "Save vs. ...: N" line (`CMessageHandler::AddMessage`, lin 1FBED0 lines 130-180), so
  the sound and the line come together.
- The line is posted only for a save MADE (CheckSave's return-0 paths, lin 1FBED0 L440-491); a failure says nothing.
  Both lines (bit 1: name + "Save vs. X : N"; bit 8: overhead strref) are chosen from one read of the feedback
  options, CInfGame +0xB918, at win 1401ECB3A; "Spell resisted" reads them separately (1401EC5CD). With
  `save_banner=1` that read becomes `xor eax, eax` and our banner shows every save; its sound waits for the verdict.

## Floating text (combat text)

- Every rising text is a `CFloatMessage` (0x80 bytes) added by `CGameArea::AddToFloaterList(area, msg, replace, to_log)`
  (lin 1BC4F0, win 14018FED0). Fields: text CString +0x28 (heap data, not 8-aligned), owner id +0x3C, colour +0x40
  (0xBBGGRR), float type +0x54. Seen: type 2/3 "Damage: N" (CGameEffectDamage::ApplyEffect, PC / other), type 0
  "Heal: N" (CGameEffectHeal), type 0 feedback lines with the name cut off (" Casts Magic Missile : Morte", "Level Up ",
  " has gained N ... experience points.", caller win 140357083), type 5 a creature's own words (CGameAIBase::FloatMessage,
  caller 14017F7B5), type 1 with owner -1 (XP gained, at a point). The "Damage:" line carries no type: the damage effect's
  param2 high word does (DisplayDamageAmount lin 1FD5D0).
- Dropping one: its destructor (win 140161CB0) and sized delete (1404E8140, 0x80), as the function's own merge path does.

