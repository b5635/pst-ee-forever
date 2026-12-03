# EEex-Torment follow-up plan

What we take from the EEex Torment port (`resources/EEex-Torment-main`, EEex v1.3.1 for PST:EE 3.2.2.0 x64) and how
we fix our side. The facts behind each step, with their evidence, are in `docs/EEEX_FINDINGS.md`.

Ground rules for every step:
- The port targets our exact `Torment.exe` (8028040 bytes, same addresses). Its addresses and layouts apply
  directly, but they are evidence, not proof: confirm each fact with `tools/re.py` on both binaries before code
  depends on it, and cite the Linux function + Windows EA as usual.
- License: the copy on disk has no license file and much of it derives from upstream EEex, which has none.
  Read it, cite it, copy no code from it (CLAUDE.md, ARCHITECTURE.md §6). The audit scripts in
  `build/eeex_review/` were written in this repository and are ours.
- Each step lists its test (cheapest layer first), its log lines/probes, and what "done" means. New player-facing
  behaviour gets an ini toggle; with every toggle off the game stays vanilla.

## How to work through this plan

1. Read `CLAUDE.md` (working rules, probes, test commands), then `docs/EEEX_FINDINGS.md`, then the phase you take.
2. Follow the order below. One phase (or one numbered step of phase 3/4) per commit, on `main`, no branches.
3. Before each step, re-check the evidence it cites with `python -P tools/re.py code|asm|grep ...`; the line numbers
   (`L318`) are pseudocode lines from `re.py code NAME`. If a fact does not hold, stop that step and write down why
   here.
4. After each change: `tools\check.ps1` (build, unit tests, static hook check) and the step's in-game test through
   `tools\launch.ps1` (close a running game only after checking `Get-Process Torment`: the owner may be playing).
5. When a step is done: tick it in the status table, add new probes/tests to CLAUDE.md "Saving tokens", add a
   CHANGELOG line for anything players see, and note new engine facts in TBC_RESEARCH.md §3.6.
6. Stop and ask the owner before: anything in phase 6, downloading the EEex release zip (3.5), touching the main game
   install for coexistence tests, or changing default ini values.

