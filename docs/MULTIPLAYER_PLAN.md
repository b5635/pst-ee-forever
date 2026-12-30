# Multiplayer: plan and research

Status: **alpha test**, on `main`, off by default (`[mp] enabled=0`). One player is the Nameless One, the guests play
companions or characters they make. What has run in game is under "Test results"; what is known to be missing is under
"Story audit" and "Not covered yet". All two-window tests ran on one PC.

## The short version

PST:EE is built on the same Infinity Engine EE as Baldur's Gate EE, and its exe still carries the multiplayer engine:
`CScreenMultiPlayer`, `CScreenConnection`, `CBaldurMessage` (the network messages), `CMultiplayerSettings` (who
controls which party slot), `CInfGame::LeaveAreaNameMultiplayer`, the WS2_32 import (our own `engine/party_sites.h`
lists the party-array uses inside them). Beamdog never shipped the screens. Two mods have switched it on:

- **PSTEE-PassCoop** (prwockle, MIT, 1.0.0, 2026-12-21): for **our exact exe** (GOG 3.2.2.0 x64). Host plays the
  Nameless One; up to 3 friends join and take over companions ("passenger co-op"); chat, a Players panel, dialogue
  votes. Five byte fixes. Lightly tested (two windows on one PC).
- **pstcoop** (dean-mccoppin, v0.37, 2026-12-08): for **3.1.4 x86** only. Full co-op: every player has their own
  Nameless One, with ~30 engine fixes and dialogue/script/cutscene changes for a second Nameless One. No licence file:
  read it for what breaks and where, never copy its code or bytes.

The prototype takes PassCoop's route inside Forever: its five fixes become in-memory patches of the `mp` module, its
screens are generated once (`tools/mp/build_mp_menu.ps1`) and appended to UI.MENU in memory, and its edits to PST's
own menus are made in memory too (`src/modules/mp/mp_menu.h`). Nothing on disk changes: no patched exe copy, no
UI.menu in override. Then pstcoop's list of fixes is the map for going from passenger co-op to real co-op.

## What there is

| Piece | Where | State |
|---|---|---|
| `[mp] enabled` (default 0), options-window row | `data/pst_forever.ini`, `src/core/options_catalog.cpp` | done |
| Module: writes the fixes, works with the party of nine (`src/engine/party_net.*`), appends the screens | `src/modules/mp/mp_module.*` | builds with MSVC 2019 |
| Fix bytes (PassCoop patches 1, 3, 4, 5) | `src/modules/mp/mp_patches.h`, manifest `"mp: ..."` in `src/engine/symbols.h` | unit-tested; `pstf_verify` accepts all four on the real exe; the routines' space checked by `tests/tools/test_mp_patches.py` |
| PassCoop's UI.MENU edits, ported to C++ (anchor search, per-edit skip; also after Forever's dialogue-roll rename) | `src/modules/mp/mp_menu.h` | unit-tested (`tests/unit/test_mp.cpp`) |
| Screens generator (runs PassCoop's builder on a stand-in UI) | `tools/mp/build_mp_menu.ps1` -> `data/mp/mp_ui.menu`, `data/override/NOPORTLS.BMP` | runs; output committed, its Lua compiled by `test_lua_syntax.cpp`. No "PST hook" error, it only had to create `data\mp` first |
| Deploy copies `data/mp/mp_ui.menu` to `pst_forever\mp\` | `tools/deploy.ps1` | done |
| Turn-based fights, rolls and effects shared between the PCs (below, "What the PCs tell each other") | `src/modules/net/`, `src/modules/tbc/tbc_net.inl`, `src/modules/rolls/roll_sync.*` | done, tested in two windows (`tools/mp/test_turns.ps1`) |
| PassCoop sources, unchanged, with its licence | `third_party/passcoop/` | done |

PassCoop's patch 2 (guard of `[object+3910h]` at 0x161F06, a client's crash on area change) is **not** ported:
`engine/floater_owner.cpp` already redirects the owner lookup right before that read (0x161EFD) and skips objects
that are not creatures, which looks like the same fix. Test M3 passes with it.

## How to try it (owner, Windows)

1. `powershell -ExecutionPolicy Bypass -File tools\mp\build_mp_menu.ps1` (writes `data\mp\mp_ui.menu`, ~100 KB, and
   `data\override\NOPORTLS.BMP`). If it throws "PST hook ...", the stand-in UI in the script and `PstUi()` in
   `tests\unit\test_mp.cpp` need the anchor it names.
2. `tools\check.ps1`: build, unit tests (`test_mp.cpp`), and `pstf_verify`, which now checks the four `mp:` manifest
   entries against the on-disk exe. A mismatch means PassCoop's bytes are not what this exe has: stop there.
3. In `pst_forever.ini`: `[mp] enabled=1`; `[party]` may be on, up to nine members. `tools\deploy.ps1`.
4. Log lines to expect: `mp: ... installed` x4, `mp: 4 of 4 engine fixes in`, `mp: multiplayer screens added`, then
   at the start screen `mp: UI.MENU: ...` (9 done, 0 skipped), `net: messages between the players ready ...`.
5. Two copies on one PC, as PassCoop does it (`third_party/passcoop` has no copy of its `setup_second_window.ps1`; it
   copies the game folder and gives the copy its own user folder). With Forever, the copy needs `version.dll`,
   `pst_forever.dll` and `pst_forever\` too. Host in one, Join (127.0.0.1) in the other.

### Test list

| # | Test | Pass when |
|---|---|---|
| M1 | Start screen | Multiplayer, Host, Join buttons drawn; no Lua error in the log |
| M2 | Host a saved game, client joins | lobby hands the client a companion; Start Game loads both (PassCoop fix 1) |
| M3 | Change area with the client in | no crash on the client (floater_owner instead of PassCoop fix 2) |
| M4 | Host saves with the client in | no crash on the client (fix 3) |
| M5 | Double click an inventory slot on the host | no crash (fix 4) |
| M6 | Chat in a fight | the bark floats over the speaker at once (fix 5) |
| M7 | Client votes on a dialogue reply | the host sees the suggestion beside the reply, it is gone at the next set of replies, and the vote picks nothing |
| M8 | Every Forever module on  | HD art, lighting, gore, smooth, rolls panels: no desync, no crash, both PCs same `[smooth]` frame rate (a soak: fight, spells, travel, talk) |

## Forever's modules in a multiplayer game

The engine is host-authoritative: the host runs the world and sends `CBaldurMessage`s; a client renders and sends its
orders. Anything a Forever module decides on one machine alone is a desync risk.

| Module | In multiplayer |
|---|---|
| lighting | local, but for the light of colour effects (a glowing weapon, a shield), which the owner's PC sends |
| hires, voice, narration, options panel, spell area preview, container colours | local: every PC works them out from what the engine already shares |
| gore, statusfx, spell chants | the PC that runs a creature tells the others about its blood, damage, resisted spells and chants; status loops come from the state bits the engine shares |
| cinematic (movie spells) | shared since 2026-12-24: the cast is sent, every PC plays the movie |
| smooth | draws between ticks, tick rate unchanged; PassCoop says both PCs need the same frame-rate setting: keep `[smooth]` equal on both (M8) |
| tbc (turn-based) | shared: the host has the order, each player plays the turns of their own characters |
| party (9 members) | works since 2026-12-24: the settings' arrays and the slot messages have nine places (`src/engine/party_net.*`, `docs/PARTY8_PLAN.md`); the host's size counts for all |
| dlgroll (dialogue dice) | shared: whoever picks the replies rolls; the others see the same list, the same panel and the same throw |
| locks (pick/bash roll) | shared: the player of the character at the lock rolls, the others watch; a failed lock stays failed for that character on every PC; the host's ini counts |
| dev autoload, launch.ps1 | single player only |

### What the PCs tell each other

A creature lives on one PC, its owner's: the player's for their characters, the host's for everybody else. Its AI, orders,
hits, effects and rolls run on that PC only. The engine shares position, animation, HP and state bits. Our own messages carry
the rest:

- Transport (`engine/net_link.*`): a chat packet with a first byte no chat line has. Our hook on `OnChatMessage` takes
  it out before the chat sees it. Messages are in `core/net_msg.h`, `tbc/turn_sync.h` and `rolls/roll_sync.h`.
- Names: a creature is (owner, the owner's object id), because local ids differ. `net::IdOf` / `net::Local`.
- Who sent it: the engine gives the sender's place in the session's list (0, 1), not the player number (1, 2). The Hello
  message links the two. While we mixed them up, the host never accepted a guest's End Turn and passed over the turn after
  4 seconds.
- The fight: the host sends the order, round and rules whenever they change. A guest mirrors them (`Director::Mirror`)
  and doesn't look for fights itself. End Turn goes to the host, again and again until the order moves on. A player who
  hasn't been heard from for 15 seconds is not waited for.
- Rules: turn-based on or off, movement, maneuvers, attacks of opportunity, lock rolls and their retry time are the
  host's while you're in its game. Your own ini isn't touched.
- Shared turns (`[tbc] shared_turns`, the host's setting): party members next to each other in the order act at once, so several
  players play at the same time. The snapshot lists everyone who acts; which of their own characters a player commands is known
  only on their PC (`g.focus`) and needs no message. The order goes on once the host has every End Turn of the group.
- Attacks of opportunity: the PC that runs the walker stops it and asks the PC of the one who swings. One swing at a time on
  each PC: a request that comes while another runs waits for it (`g.net.aoo_asked`).
- The camera shows both ends of an attack or a spell (`[tbc] camera_action`): the PC that plays the turn says who acts and at whom (`NetMsg::Shot`);
  the others move their own view, and only if they can't see both already.
- Turn-based or real time: any player may switch. A guest's button or key asks the host (`NetMsg::Mode`), whose game switches for all.
- Pausing: the host's game gives everyone who joins the engine's permission for it, once (`mpGivePause` in `mp_hud.h`). The host can take it
  away on the Players screen, which opens from the options screen. The chat bar can be dragged by its tab (Baldur.lua keeps its place).
- Icons and conditions: effects exist on the owner's PC only, so it sends a list twice a second when it changed.
- Dialogue: every PC's engine shows the node, but only one player may pick (`DialogPicksHere`). That PC makes the roll
  rows and sends its list.
- The clock: the host sets a guest's world clock now and then, sometimes back, which must not count as a loaded game
  (`ClockSaysLoaded`).
- Different versions of the mod or a different `Maximum Frame Rate` get a line in the message log: rounds are counted in
  ticks.

- Spells and their pictures (`engine/far_spells.*`, `net/spell_sync.*`): PST's own casts (`SpellPST` and the other three) send no
  message, so the other players saw nothing. The owner's PC now sends each cast and each picture an effect puts on a creature. The
  others play a copy that can hurt nobody: its effects and engine messages are thrown away. A copy ends with its original, and one
  nobody has spoken for in 13 seconds is removed.
- The casting time: the engine spins a wheel round a slow caster for as long as the spell takes. Only the owner's PC writes that
  number; on the others it was leftover memory, so the wheel could spin for minutes. Sent now.
- Colour effects and conditions of every creature, in or out of a fight.
- Containers: the engine stopped the world on the PC of whoever looked into one, and only there. In a multiplayer game it goes on,
  as it already did for the other screens.

### Audit of 2026-12-24: everything one PC knows alone

| What | Was | Now | Test |
|---|---|---|---|
| missiles, areas, clouds of a cast | caster's PC only | sent | `test_spells.ps1` (off = missing, on = same) |
| auras, shields and other worn pictures | caster's PC only | sent, repeated for late joiners | `test_spells.ps1` |
| movie spells | caster's PC only | played on every PC | `test_spells.ps1 -Only 2802,2807,2902,2901,2912` |
| casting time (the endless wheel) | leftover memory | sent | `test_spell_turns.ps1 [-Off]` |
| light of colour effects | owner's PC only | sent | `test_shared_state.ps1` |
| conditions in real time | fighters and party only | everybody | `test_shared_state.ps1` |
| container pause | one PC's world stopped | goes on | `test_shared_state.ps1` |
| weapon glow | painted the whole body | the weapon only | `test_weapon_glow.ps1` |
| order, turns, movement left, stances, reactions, takedowns, rolls, combat text, HUD sounds | sent before | | `test_turns.ps1` |
| blood, damage, resisted spells, chants | sent before | | `test_turns.ps1` |
| dialogue and lock rolls, chat, made characters | sent before | | `test_play.ps1` |
| screens, voices, narration, area preview, HD art | each player's own | nothing to send | |

Still open: "Story audit" right below, and pstcoop's list for a second Nameless One further down.

Probes: `PSTF_Net([id])` (role, players heard, packets per message, a creature's name and owner) and `PSTF_TbcNet()` (fight,
order, whose turn, rolls heard). Test: `tools\mp\test_turns.ps1 [-Only T2,T3]`.

Shared turns, checked in two windows on one PC (2026-12-24, step T11): both players walk in the same span, each commands only their own,
and the foe waits until the last of the group has ended, whoever ends first.

Checked in two windows on one PC (2026-12-23): the same order, dice, damage, hit points and icons on both, End Turn from either
player, the guest's weapon and Magic Missile hurting a creature of the host's, attacks of opportunity in both directions, lock
and dialogue rolls, the mode switch, and a guest closing the game in the middle of a fight.

## Story audit (companions played by guests)

What in the story can go wrong when a guest plays a companion. Found by reading the engine (every function outside the
network code that asks "is this multiplayer" or "is this the protagonist") and by listing what the game's scripts and
dialogues do (`python -I tools/world_scripts.py blocks|dlg`). Test: `tools\mp\test_story.ps1 [-Only S1,S2]`.

Counts in the game's data: 111 blocks start a cutscene, 26 play a movie, 15 teleport the party, 14 set `Game_Over`, 3 quit
the game, 21 explore the map; about 90 dialogue actions make a companion join or leave.

| # | Place | Why it is a risk | State |
|---|---|---|---|
| S1 | Lady's Maze, in (`LADY` > 49, any world exit) | `PlanescapeLeaveAreaName` swaps the destination for AR1900/`mazeentr`; `LeaveAreaNameMultiplayer` reads the exit's own destination again (lin 3A0E10 L299-L300) | fixed: it came out at AR0300, now AR1900 for both |
| S2 | Lady's Maze, out (AR1900) | same swap, and the arrival point `MAZESPECIAL` is known to the single player function only | fixed: back at the spot they left from, companions with who played them |
| S3 | The tomb (AR1800/`FR1700`) | everyone but the Nameless One leaves the party, on the leader's PC, also companions of a guest | works; same code as S1 and S4 |
| S4 | The portal to the Fortress (AR0202 `Fort_Port`) | the same, plus companions written to creature files in memory (`_ANNAH`, ..) that only one PC has | works, the whole talk at the arch included. The variables it counts the party with were on the host only: fixed |
| S5 | The foundry after the sabotage (AR0502 `to0512`) | swapped destination AR0513 | fixed (as S1) |
| S6 | Dreambuilder's dream (AR3017/`FR0502`) | party strip | works to the end of the dream, and AR0502 gives everybody back |
| S7 | A guest's companion leaves by dialogue or script | `LeaveParty` gives the slot back to nobody (`SetCharacterControlledByPlayer(slot, 0)`), on the host only | fixed: the guest played nobody after the companion came back |
| S8 | The companion comes back, or a new one joins | who plays it? The guest should get back the one they had | fixed: they go back to the player who had them. A companion nobody had before is the host's |
| S9 | `TeleportParty` (15 blocks) and the Nameless One's death (`LeaveAreaLUA`) | guests must come along | `TeleportParty` works from either PC. After the death the guest stayed in cutscene mode for good: fixed |
| S10 | Cutscenes | mode, camera and fades on both PCs; the guest must get the controls back | camera, fades and mode work. A cutscene that starts from a talk left the guests free to walk about: fixed (`NetMsg::Cutscene`) |
| S11 | Movies and chapter text | must not leave one PC waiting | `StartMovie` works. Movies the engine plays by itself (`MAZE1`, `MAZE2`, `SS_MSLAB`) show on the host only: open |
| S12 | `Game_Over` and the ending (`QuitGame`, credits) | the variable is read on each PC by itself | game over works; its text was a random line: fixed. The host's Load button is grey, the guest's is not: open. The ending itself: not tested |
| S13 | `ExploreMapChunk` | runs where the script runs | works, the same map on both |
| S14 | Variables and journal | set on one PC, read on the other | variables work both ways. Journal entries: not tested |
| S15 | A guest talks to people, uses a talking place or a talking item | `CAIGroup::GroupAction` gives a talk click to the protagonist, `CGameTrigger::Dialogue` takes party place 0 only | talking to people works once a companion is selected, as alone. Talking places and items: not tested |
| S16 | Exits taken by a guest | the places above answer only to the protagonist (`ACTION_ERROR` for anyone else) | an ordinary exit works. The special ones take the Nameless One only, as the engine has it |

Tested in two windows on one PC, 2026-12-24. S1, S2, S6, S7 and S9 fail with `-Off` (the engine's own way) and pass without it.
How the fixes work: `engine/story_travel.*` sends the real destination with the travel request, `mp/story_rules.h` has the rules.

Found on the way: two games on one PC crashed when both read the same HD area page (`Torment.exe+47DB5D`), because the engine
opens files with no sharing. With `[mp]` on it shares them now. `tools\mp\test_shared_file.ps1` crashes every time with `-Off`.

A standing party member can be up to about 50 px off on the other PC in a crowded street, for as long as they stand there (S2, 4 runs
of 12). The owner's PC sends the position every 15 ticks (`CGameSprite::MultiplayerUpdate`), but `JumpToPoint` puts the copy on the
nearest free cell, so it lands beside the spot when somebody stands on it there. That is from the code; who stood there was not
looked at. Left as the engine has it: the alternative is two figures on one spot.

### M7 and M8

Both pass (2026-12-24): `tools\mp\test_story.ps1 -Only V1,M8`. V1 is M7, the vote on a reply. M8 has every module on, two turn-based
fights and two journeys, and compares area, party, hit points and places after each part. It is a run of minutes, not of hours.
The step called M7 in `test_play.ps1` is something else (the HUD: Players button, chat, pausing).

## Not covered yet

- Two PCs over a real network: delay, lost packets, a dropped line and rejoining. All tests are on one PC.
- Three or more players.
- A long play-through. The story audit tests places, not hours.
- Stores, resting, the world map and Reform Party with a guest in the game (all have multiplayer code in the engine).
- A second Nameless One (phase 6).

## The five fixes (PassCoop 1.0.0, our exe)

| # | Site (RVA) | What crashed | How Forever applies it |
|---|---|---|---|
| 1 | 0x4866E0, 98 bytes | 8-char case-insensitive resref compare with a NULL first argument (client game load) | whole function rewritten, manifest = its first 21 bytes, `ret` at +0x61 |
| 2 | 0x161F06 | `[object+3910h]` read on object id 0 (client area change) | not ported: engine/floater_owner (see above) |
| 3 | 0x39DEF4 -> routine at 0x61BF20 | client rebuilds a 0xF000+ animation with no colour description when the host saves | jump + routine in the zero tail of .text (checked empty first) |
| 4 | 0x486420, 64 bytes | upper-casing resref copy with a NULL source (double click on an inventory slot) | whole function rewritten |
| 5 | 0x225AF7 -> routine at 0x61BFB0 | chat barks (DisplayStringHeadNoLog on a party slot) waited behind a fighter's action queue | call + routine |

Confirmed on both sides (2026-12-23, names in `resources/re/win/manual_names.tsv`):

| # | Function | Linux | Windows |
|---|---|---|---|
| 1 | `CResRef::operator==(char const*)` | 6764C0 | 1404866E0 |
| 3 | `CGameAnimationType::SetAnimationType`, case 0xF000: the call of `CGameAnimationTypePlanescapeCharacter`'s constructor (win 140380400) | 49B3A0 | 14039D8D0 (site +0x624) |
| 4 | `CResRef::CResRef(char const*)` | 6757A0 | 140486420 |
| 5 | `CLUAConsole::Eval(CString,int)`: the virtual `InsertAction` (+0x110) that queues each parsed action; the routine calls `CGameAIBase::DisplayString` (win 14017C380) for action 388 instead | 27BFE0 | 140225910 (site +0x1E7, in the chunk at 1402259A0) |

.text's VirtualSize ends at exactly 0x61BE80 and its last page at 0x61C000, so the routines' space is mapped; it is empty
on disk.

## From passenger co-op to real co-op: pstcoop's map (3.1.4 x86, re-find every site on 3.2.2 x64)

What pstcoop had to fix for a second Nameless One, by its own descriptions (facts only; its exe offsets are for the
32-bit build and do not carry over). This is the backlog for phase 6.

- **Equipment / animation on a joining client**: Nameless One disguise re-equips an empty weapon slot (NULL item);
  `CGameSpriteEquipment::Unmarshal` picks the SPECIAL slot before moving TNO's fist (empty weapon slot); palette index
  0 from `AnimColorData(NULL)` in `CMessageAnimationChange::Run` (PassCoop fix 3 is the same family); palette library
  lookup without bounds.
- **Null guards**: `CItem` valid/Equip/Unequip on empty slots; `IsReformPartyButtonClickable` with no area yet;
  `CGameArea::AIUpdate` on a member whose area is NULL (Dreambuilder's dream, AR3017); `CBaldurMessage::OnObjectAdd`
  with a creature file the client lacks (substitutes BG's "DIALOGMO").
- **Pauses**: `CScreenWorld::StartContainer/StopContainer` stop the clock locally with no network pause message (done, see the audit).
- **Who may talk / use things** (PST hardcodes the protagonist or party slot 0): `CAIGroup::GroupAction` gives every
  talk click to the protagonist; `CGameTrigger::OnActionButton`, `CGameTrigger::Dialogue` and action TriggerWalkTo
  (329) each check slot 0 on "use" spots; talking items (Dak'kon's Unbroken Circle) via StartDialogOverride.
- **Party strips**: `CPlanescape::PlanescapeLeaveAreaName` removes everyone but the protagonist (tomb AR1800, AR3017,
  Lady's Maze AR1900, Fortress); `CGameSprite::LeaveParty` must never drop a player's Nameless One; companions must
  return to their owner (`SetCharacterControlledByPlayer`).
- **Story machinery**: Lady's Maze entrance in multiplayer; Fortress deaths count only for the host; the ending
  (`QuitGame` -> `HandleGameOverConditions` -> credits) never started; cutscene `ExploreMapChunk` runs on the host
  only; synced positions shoved NPCs out of scenery (`CMessageSpriteUpdate::Run`); PST's own casts
  (`SpellPST`/`SpellPointPST`/`ForceSpell*PST`) never send `CMessageFireProjectile`, so clients saw no spells (done, see the audit).
- **Death**: any Nameless One's death should run PST's wake-up sequence (death effect handler + `ReadyCharacter`).
- **Data** (pstcoop builds them, WeiDU-like): dialogues retargeted from Player1 to LastTalkedToBy/Protagonist;
  rebirth scripts for Nameless Ones in slots 2-6; Fortress relic cutscenes and the ending.
- 32-bit only: LARGE_ADDRESS_AWARE (not our problem, x64).

## Other references

| Project | What | Use to us |
|---|---|---|
| github.com/prwockle/PSTEE-PassCoop | above; release zip vendored in `third_party/passcoop` | the base of this prototype |
| github.com/dean-mccoppin/pstcoop | above | the backlog; its tools (`twotest.ps1` drives two windows) are a model for our two-window tests |
| github.com/Jaywalker/iemitm | Go man-in-the-middle for the original (DirectPlay) Infinity Engine multiplayer protocol | background only: EE uses its own transport (pstcoop: UDP 47630) |
| github.com/Rhiyo/infinity-engine-ee-coop-achievements | BG/IWD EE: story achievements for every player | none directly |
| EEex-Torment (`docs/EEEX_FINDINGS.md`) | struct layouts for our exe | `CMultiplayerSettings`, `CBaldurMessage` offsets when phase 3-5 need them |
| GemRB | no multiplayer | none |

## Phases

0. **Fixes, screens, gating**: done, M1 to M6 passed. M7 and M8: see "Test results".
1. **Crash pass**: two-window runs through the first hours of Sigil; every crash dump through `tools\dbg.ps1` /
   `tools/crash.py`; fixes as manifest entries + tests. The five sites are named. No long run has been made yet; the
   story audit goes through the risky places one by one instead (`tools/mp/test_story.ps1`).
2. **Passenger co-op parity with PassCoop**: chat, Players panel and votes are in. Rejoin after a lost line is not tested.
3. **Turn-based in multiplayer**: done, see "What the PCs tell each other". Not tested yet: three or more players, and a fight
   over a real network.
4. **Rolls in multiplayer**: done. The PC that runs the character rolls, not the host: that's where the engine decides.
5. **9 members in multiplayer**: done 2026-12-24 (`tools/mp/test_party9.ps1`: lobby, travel, leave and join, save).
6. **Real co-op**: player two as a second Nameless One or another race, working down pstcoop's map above.

## Player two's body (survey, 2026-12-23)

`python -I tools/mp/bodies.py list|codes|users|sheet OUT.png PREFIX..` measures all of this from the installed games.
81 bodies came through the sprite gallery's filter. 15 of them are ported by the Encounters mod and work in game; the
other 66 have HD art in the asset repo's `stash`, but no INI, BAMs or sounds in PST yet.

### How a weapon gets drawn

The engine takes the animation code of the equipped item (ITM 0x22, two letters).

- `monster_icewind` bodies (E000..EFFF) load `PREFIX + first letter + action`
  (`CGameAnimationTypeMonsterIcewind::EquipWeapon`, lin 464730, win 1403913F0). Only the first letter counts, so an `S`
  layer covers every sword and the spear, and a `C` layer covers club and crossbow.
- `monster` bodies (7xxx) load `PREFIX + G1/G2 + the whole code` (lin 465810, win 140391140). The exact code must match.
- No layer for the code: the creature swings an empty hand. Nothing breaks, the weapon still works.

Codes the games' own items use: AX axe, BW/BS bow, CB crossbow, CL club, DD dagger, FL and F0..F3 flail, HB halberd,
MC mace, MS morning star, QS/Q2..Q4 staff, S0..S3 and SC swords, SS short sword, SL sling, SP spear, WH hammer.
PST's items: all 18 axes AX, all 15 hammers WH, 21 of 48 clubs CL, 35 of 59 daggers DD, 11 of 37 short swords S1; the
rest have none and need a copy with a code (what Encounters does).

PST's own bodies have no layers. Each has one weapon painted in, and the Nameless One has one body per weapon type.

### Bodies with weapon layers

Height is against the Nameless One, standing (74 px).

| Body | Id | Height | Weapons it can show | Casts | State |
|---|---|---|---|---|---|
| MSKT Skeleton Monster | EB00 | 0.84 | axe, sword | yes | ported |
| MSKA Skeleton Warrior | EB10 | 0.89 | axe, mace, sword | no | ported |
| MYU1 Yuan-Ti | ED00 | 0.91 | axe, sword, C (a short spear-like blade) | no | ported |
| MYU2 Yuan-Ti Elite | ED10 | 1.05 | the same | no | ported |
| MLI2 Lizard Man | E510 | 1.01 | axe, halberd, mace, each with its own shield | yes | HD art only |
| MLIZ Lizard Man Elite | E500 | 0.85 | spiked club, halberd, staff | yes | HD art only |
| MSAT Sahuagin Large | 7F23 | 1.15 | CB crossbow, QS trident, SP spear | yes | HD art only |
| MKUL Kuo-Toa Large | 7F28 | 1.08 | CB crossbow, SL net, SP spear | yes | HD art only |
| MDMF Fallen Deva | 7F49 | 1.22 | BW bow, S1 sword | yes | HD art only |
| MPLF Fallen Planetar | 7F4D | 1.22 | the same | yes | HD art only |
| MASG Deva, MSOG Solar, MPLN Planetar | 7F3C, 7F3B, 7F4C | 1.26 to 1.30 | the same | yes | HD art only |
| MFIG, MGFI Fire Giant | 7F3E, E24E | 1.86, 2.28 | axe and hammer; sword and hammer | yes | HD art only, too big |

For the 7xxx bodies "casts" means the sequence is in the file; nobody has watched it in PST yet.

### Bodies with one painted weapon or none

- Fit a player: MNO1/MNO2 Orog (1.00, sword, no cast, ported), MANI/MAN2/MAN3 Animated Plate (0.91, 0.89, 1.09; sword,
  sword, axe; casts, ported), MDJL Djinni with legs 7F06 (1.08, scimitar), MHIS Histachii E040 (0.99, bare hands,
  casts), MSH2 Shadow EA20 (1.20, claws, casts), MWI3 Wight EC20 (0.85, claws, casts), MMIN Minotaur E070 (0.92, axe, no
  cast), MSAL/MSA2 Salamander E900/E910 (1.23, spear, no cast), MMYC/MMY2 Myconid E600/E610 (0.93, casts).
- For a joke or a small slot: MIMP Imp 7F03 (0.66), MHAR Harpy E252 (0.81), MGVE Verbeeg E251 (1.18, spear and shield).
- Not for players: giants, cyclops, ettin, Belhifet, marilith and the big golems (1.45 and up, they do not fit doors and
  narrow streets), beetles, beholders, cats, elementals, dancing sword, demilich, remorhaz, umber hulks, water weird,
  wizard eye, and the story creatures Slayer, Melissan and Demogorgon.

### What the character maker offers

`data/chargen/races.tsv`, 15 rows. Everyone gets the first eleven, all PST's own bodies with real ids: Nameless One's
body (F061), human man and woman, tiefling man and woman, aasimar woman, githzerai, bariaur, wererat, ghoul, skeleton.
The last four show only when the Encounters mod's BAMs are there: MSKT, MSKA, MYU1, MYU2. Bariaur, wererat, ghoul and
skeleton have no spell animation in PST (their INI has no `spell1`), and MSKA and the yuan-ti have none either, so
those cannot be mages.

Worth porting next, in this order: MLI2 Lizard Man (three weapons, shields and casting on one body), MLIZ Lizard Man
Elite, MSAT Sahuagin, MDMF Fallen Deva, MDJL Djinni. The good devas and solars look wrong with their BAM palette alone
(smooth clay shapes); probably the games draw them another way, so check one in game before spending time on them.

The ported and stashed bodies are Beamdog's and Wizards' art. The Encounters mod ships them "for personal use", so
Forever itself should not carry them: it only offers what it finds installed.

## Character maker (BG/IWD style) for player two: works, first version

Since 2026-12-23 the screens follow Icewind Dale's character generation: a main screen with Class, Alignment, Abilities, Skills, Appearance and
Name, and a screen of its own for each. Gender and race are skipped, the arrows on Appearance pick the look (shown bare-handed). The texts are
the game's own lines, read from dialog.tlk. The New character button is on the options screen in a game; the main menu's was taken off on 2026-12-24 (asked for).
It is only remembered until the game closes. Code: `chargen_screens.h`; tests: `chargen_screens.lua`, `chargen_newgame.lua`.

Asked for 2026-12-23: a character maker like Baldur's Gate / Icewind Dale (pick race, class, stats, look, name),
starting with player two's character.

What the engine already has (evidence on this branch): the EE exe keeps BG's `CScreenCreateChar` (our
`engine/party_sites.h` patches its `CancelMemorizeSpells` / `CheckDropSlot`), and PST:EE's UI.MENU keeps unfinished
copies of BG's chargen menus (pstcoop found `CHARGEN_DIFFICULTY` half-done and had to fix its text and buttons for a
multiplayer new game). PST's own creation is the Nameless One's stat screen only: no race, class or portrait steps,
and PST's tables have one race.

Two ways:

- **A. Turn on BG's own chargen screens** (the way pstcoop did the lobby: menus built from BG2:EE's UI at build time,
  never stored). Gets the whole BG flow, but every step reads BG tables PST lacks (races, kits, alignments, portraits,
  sounds) and the screens assume BG's party model. Large and brittle.
- **B. A Forever panel that builds the character** (recommended): one screen in Forever's own menu text, like the roll
  panel and the options panel, that writes a creature with the engine's own actions. Works in single player too (a
  custom eighth party member), and in multiplayer the lobby's Create Character opens it for that player's slot.

Way B works since 2026-12-23 (`[mp] character_maker=1`, only with `[mp] enabled=1`). A "New character" button on the
options screen opens the panel: name, class (fighter, thief, mage or priest) and 21 points on six
abilities. Create puts the character next to the party and it joins. Not during a fight.

How it is made:

- `src/modules/chargen/chargen_cre.h` builds the whole creature file from nothing: level 1, full hit die, an axe or a
  knife, Magic Missile for a mage, the first-level priest spells for a priest. So there is no template file per race (step 2 below).
- The leader runs `CreateCreature`, the new one runs `JoinParty()`. The rest is the engine's.
- The engine lists its files at the start and keeps every creature file it has read. A second character in the same file
  came out as a copy of the first. There are 256 files now (`pst_forever\cache\chargen\PFCGN00.CRE` to `FF`), and each
  character of a session gets its own.
- The name is text on the creature (sprite +0x3620). The engine shows it when the creature has no name number, and saves
  the first 32 bytes of it.
- The bar's face comes from the creature file. The record screen and the inventory take theirs from the body, so ours are
  swapped to match the face. The inventory crashed the game (Torment.exe+486BFC) with a body from the Encounters mod: the
  engine asks the animation for a picture those bodies don't have. `engine::InstallPaperDolls` covers that case.
- In multiplayer the engine tells the guests only which file to load, and theirs was blank: the guest saw a nameless
  character with 9 in everything. The host now sends the character as a chat line half a second ahead, and each guest
  checks it and writes the same file. The line shows in the chat ("A new character joins: ...").

### The Diablo heroes

Since 2026-12-23 the panel offers eight appearances, all human: the classes of Diablo II: Resurrected (Amazon, Assassin,
Barbarian, Druid, Necromancer, Paladin, Sorceress, Warlock). The older bodies are still in `races.tsv` for the tests. There
are seven steps: Appearance, Class (fighter, thief, mage or priest), Alignment, Abilities, Weapon skills (fists, axes, daggers,
hammers, clubs), Voice and Name. The portrait comes from the appearance and can't be picked on its own. Picking a woman also picks a
woman's voice. There is no "None" voice. A new character is made at level 3, as Baldur's Gate II makes a character at a higher level (asked for 2026-12-24): its hit points,
THAC0 and saves are level 3's, a fighter has 5 weapon points, a thief spends level 3's 40 thieving points, a mage picks the spells it
knows (4 of the first level, 2 of the second) and memorises 2 and 1, a priest memorises 2 and 1 plus what wisdom adds. The look and the
voice are picked on one screen, the same one as Customize. No Level Up is waiting when it joins.

On the record screen our characters have **Customize** where the others have Biography (asked for 2026-12-24): a new appearance (with
its portrait and gender) and a new voice set, nothing else. The body changes at once (opcode 53), the record sheet, the paperdoll and
the bottom bar's face too.

Who may do what (asked for 2026-12-24): the Nameless One stays the host's. Host and guests can both make characters, and anyone can
customize a made one (they are usually the guests'). Only the host's game makes a creature or a change: a guest's game sends what it wants
as a hidden message (`NetMsg::Chargen`, nothing in the chat: `[PFCQ:...]` for a character, `[PFCV:...]` for a change), and the host's game makes it and announces it to everyone as its own
(`[PFCG:...]`, `[PFCU:...]`). A character the host can't make (party full, another still on the way) is said on the host's screen only.
Handing the new character to the guest who made it is still the host's, in the Players panel. Tested in two windows (`tools\mp\test_looks.ps1`,
`test_play.ps1 -Only C1 -Hero`) and alone (`hero_customize.lua`).

- Each has a sprite set per weapon (fists, axe, club, dagger, hammer), all in leather. There are numbers for chain and plate
  too, 15 per hero, but no pictures and nothing in the game picks them: we have no armour items. They are animations F200 to
  F20E for the Barbarian and F300 to F36E for the others (`kHeroes` in `chargen_body.h`). The engine reads `<id>.INI` for
  each, and crashes if that file or its BAMs are missing, so we write them all and only switch to a set whose pictures are
  there. The switch is opcode 53, and a save keeps it.
- A save from before 2026-12-23 may hold a character in our old chain or plate. Its sprite number still works (it shows the
  leather pictures, `BodyIni(section, own)`) and the character goes back to leather.
- Every move has as many pictures as the Nameless One's, and a blow lands on the same picture as his. Speed, swing sounds
  and their frame are copied from his RESDATA sections 47 to 51.
- The Barbarian is the Nameless One's size and the other men keep their Diablo height next to him (79 to 84 px; the game's men
  are 76 to 84). Diablo's women came out at 69 to 76 px where Torment's are 77 to 79, so they are drawn larger: Amazon 7 %,
  Assassin 12 %, Sorceress 11 % (`K` in `sprite.py`). `tools/sprite_sizes.py` measures them against the game's own people.
- The shading is close to the game's: no deep blacks, and little sharpening, which made patterned clothes look speckled
  (`grade` and `sharp` in `pack.py`). A change there needs only a new pack, not a new render.
- The paperdoll changes with the weapon, and the figure stays where it stands unarmed. The portrait doesn't. The paperdolls are as soft
  as the companions' (EE blew the 1999 figures up about four times), not rendered sharp.
- The portraits are framed as close as the companions' and share one fire background. The idle is a blink, and the other idle turns the
  head. The fire burns in that second idle, as Ignus's does. Poisoned, hurt, held, stone and asleep are posed on the models after Torment's own faces, with the same coloured backgrounds.
- The voices are the BG2 sets in `data/voicesets`. A sound slot in the creature file holds a text number of ours, and
  `engine/own_text.*` answers it with the words and the WAV.
- With a weapon in hand they still run the way they do without one. Only the fist that holds it is taken from the armed run.
- They speak the BG2 spell chants when they cast, a woman's or a man's by the appearance's gender. Real companions never
  do (`NeverChants` in `cast_chant.h`). Spells with a casting time of 1 or 2 have the same chant for everybody, as in BG2.
- PST takes a creature's cry of pain from its body, never from its voice set. Our body files leave it out, and
  `CryOut` plays the chosen voice's hurt and dying lines.
- The record sheet finds the race in `PSTCHAR.2DA` by script name. We write a copy whose default is Human.
- They start with nothing. For testing, `[dev] starting_gear=1` gives one of each weapon the class can use: a thief a knife and
  a club, a mage a knife, a priest a hammer and a club.
- A priest knows every first and second level priest spell and gets the later ones from the engine at each level-up. A thief
  spends level 3's 40 thieving points when it is made.
- The Warlock's weapons float next to his hand in Diablo. Here he holds them, with the Necromancer's moves (same skeleton).
- How the art is made, and how to add weapon types, armour or heroes: [HERO_ART.md](HERO_ART.md).
- The pictures are built from `D:\d2r-classes` on this PC: `raw` is what was extracted from the game, `tools` makes the rest
  (`bake.py CLASS`, `render_all.sh`, `pack.py CLASS LOOK`, `dolls.sh`). The built `bam` output is version-controlled in
  `data/chargen/heroes` and that is what `tools\deploy.ps1` copies. They are derived from Blizzard's Diablo II:
  Resurrected, so they stay out of the release zip. The voices stay out of the zip too.
- One hero's art missing means that one is not offered.

What it can't do yet:

- Characters start at level 3, whatever level the party is.
- Handing the new character to the guest who made it is the host's job, in the Players panel.
- No dialogue, banter or biography. The game has no `MULTIG.DLG`, so a character you send away can't
  be talked back in.
- If a guest has already read the same file number in an earlier game of its session, it shows the old character (1 in
  256 per earlier character; the guest's log says so).
- A guest without the Encounters mod sees the Nameless One's body for a race from that mod. That path has not been run.
- The race adjustments in `races.tsv` are our own numbers and need tuning.

Steps for B:
1. `data/chargen/races.tsv`: body animation id, name, height, weapon codes it can show, starting stats and limits
   (done, see "What the character maker offers").
2. (Not needed: the file is built from nothing.) A template CRE per race, made the way pst-encounters' port test does it (a PST creature with the animation id at
   CRE offset 0x28 changed; ported bodies also need their INI, BAMs and an ANIMATE.IDS line).
3. The panel: race, class (PST's fighter / mage / thief and their multi-class rows), abilities with point buy or
   rolls (the roll panel's d20 art), portrait from PST's set, name. Pure rules in a header with unit tests, like
   `lock_rules.h`.
4. Spawn and join through the engine's own script actions (`CreateCreature`, then join the party), then stats and
   class through the creature's own fields or opcodes, never a parallel rules engine (CLAUDE.md rule).
5. Weapons: copies of PST weapons carrying the Baldur's Gate code the body has (pst-encounters' S0/AX method), and
   usability flags per race.
6. Multiplayer: hook the lobby's Create Character for a client's slot; the host builds the creature, then
   `CMultiplayerSettings::SetCharacterControlledByPlayer` hands it over.
7. Story limits to accept or solve: PST's dialogues, rebirth and party strips assume the Nameless One and the seven
   companions (pstcoop's map above); a made character has no dialogue file, banter or rebirth.

Done since the first session: `<home>\mpsave\default` is made at start, and `tools\mp\mp_lib.ps1` runs two windows
(`New-MpSecond` makes the second game folder out of links, with its own `engine_name`; `Remove-MpSecond` takes it away).

## Open questions

- `[smooth]` and the network: the connection and lobby screens need one update per frame (see M2). The world is fine with
  extra drawn frames in M2 to M6 on one PC; two PCs with a slow line are not tested.
- PassCoop's Host/Join buttons (taken off the main menu on 2026-12-24, asked for: Multiplayer leads to both) sat at fixed 1024x768 positions on START_MAIN; Forever's menu title (`[menu] title`)
  draws on the same screen: check overlap (M1).
- Saves: multiplayer saves go to `mpsave`; Forever's save-list and portrait code (`engine/save_portraits`) may assume
  `save`.

## Test results

### M1, start screen (2026-12-23): passed

`tools\mp\test_m1.ps1` (one window, 1024x768; deploy first). Log: 4 of 4 engine fixes in, multiplayer screens added,
9 of 9 UI.MENU edits, none skipped, `mpsave\default` there, fights in real time, our menus loaded whole, no Lua error.
Host, Multiplayer and Join sit under the wheel, clear of the FOREVER title. Real clicks on Multiplayer (opens Join Game)
and Host (starts PassCoop's steps to the lobby) work. Picture: `build\mp\m1_start.png`.

Found on the way: the HD page threads inflate the game's UI pages with Torment.exe's own zlib, and they start while our
DLL loads, before the game's C runtime heap exists. If the rest of our start takes long enough (it did here on a first,
uncached start) all four threads fault in ntdll (read of address 10, `z_inflateInit2` -> `SDL_malloc`). `main` has the
same code. They now wait for the engine's first file load or tick (`PageReadAhead::EngineReady`). A/B with a forced slow
start (`tools\mp\test_start.ps1`, env `PSTF_START_SLOW_MS`): 3 of 3 starts fault without the wait, 0 of 3 with it.

Tools: `tools\mp\mp_lib.ps1` starts one or two copies in windows and drives them by Lua (`PSTF_CMD_DIR`, see
`src/modules/dev/remote.cpp`), and puts the ini and Baldur.lua back at the end.

### M2 to M6, two windows (2026-12-23): passed

`tools\mp\test_play.ps1` (about 50 s; `-Only M6` for one of them, M2 always runs). Save 000000126, both windows on one PC,
1024x768, HD art and in-between frames on. No crash and no Lua error in either log.

| # | What ran |
|---|---|
| M2 | Hostess loads the save, Guest joins and gets Dak'kon, Start Game: same five characters, same area, the guest's world runs |
| M3 | The host clicks the Hive's exit: both windows are in AR0402 |
| M4 | Quick save on the host: `mpsave\000000001-Quick-Save` is written, the guest plays on |
| M5 | Real double clicks on a bag item, an empty slot and a worn ring on the host |
| M6 | Six chat lines, three from each side, with the host's character in a fight: right words over the right head, both windows |

These runs had all four fixes and `engine/floater_owner` in. They were not repeated with one fix taken out, so they show
that it works, not which fix does it.

Three things found on the way:

- **Hosting crashed the game** (Torment.exe+7CAF3, `DPProviderJingle::Listen`, 2 of 2 tries). The connection screen stores
  the wanted connection type and switches to it in its own async update. Our in-between frames draw without that update, so
  the host opened its session on the old internet lobby provider. On the connection and lobby screens every frame now runs
  the update (`LockstepScreen` in `src/engine/frame.cpp`, log `smooth: multiplayer screen: ...`). With
  `smooth.interpolation=0` the crash is gone too, and with the fix and in-between frames on every hosting since has worked
  (more than ten).
- **The other player read the wrong words.** The text over the head travels as a text number, and each window fills in the
  words of the last chat line it got. The number arrives first, so the other window always showed the line before, and
  "183 days 16 hours" for the first one. `src/modules/mp/mp_bark.h` starts it 300 ms after the chat line. Before: all 6
  lines wrong in the other window, two runs. After: none. Two lines within 300 ms still both show the second one's words.
- **Two copies starting in the same moment**: one sometimes closed at once (Torment.exe+59EBDD, `abort` in the menu parser).
  The second folder's files are links to the first one's and the engine opens loose files with no sharing, so one copy
  could not read `bgee.lua`. Holding that file open during a start gives the same crash (2 of 2). The helper now starts
  the copies one after the other. Players on two PCs do not share files.

### C1, character maker (2026-12-23): passed

| What | How | Result |
|---|---|---|
| Panel, Create, record screen, inventory, party full, a second character | `tests\ingame\chargen.lua`, real clicks | ok; with `character_maker=0` it fails at step 1, as it should |
| All 15 races join, show their record screen and inventory, and leave | `tests\ingame\chargen_races.lua` | ok (crashed at the first Encounters body before the paper doll fix) |
| Name, face and abilities after a save and a load | `tools\mp\test_chargen_save.ps1` | the same |
| Host makes one with a guest in the game | `tools\mp\test_play.ps1`, step C1 | same name, face and abilities in both windows; guest refused (since 2026-12-24 C1 has the guest make one instead) |

M2 to M6 were run again with this in and passed.