Input that lives outside git: `resources/EEex-Torment-main/` (clone of https://github.com/sad0/EEex-Torment).

## Status

| Phase | What | Priority | Size | Status |
|---|---|---|---|---|
| 0 | Audit tooling in `tools/`, guards in `tests/tools` | high | S | done 2026-12-02 |
| 1 | Save banner: death and polymorph rolls swapped | high (visible bug) | S | done 2026-12-02 |
| 2 | Hover "NN% to hit" from the engine's own numbers | high | M | open |
| 3 | Coexistence with EEex (detection, call-through, tested matrix) | high | M | 3.1-3.4 done 2026-12-02; 3.5/3.6 wait for the EEex release zip (owner) |
| 4 | Engine facts applied (renderable flag, cinematic camera, RestParty, hotbar slot 11, ...) | medium | M | done 2026-12-02 |
| 5 | Name map repair from EEex's verified labels | medium | M (mostly machine time) | open |
| 6 | Vanilla fixes EEex ships (owner decision each) | low | S each | decide |
| 7 | Smooth mode: the camera paths EEex's Uncap FPS had to rewrite | medium | M | open |
| 8 | Docs kept current (CLAUDE.md, TBC_RESEARCH.md, CHANGELOG) | with every phase | S | started |

Order: 1, 0, 3.1-3.4, 4.5, 2, 4, 5, 7, 3.5, 6. Phase 1 is a shipped bug; phase 0 makes the rest checkable;
the coexistence warning (3.4) is cheap and protects players now.

---

## Phase 0: audit tooling and guards

Today the audit lives in `build/eeex_review/` (not in git): `layout.py` (struct layouts from EEex's header),
`offcmp.py` (our `kOff*` constants against those layouts), `cmpnames.py` (EEex names against `names_win.tsv`),
`compat.py` (EEex pattern windows and write sites against our checked bytes).

0.1 `tools/eeex_audit.py` (one script, subcommands; SPDX header; `python -I`):
- `layout STRUCT[,STRUCT]` -> offset, field path, size. Pads (`_ptpad_<hex>`) are the self-check: every pad must
  sit at the offset its name says (0 mismatches today after the MSVC rules: vfptr first when the bases have
  none, CResRef align 1, `std::vector` 24, `std::deque`/`std::queue` 40, template `*` is not a pointer).
- `offsets` -> every `kOff*` in `src/engine` with the EEex field at that offset (prefix -> struct table in the
  script: Sprite CGameSprite, Area CGameArea, Inf CInfinity, Game CInfGame, Stat CDerivedStats, Eff CGameEffect,
  Trig CGameTrigger, Chitin CBaldurChitin, Door CGameDoor, Container CGameContainer, World CScreenWorld,
  Obj CGameObject, Proj CProjectile, Anim CGameAnimationType, Cell CVidCell, Bar CInfButtonArray,
  Reply/Entry/Dlg the dialogue classes, Vid CVidMode).
- `addrs` -> every `kRva*`/`kVa*` that EEex also labels, with both names; flags a different address for the same
  name and the same address under contradicting names.
- `names [--labels|--all]` -> disagreements between EEex names and ours (`--labels` = the 345 function labels
  EEex resolved by pattern and uses at run time; `--all` = its `function_names.db`, low trust, see findings).
- `compat [--patches FILE]` -> overlaps of our checked/written bytes with EEex pattern windows and write sites
  (FILE = the dump from step 3.2; without it, the symbol manifest windows).
- The EEex folder: env `PSTF_EEEX`, default `resources/EEex-Torment-main`. Missing folder = exit 3 with one line.

0.2 `tests/tools/test_eeex_audit.py` (skips when the folder is missing, like the game-path tests):
- pad self-check is 0; sizes CGameSprite 0x52C8, CGameEffect 0x160, CAIAction 0x80, uiMenu 0x98, CInfGame 0xD140,
  CBaldurChitin 0x1910 (the EEex asserts and its PLAN.md);
- each `kOff*` maps to the accepted field in `tools/eeex_offsets.tsv` (our constant, EEex field path; written once
  from today's `build/eeex_review/offset_audit.txt`, reviewed by hand). A new offset with no row fails the test
  until someone adds the row: the offset gets a second, independent check;
- the 51 shared addresses agree (`addrs`).

0.3 CLAUDE.md: the EEex reference line points at `build/eeex_review/` today; switch it to `tools/eeex_audit.py`
and add the subcommands and the test to "Saving tokens".

Done: `python -m pytest tests/tools -q` passes with and without the EEex folder; `build/eeex_review/` deleted.

---

## Phase 1: save banner rolls (bug)

`HookCheckSave` (`src/engine/combat.cpp`) names CheckSave's roll arguments `(poly, wand, death, breath, spell,
resist)`. The engine's order is `(death, wands, poly, breath, spell, resist)`: lin 1FBED0 L318 save bit 0x04 tests
`a3` against `m_nSaveVSDeath` (+0x14), L341 bit 0x08 `a4` (+0x16 wands), L361 bit 0x10 `a5` (+0x18 poly), then
bit 0x02 `a6` breath, bit 0x01 `a7` spell, `a8` magic resistance. So:
- a death save that is made shows "(Polymorph)" (its 0x80 mark lands on the pointer we call `poly`);
- a death save that fails shows the polymorph roll's number;
- polymorph saves the other way round. Spell, breath and wand saves are right. Trip/Knockdown saves vs death, so
  every knock-down banner is affected; `save_banner.lua` tests only spell saves.

1.1 Fix: rename the hook's parameters to the engine order and rebuild `by_bit` from one constexpr table
`kSaveRollArg[5]` (bit -> argument index: spell 4, breath 3, death 0, wands 1, poly 2) in a small header
(`src/engine/save_rolls.h`, pure, comment cites the L-numbers above). Same fix for the `before[]` snapshot.

1.2 Unit (`tests/unit/test_save_banner.cpp`): the table, plus `SaveBannerText` for a death and a polymorph save fed
through the same bit -> argument path a fake CheckSave call would take.

1.3 Probe `PSTF_SaveRolls(id)` -> the nine roll bytes at sprite +0x49A0 (death, wands, poly, breath, spell,
magic resistance, probability, wild mage level, wild surge; CGameSprite::ProcessEffectList re-rolls them every pass).
Probe `PSTF_SaveTest(target, save_bits)`: applies a harmless timed effect (op 0, 0 AC, 1 s) with that save type
through `engine::ApplyEffect`, the path trips use.

1.4 In game: extend `tests/ingame/save_banner.lua` with a death and a polymorph case on two party members
(`ChangeStat(Myself,SAVEVSDEATH,1,SET)` always saves, 30 never; same for SAVEVSPOLY). Assert banner text
"(Death)"/"(Polymorph)" and that N equals the d20 the engine used plus the effect's save bonus. Read the roll
inside the hook, not from `PSTF_SaveRolls` afterwards (the next effect pass re-rolls).

1.5 Log: the `tbc: X saves ...` line gets the save name and the argument it read
(`save vs death: roll 14 (arg 3) + 0 = 14, saved`). CHANGELOG entry under the next version.

Done: unit + in-game pass; `tbc_moves2.lua` (knock-down) banners say "(Death)".

---

## Phase 2: hover chance to hit

`hover.h HitChancePercent` uses the attacker's THAC0 stat minus the target's AC stat. `CGameSprite::Hit`
(lin 4C29F0, win 1404147B0) adds far more. Read so far (L125-L273, L560-L640):
- threshold = THAC0 - AC (attacker stats +0x10 minus target stats +0x06), +3 when the attacker's animation is
  0x7703/0xF04E/0xF04F, the target is a PC and the party has `NTOKEN` (L171-L176), +4 when an undead non-PC attacks
  a PC while global `Dead_Truce` == 1 (L178-L190);
- roll = d20 (`CUtil::UtilRandInt(ATTACK_DICE, 0, THAC0 - AC) + 1`, L154), + luck (stats word 33 = +0x42), clamped
  to 1..20 (L161-L167);
- + "SpecialAC": the target's AC modifier for the weapon ability's damage type (ability +0x1C type 1..8, target
  stats +0x08..+0x0E, the better of two for the mixed types, L200-L266);
- + "HitMod" (attacker stats word 256 = +0x200, L272);
- a loop from L275 (to be read: weapon/ability bonus, proficiency, strength, hands, invisibility, backstab, hated
  race, Fist of Iron per EEex);
- total halved when sprite byte +0x48B0 is set (L613); hit = total >= threshold (L565); then the critical paths.
- `FeedBack(4, total, hit, roll, ...)` (L638) carries total, verdict and roll, not the threshold.

2.1 RE first: finish the term list (L275-L560) into TBC_RESEARCH.md §3.2 with line numbers and Windows EAs; note
which terms depend on the selected weapon/ability.

2.2 Exact path (preferred): every attack RollEvent already has `roll`, `total`, `success`, `target`, `site`. Keep a
small table in tbc keyed by (attacker, target, weapon slot, ability): the engine's `total - clamp(roll + luck)` and
its threshold when the verdict pins it down (a miss at total T gives threshold > T, a hit gives <= T). The hover
uses it when present. Log `tbc: hover X: N% to hit for Y (engine: bonus B, threshold >= T)`.

2.3 First swing (no engine data yet): a pure `HitChance(threshold, bonus)` in hover.h (natural 1 and 20 rules as Hit
applies them, 5..95 %) fed by an adapter `engine::HitTerms(attacker, target)` that only reads what Hit reads (stats,
the selected ability's type and bonus, `PartyHasItem("NTOKEN")` through the engine function, the `Dead_Truce`
global through the engine's variable lookup). This is presentation; it never decides a hit. Every real swing
compares: combat.log `HITCHK attacker target estimate B engine B'`; a difference is a bug in the term list.

2.4 Tests: unit for `HitChance` and the observation table (miss/hit narrowing). In game `tests/ingame/tbc_hit.lua`
(save 126, `PSTF_TEST_TICK=1; PSTF_TBC_AUTOPARTY=1`): ten swings by two party members with different weapons; every
swing's `HITCHK` must agree; the hover value after the first swing equals the engine-derived one. Toggle check:
`[tbc] hover_engine_hits=0` falls back to today's formula and the test reports the difference.

Done: no `HITCHK` mismatch in `tbc_hit.lua`, `tbc_apr.lua`, `attack_die.lua`; the hover shows the engine's number.

---

## Phase 3: coexistence with EEex

EEex-PSTEE patches the same build at run time through InfinityLoader. Static comparison (findings §5): 24 functions
hold both an EEex hook and one of our sites. Overlaps that matter:
- EEex writes inside bytes we check: `CDerivedStats::GetAtOffset` (EEex `OutOfBoundsJmp` at 0x15F1FE, inside our
  16-byte check at 0x15F1F0; we only call it, but the failed check turns off `PSTF_Stat`, `DerivedStat` and what
  uses them: hover level, spell suite stats); `AdjustViewPosition`, `FitViewPosition`, `SetScrollDest`,
  `SynchronousUpdate`, `CChitin::Update`, `uiDrawMenuStack` (Uncap FPS replaces them: key scroll, smooth lock camera,
  cinematic `keep_ui` lose their sites).
- Our patches inside EEex pattern windows: if we patch first, InfinityLoader cannot resolve the pattern
  (`CGameEffect::CheckSave` and `CGameSprite::FeedBack` prologues are inline-hooked by us and are EEex bound
  functions; the Lua API patterns sit next to bytes we only read).

3.1 Docs: ARCHITECTURE.md §7 corrected (done in the docs pass).

3.2 Exact list: `tests/ingame/patches_dump.lua` writes `PSTF_Patches()` (every write our DLL made: address, length)
with every toggle on to `logs/patches.tsv`; `tools/eeex_audit.py compat --patches` intersects it with EEex's
pattern windows (pattern bytes found in the exe; label = window start + first `ADD`) and its write sites (JITAt 14
bytes, other hooks by kind). Output kept in `docs/EEEX_FINDINGS.md` §5.

Done 2026-12-02: `--patches` takes the game log of a `patches_dump.lua` run. 8 of our 658 writes lie in EEex pattern
windows (GetFacings, GetOffsets, CheckSave, GetCharacterPortraitNum (party site), AdjustViewPosition, SetZoom, FeedBack,
CVidTile::RenderTexture); EEex writes over two of them (AdjustViewPosition, RenderTexture).

3.3 Call targets vs patch sites: the manifest checks the first bytes of functions we only call (Lua API, GetAtOffset,
DecodeEffect, SetZoom, ...). For those, accept a function that starts with a jump another mod wrote (`E9 rel32`,
`FF 25`, `48 B8 .. FF E0`) and call through it; log once `sym: X starts with a jump to <module>+RVA (another mod's
hook); calling through it`. Patch sites keep the exact check. Needs a `kind` field in `PSTF_SYM` (call/patch) and a
unit test in `test_logic.cpp` for the jump recognizer.

3.4 Detection: `install_check` gets `OtherLoaders(dir)` (InfinityLoader.exe, InfinityLoader.db, EEex.dll,
`EEex_scripts\`) and a warning: "EEex is installed here. Started through InfinityLoader, it and PST Forever patch
the same engine code; see the readme for what works together." Unit test in `test_install_check.cpp`. At run time,
log the loaded modules that are not the game's (`GetModuleFileName` walk once at init) so a crash report shows them.

3.5 Real test, in a separate copy of the game folder (never the main install; `C:\GOG Games\...` stays as is):
needs the EEex-PSTEE release zip (ask the owner to download it; the source folder has no binaries). Runs: EEex
minimal / full (Uncap FPS on) x our default ini / all toggles off, started with `InfinityLoader.exe`. Record: does our
entry patch run (`version_proxy.cpp PatchEntry` checks the entry bytes; InfinityLoader may change them first), our
log `bytes differ` lines, EEex's `EEex_PSTEE.log` "Could not find" lines, crashes (dumps through `tools\dbg.ps1`).

3.6 Outcome: a support table in `docs/RELEASE_INSTALL.md` (works / works with these modules off / not supported),
and the warning text adjusted to it.

Done: the matrix is measured and published; no combination crashes silently; the warning names what to turn off.

---

## Phase 4: engine facts applied

4.1 Renderable flag, sprite +0x3910 (PST only). `CMessageSetRenderable::Run` (lin 292C20, win 140238B10) writes it;
`CGameSprite::Render` (win 1403DD820 L194) returns early in PST mode when it is 0; `CFloatMessage::Render` checks it; `CGameArea::GetNearest`, `GetAllInRange`, `GetAllInPoly(Back)`, `GetAllTypeInArea`,
`GetNearestDialogItemHost`, `GetNearestTransitionPoint`, `CInfGame::GetCharacterCriteria`, `CGameSprite::Spell`,
`GroupAttack` test it; the cinematic spells (Abyssal Fury, Celestial Host, Conflagration, Death Bolt) read and
write it.
- `kOffSpriteRenderable = 0x3910` in symbols.h with that evidence; `engine::SpriteRenderable(id)`; rename the fourth
  value of `ActiveFlags` in the log.
- Our per-creature drawing skips a creature the engine does not draw: statusfx particles, combat text anchors,
  ground fx, gore drips, lighting creature lights, key/contact/point shadows, sprite AO, the hover card pick.
- tbc: a combatant with the flag 0 is hidden, not gone (no "vanished" line); its turn waits like a cinematic wait (the
  projectile hold does that already). Done; also: a hidden hostile starts and joins no fight, as the engine's own target
  searches skip it. Test `tests/ingame/renderable.lua`.
- Test: extend `tests/ingame/cinematic.lua` (Celestial Host on a crowd): while the flag is 0, our overlay draw
  counters for that creature stay flat (probe `PSTF_Renderable(id)` + per-feature draw counts).

4.2 Cinematic camera, CInfinity +0x45C (`SetScrollDest` win 140309478 `cmp [rcx+45Ch], 0`: no clamping while a spell
cinematic drives the camera). `CameraStep` (tbc follow), the quick pan, and `key_scroll` yield while it is set.
Test in `cinematic.lua`: `PSTF_CameraSteps()` does not grow while the flag is set.

4.3 Per-sprite stagger: `CGameSprite::AIUpdate` runs some work only when `(worldTime & 7) == (id & 7)` (L403) and
some every 16 ticks (L1006); the mask byte is 7 at 0x14062C8AB (EEex: BG uses 1; CheckIfVisible keeps a sprite seen
for (mask + 1) * 4 = 32 ticks). Docs only, unless a tbc wait is found that assumes every-tick work.

4.4 ProcessEffectList re-rolls the nine roll bytes at +0x49A0 on every pass (also AIUpdate, QuickLoad). Effects of
one spell applied in one pass share rolls; across passes they do not. Docs + `PSTF_SaveRolls` (1.3); check that the
save banner merge (`kSaveMergeMs`) never merges two different rolls into one number.

4.5 `RestParty()` hang: `CGameAIBase::ExecuteAction` case 0xE6 (lin 197460 L1536) passes `HpBonus +
(ENGINE_MODE != 3)` to `CInfGame::RestParty`, so a scripted `RestParty()` heals 0 per pass in PST and the heal loop
in `RestPartyPrivate` never ends while someone stays hurt (EEex AUDIT, "heal party on rest" on). `RestParty()` and
`RestPartyEx(Gold,HpBonus,DisableMovie)` are both action 230. Fix our tool: `tests/ingame/make_spell_save.lua` uses
`RestPartyEx(0,10,FALSE)`, as the game's own inn dialogues do. Re-run `tools\make_spell_save.ps1 -Keep` once to see
it still rests and memorises. Grep `tests/` and `tools/` for any other bare `RestParty()`.

4.6 Hotbar right-click on the 12th entry: `CInfButtonArray::OnRButtonPressed` (lin 35F620 L165/L213) sends button type
56 (slot 11 of a list) to the list branch with index `type + start - 34`, so start + 22 instead of start + 11: no
description for the 12th entry of a 12-entry list (longer lists put a page arrow in slot 11). Our hotbar
(`hud.cpp pstfBarRClick`) passes right-clicks straight through.
- First confirm in game: extend `tests/ingame/tbc_bar2.lua` with a 12-entry spell list; right-click slot 11 must push
  SPELL_DESCRIPTION (fails today if the quirk holds).
- Fix: for that slot, open the description through the engine's own path for that entry (probe
  `PSTF_BarDescribe(state, index)` that sets `currentSpell`/the item the way OnRButtonPressed does for slots 0..10),
  else unchanged.

4.7 Docs for test writers: runtime-parsed script strings (`C:Eval`, `PSTF_EvalAs`) lose spaces and most punctuation
(EEex AUDIT; compiled BCS keep them): pass names without spaces, compare strings loosely.

4.8 Engine adapter rules (ARCHITECTURE.md §2 rules): `CAIAction` has no out-of-line destructor in Torment (five
inlined CString destructors; never build one and free it through a "destructor" from the name map); a CString passed
by value is destroyed by the callee (build it in raw storage, do not destroy it again).

4.9 Known vanilla crash: a dialogue started with a party member still between areas (`m_pArea` null) crashes
`CScreenWorld::StartDialog` (EEex AUDIT, PT 0x3658A1). party8 tests must not start dialogues while members travel
one by one. Docs only.

Done: 4.1/4.2 tests pass; 4.5/4.6 tests pass; docs carry 4.3/4.4/4.7-4.9.

---

## Phase 5: name map repair

`names_win.tsv` disagrees with 65 of the 345 function labels EEex resolved and uses at run time, and has no name for
60 more (findings §4). Examples where ours is wrong: 1404843C0 `CString::~CString` (ours `_Unwind_Resume`; our own
manifest already treats it as the CString destructor), 1401656B0 `CGameAIBase::EvaluateStatusTrigger` (ours a CRT
function), the Lua API block 1400E3A50..1400EF660, `eventMenu` 1404525F0, `CAIAction` constructors and
`operator=`, `CVariableHash::FindKey`/`AddKey`, `CObList::AddTail`/`Find`, `CSpell` and `CSound` constructors.

5.1 For each label: find the Linux name (`re.py find`; BG `Construct` = constructor, `Destruct` = destructor,
overloads by argument list), confirm both sides with `re.py code` (same strings, constants, callees), add
`win_ea<TAB>linux name` to `resources/re/win/manual_names.tsv`. Skip any that do not confirm and note them.
Do not import from EEex's `function_names.db` wholesale: it has its own errors (140437B90 is `UseItemPoint`, not
`UseItem`: EEex's own projectile notes put `UseItemPoint`'s DecodeProjectile return at 0x437BCC).

5.2 `FROM=match bash tools/re_pipeline.sh` in the background (match, then both full dumps and `re.py build`; Git
Bash from this tool works, the WSL `bash` does not), then `python -m pytest tests/tools -q`.

5.3 Guard: `test_eeex_audit.py` asserts that every confirmed label now matches `names_win.tsv`.

5.4 TBC_RESEARCH.md §3.5 already records that EEex agrees with our hand findings (`lua_createtable` 1400E47D0,
`lua_setfield` 1400E49E0, `lua_type` 1400E3D00, `luaL_loadfilex` 1400E6CA0). Once they are in `manual_names.tsv` and
the map is rebuilt, trim the section to what is still wrong.

Done: the label check is clean; `re.py find` gives the right function for every EEex label.

---

## Phase 6: vanilla fixes EEex ships (owner decision each)

Each changes engine behaviour, so each needs an ini key, default off unless it only prevents a hang or crash.
Verify in our dumps and check that PST data can reach it before deciding.
- `RestParty()` hang (4.5): EEex leaves the heal loop when no progress is possible (PT hook after the PartyHeal call,
  0x2EDD60). Vanilla data never calls bare `RestParty()` (all inn dialogues use `RestPartyEx(0,10,FALSE)`;
  `tools/bcs.py grep RestParty` finds no script), so only mods hit it. Candidate `[fixes] rest_party_hang`, default 1.
- Snare trap cap off by one (`CGameEffectSetSnare::ApplyEffect` PT 0x1E3809 `jle` -> `jl` against TRAPLIMT): check
  whether any PST thief can set snares (ieres/bcs) before spending time.
- Polymorph form-to-form `UnequipAll` (PT 0x1D95B5 `jne`): find which PST spells polymorph into another form.
- Spell/SpellPoint `CheckDirectionJmp` (PT 0x42C462 / 0x42F895): EEex's casting-glow/disruption fix; read upstream's
  reason before considering it.
- StartDialog null area (4.9): a guard that refuses the dialogue and logs it; default 1 (crash only).

---

## Phase 7: smooth mode, camera paths

EEex's Uncap FPS runs the camera per frame and had to rewrite these Torment paths (findings §6): AdjustViewPosition
(speed = scroll speed x (15 - delay) / 15 / (MAXZOOM_OUT + 1 - zoom); no movement while `m_scrollLockId` != -1),
FitViewPosition (PT 0x304C20), middle-mouse drag (window -> screen through CVidMode 0x4A7FE0, short `je` at
0x35BA0A), screen shake (moved into helpers PT 0x3078C0 / 0x307A50; CInfinity +0x424.. and +0x454/+0x458), edge
scroll (`CGameArea::OnMouseMove` 0x19E032, area +0x230), ZoomToMap / ResetZoom ("Disable Area Map Zoom" at
CGameOptions +0x274, inverted), EndDialog ("Zoom Lock"), the transition fade (`drawTop` 0x4521F3), local map
scrolling (`CScreenMap::TimerAsynchronousUpdate` 0x33CB23).

Our smooth mode keeps the tick rate and adds draw-only iterations; ARCHITECTURE.md §6 accepts that edge and key
panning run per draw frame. Steps:
7.1 Measure each path with interpolation on and off: view px/s for edge scroll, middle drag, key scroll, local map;
shake amplitude and duration (Baldur.lua "Critical Hit Screen Shake"); fade length. Probe
`PSTF_ViewTrace(frames)` (view x/y, shake offsets +0x424.., per drawn frame).
7.2 Fix what differs beyond "smoother": scale per-frame camera steps by the draw iteration's tick fraction, the way
`key_scroll` keeps one speed (`[smooth] edge_scroll`, `[smooth] shake`).
7.3 Test `tests/ingame/smooth_pan.lua`: same px/s within 5 % with interpolation on and off; shake ends on the same
world tick.

---

## Phase 8: docs

Done on 2026-12-01: `docs/EEEX_FINDINGS.md` (new), this plan, ARCHITECTURE.md §2 (reference row, engine-call rules)
and §7 (coexistence), TBC_RESEARCH.md §3.5 and a new §3.6, PSTEE_SYMBOL_MAP.md (second source), CLAUDE.md (the EEex
reference, the `FROM=match` resume command, script-string and `RestParty()` notes for tests, the hotbar slot 11
quirk). With every phase: a CHANGELOG entry for player-visible changes, CLAUDE.md lines for new probes and tests,
and the status table above.
