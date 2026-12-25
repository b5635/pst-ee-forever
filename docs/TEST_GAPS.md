# Test gaps: what broke, what slipped past, and the tests to add

Written 2026-12-25 from the whole commit history (330 commits, 2026-11-21 to today), the 7 GitHub issues, the
Claude Code and Claude sessions on this repo, and the task notes from review and fix work. It is a plan: the
tests below are not written yet. Each row says what it protects, which past bug it would have caught, and where it
runs. Layers, cheapest first as CLAUDE.md asks: **unit** (`pstf_tests`), **tool** (`pytest tests/tools`, some need the
game installed), **CI** (GitHub Actions), **in-game** (`tests/ingame/*.lua` through `tools\launch.ps1`).

Related plans that stay as they are: `docs/TBC_COVERAGE_PLAN.md` (G1-G23, turn-based mechanics),
`docs/SPELL_TEST_PLAN.md`, `docs/SCENARIO_TEST_PLAN.md`, `docs/MULTIPLAYER_PLAN.md` (M1-M8).

## What the history shows

Most fixes already arrive with a unit or in-game test for that one bug, so the gaps are less about missing tests
than about where and when the tests run, and about whole classes of bug that a one-bug test does not cover.

1. **Nothing builds or tests on a push.** `.github/workflows/release.yml` runs only on a version tag. Almost every
   change this month was written in a cloud session that cannot run MSVC or the game ("not built with MSVC, not run
   in game" is in nearly every report), and the first MSVC build happens later on the user's PC. Windows-only breaks
   reached main this way: the character maker's Lua was one string literal over MSVC's 16380-character limit
   (C2026, fixed in 26c624d), `_ReturnAddress` used without `<intrin.h>` (review of 47c5267), and one session noted
   that "several other sessions pushed today without a Windows build too".
2. **`check.ps1` does not run the Python checks.** It builds, runs `pstf_tests` and `pstf_verify`. The string-literal
   guard added for the C2026 break (`tests/tools/test_string_literals.py`), the translation check (`test_lang.py`),
   the changelog check and the address-0 codegen guard (`test_dll_codegen.py`) live in `tests/tools` and only run
   when someone remembers to run pytest (the codegen guard also runs in the tag build).
3. **Red is normal, so red gets ignored.** On a machine without the game, `pytest tests/tools` gives 14 failures and
   8 collection errors that are all "game folder not found", next to 75 passes. Sessions report "4 unrelated tooling
   tests fail" and "one test was already failing before my change" and move on. A real failure looks the same.
4. **Every cloud session rebuilds the Linux unit run by hand, and loses it.** There is no Linux build in CMake (it
   sets MSVC flags unconditionally). Sessions hand-pick a subset each time; the script dies with the container. Today
   that subset is 592 cases, 0 failures, but 8 of the 58 test files never build on Linux (`test_sprite_depth`,
   `test_options_panel`, `test_install_check`, `test_hires`, `test_lua_locate`, `test_occlusion`, `test_gameres`,
   `test_text_voice`). Those are the areas of the z-order fixes (issues #2, #3) and the HD crash fixes.
5. **Menu text transforms reach further than they mean to.** The 0.2.7 Reform Party fix (23c7c77) widened every
   1024-wide menu before WORLD_PICKPARTY to 1108, which moved the whole bottom bar and put End Turn on the round
   menu (fixed in 3a33002). The Book of Torment clash was the same kind of thing from the other side: lists found by
   matching menu text.
6. **HUD pieces keep landing on each other.** Seven commits in a month move the combat mode button, the Quickloot
   bar, the magnifier, the formations bar and End Turn around each other (15f91da, f9a9155, 5a9aea0, c165082,
   c30d30b, 23c7c77, 3a33002). Each fix checked its own two pieces.
7. **"Off" is not always vanilla.** The 'Empty' hint stayed on screen when container colours went off live
   (4203c2c); world text with `world_size=0` still forced every text to size 10 (357e06f).
8. **Drawing after the world ignores what is in front.** Issue #2 (particles over a creature in front), issue #3 and
   its follow-up (Ignus over everyone, then his bloom), 421056f (blood and dust through walls), 3c325e0 (light through
   walls), 57d3bf3 (a hard line beside a slab), issue #5 (Encounters creatures with no depth file got no shadow).
   Each got a test for its own pass; new passes (the Block shell, today) start without one.
9. **GL and shader mistakes only show on someone else's driver.** The issue #2/#3 reviews found
   `GetIntegerv(0x8CA9)` where 0x8CAA was meant, so state was restored to framebuffer 0. A Mac player under Wine got
   every `#version 130` shader refused and the UI shader refused for using `half`, a reserved word. That fix and its
   test (`tests/unit/test_gl_caps.cpp`) are on the branch `fix/mac-wine-hd-crash` (7c935b0), which was never merged:
   `src/engine/ui_draw.cpp` on main still names a variable `half`.
10. **Line endings break byte compares.** The en_US `strings.tra` template test failed on a fresh CRLF checkout
    (cbaf394) and the `CONTAINR.2DA` test failed on every Linux checkout until a `.gitattributes` rule (16b1121).
11. **Text and data rules nobody checks.** A `~` inside a Korean text ended it early (16a4484, no test). Constructs,
    Coaxmetal and the Pillar of Skulls bled (33820dc). Encounters creatures had no blood materials (0445858).
12. **Fixes with no test at all.** a1d9008 (no End Turn on a confused party member's turn), 357e06f (world text off),
    16a4484 (Korean tilde).

One report is still unexplained: on Nexus a player could not get the zombie 1201 note's "Fold the upper right back
to the center" reply until they updated to 0.4.0. A look through the code found no mod change that hides a reply,
so the mod is not shown to be at fault, but nothing tests that our dialogue code leaves the engine's replies alone.

## Baseline on 2026-12-25

- Linux g++ build of the unit tests that compile there: **592 cases, 0 failures** (8 test files left out, above).
- `pytest tests/tools` without the game: 75 passed, 25 skipped, 14 failed and 8 errors, all from a missing game
  folder, `Torment.exe` or reference dumps.
- In-game: 207 Lua tests plus the scenario drivers. Each has its run line in its own header; there is no list of
  them, no runner for a group, and no record of when each last passed.

## P0: make the tests that exist run on every change

These catch the most past bugs for the least work, because the tests mostly exist already.

| # | Add | Layer | Protects | Would have caught |
|---|---|---|---|---|
| 1 | **Done 2026-12-25.** A `ci.yml` workflow on every push to main and every branch: the release job's Configure/Build (VS 2022 runner, `-T v142`), `pstf_tests.exe`, `pst_forever_config` built, no packaging | CI | Every MSVC-only compile error, every unit failure, within minutes of the push instead of at the user's next build | 26c624d (C2026), the `<intrin.h>` miss, any of the "pushed without a Windows build" days |
| 2 | **Done 2026-12-25.** The codegen guard (`test_dll_codegen.py`) in that same job, on the built DLL | CI | Writes to address 0 from folded engine addresses | The 0.1.9 crash (55bbd9f, docs/CRASH_SCRATCH_MOVD.md) |
| 3 | **Done 2026-12-25** (list in `tests/tools/quick.txt`). `check.ps1` runs the no-game pytest checks after the unit step (string literals, lang, changelog, codegen guard, website, container sounds, voice sets) | tool | The same checks on the user's PC, where the game is | 26c624d would have been caught by the check that was added for it, on the next local build |
| 4 | **Done 2026-12-25** (`tests/tools/needs.py`, packages in `tests/tools/requirements.txt`). Game-dependent tool tests skip cleanly: one `conftest.py` fixture or marker (`needs_game`, `needs_exe`, `needs_re_dumps`) used by `test_ieres`, `test_re_index`, `test_anim_lights`, `test_bar_mos`, `test_cast_chants`, `test_chargen_ui`, `test_swarm_scan` and the 8 files that fail at import | tool | A run with no game is green, so a red means something | The "unrelated failures" noted in the Ice Knife, class-text and container-sound sessions |
| 5 | **Done 2026-12-25** (CMakeLists.txt non-MSVC path, CI job `linux`). A committed Linux unit build: a CMake path for non-MSVC compilers (flags behind `if(MSVC)`, the Win32-only sources out) or `tools/linux_tests.sh`, plus an `ubuntu-latest` job running it | CI | The same unit set in every cloud session, no hand-picked subset that dies with the container | Every session that said "a subset of the unit tests passes on Linux" |
| 6 | **Half done 2026-12-25:** `test_sprite_depth`, `test_occlusion`, `test_lua_locate` and `test_gameres` build on Linux now (611 cases there); `test_options_panel`, `test_install_check`, `test_hires` and `test_text_voice` still need Win32 file reads moved behind the adapter. Make the 8 Linux-skipped test files build: `gameres.cpp` opens `std::wstring` paths with `std::ifstream` (use `std::filesystem::path`), `frame_reader.cpp` includes `windows.h` for file reads (move them behind the adapter), `gl_world.h` needs GL types for the tests that include it | unit | Occlusion, sprite depth, HD frame and install-check logic run in the cloud too | Issue #2/#3 review fixes were in `occlusion.cpp` and could only be checked on the user's PC |
| 7 | **Done 2026-12-25** (`test_line_endings.py`: everything stored LF, eol rules kept; the tool tests run on a CRLF and an LF checkout). A tool test that every file a test compares byte for byte has a `.gitattributes` eol rule, or that the test normalises line endings | tool | Tests that pass on one OS and fail on the other | cbaf394, the `CONTAINR.2DA` Linux failure |
| 8 | **Test part done 2026-12-25:** `test_gl_caps.cpp` and the `half` rename are on main (the scan also reads the wall-mask shaders now); the branch's Wine zlib and GLSL 1.20 changes are still only on the branch. Decide on `fix/mac-wine-hd-crash`: merge it (its `test_gl_caps.cpp` checks shaders for reserved words) or move the test and the `half` rename to main on their own | unit | Strict GL drivers (Mac, some Linux/Wine) refusing our shaders | The Mac/Wine report; main still has `half` |

## P1: tests for the classes of bug that came back

| # | Add | Layer | Protects | Would have caught |
|---|---|---|---|---|
| 9 | **Menu transform scope test.** For every UI.MENU transform (pick_party, tbc HUD, dlgroll lists, locks, rolls, options, reveal menu, chargen, mp menus, bio picture, menu title), run it on a fixture with other menus before and after its target, and assert the text outside the target menus is byte for byte unchanged | unit | Edits that leak into neighbouring menus | 23c7c77 (End Turn on the round menu), the Book of Torment list matching |
| 10 | **Real UI.MENU transform run.** On the user's PC, run every transform over the installed UI.MENU, and over copies with Book of Torment and Hidden Gameplay Options installed: it parses, each transform reports 0 skipped, and the scope check from 9 holds | tool (game) | Transforms against the real file, which is not in git | The 0.2.9 Book of Torment clash, the "HUD missing with one install order" report |
| 11 | **HUD layout, no overlaps.** A pure function that returns the rectangles of End Turn, the round menu, the combat mode button, the Quickloot bar, the magnifier, the formations bar, the hotbar and the turn order strip; test it at 1024x768 to 3840x2160, Scale UI on and off, classic and BG3 layouts, party of 6, 7 and 8, Quickloot open and closed: nothing overlaps and everything is on screen | unit | Every future HUD move | 15f91da, f9a9155, 5a9aea0, c165082, c30d30b, 23c7c77 |
| 12 | **Off is vanilla, for every live key.** A unit pattern per module with a live setter: turn on, use, turn off, and assert no state of ours is left (shown hints, forced sizes, hook-written values); in game, extend `options_audit.lua` to take a probe snapshot with the key off before and after a fight with it on, and compare | unit + in-game | The rule that off means the game as shipped | 4203c2c ('Empty' stuck), 357e06f (world text off forced size 10) |
| 13 | **GL enum and state guard.** A static check that no raw hex GL enum appears in `src/` outside one header of named constants, and that every `GetIntegerv` reads a `*_BINDING` name; a unit test with a recording fake GL that every pass leaves bindings, blend, depth test and active texture as it found them | tool + unit | Wrong-enum queries and state left behind for the engine | The 0x8CA9/0x8CAA mix-ups in the issue #2/#3 reviews, 5fe214f (GL state restores) |
| 14 | **Shader compile check.** Compile every GLSL string in `src/` with `glslangValidator` as GLSL 1.30 and as strict 1.20, in the Linux CI job | CI | Shaders refused by strict or old drivers | The `half` reserved word, the Mac 2.1 context |
| 15 | **Occlusion scenes.** One in-game test per pass drawn after the world (statusfx particles, gore air and glow, lighting bloom and self-lit capture, contact and key shadows, spell area preview, combat text, the Block shell): a fixed save with a creature in front of the effect's owner and one behind a wall, then pixel samples through `shot_diff.py`; plus a rule that a new composite pass is added to it | in-game | Z-order for every late pass, including new ones | Issues #2, #3 and its follow-up, 421056f, 3c325e0, 57d3bf3 |
| 16 | **Every creature gets a shadow and the right blood.** A tool test over the installed game's animation ids (Encounters' new ones included): each has a depth file or takes the contact-shadow fallback, and each has a gore material, with constructs and other solid creatures marked as not bleeding | tool (game) | New creatures from other mods and new HD batches | Issue #5, 0445858, 33820dc |
| 17 | **Control states and the turn UI.** A unit table over panic, confusion, berserk, charm, helpless, sleep and stun, for a party member and for an enemy: are controls shown, is End Turn shown, when does the turn end | unit | Turn control for every condition, not just the reported ones | Issue #4, a1d9008 (shipped with no test) |
| 18 | **Multiplayer stays in step.** Feed the same seed and the same inputs to two `tbc_sim` instances and assert the same turn order, rolls and HP every round; round-trip and fuzz the turn, roll and party packets (truncated, repeated, out of order) | unit | Shared turns, shared dice and effects between players | Guards 8bfa816, 5a5bc5d and the follow-ups in 31be46f and 586427e, which came with chargen tests but no sync tests |
| 19 | **Multiplayer M7 and M8.** Run the two-window helper for M7 (dialogue votes) and M8 (every module on: HD art, lighting, gore, smooth, roll panels; no desync, no crash) | in-game | The parts of the plan's test list that have not run yet | Nothing yet; M2-M6 passed on 2026-12-23 |
| 20 | **Dialogue replies are left alone.** A property test that the dlgroll transform and the party `player_series` rewrite never drop, reorder or hide an engine reply row, over random reply lists; an in-game walk through the DN1201 fold puzzle with rolls on | unit + in-game | Story-critical replies | The zombie 1201 report (unexplained) |
| 21 | **Translation text rules.** For every `strings.tra`: no `~` inside a value, the same `{0}`/`{1}` placeholders as English, and a width check for keys shown in the in-game panel (it guesses width from byte length, so non-Latin text can be cut) | tool | All ten translations | 16a4484 (Korean tilde) |
| 22 | **Upgrade from the last release.** Unpack the previous release zip into a fake game folder, then the new one through the updater's `SafeInstallPath` rules: stale files go (`override\CONTAINR.2DA` from 0.2.8-0.3.0), the player's `pst_forever.ini` stays, the `.old` exe is cleaned up | tool | Players who update instead of installing fresh | aa238a6 (ini shipped in the zip), the old `CONTAINR.2DA` copy (16b1121) |
| 23 | **In-game suite runner.** A manifest (`tests/ingame/suite.tsv`: file, save, env, until, timeout, tier) and `tools\suite.ps1 -Tier smoke|nightly|release` that runs a tier under the game lock and prints one line per test; the release checklist runs `smoke` and `nightly` | in-game | The 207 in-game tests keep passing after the fix that added them | Regressions that a test already covered but nobody re-ran: today a test runs once, the day it is written |

## P2: worth adding once P0 and P1 are in

| # | Add | Layer | Protects | Would have caught |
|---|---|---|---|---|
| 24 | Hook manifest checks: no two patch sites in `symbols.h` overlap unless declared, every symbol has its evidence line, every `kOff*` is used | unit | `symbols.h` changed 39 times this month | Nothing seen yet; the unused `kOffCTextFont` in the 47c5267 review |
| 25 | A property test for smooth motion: for any walk end state, a creature that has stopped is drawn exactly at its game position, and a walking one never more than one step from it | unit | Draw position during and after walks | 4d345c7 (the 1-2 px hop after a walk) |
| 26 | Fault injection on every tick handler (`PSTF_FAULT`), not only tbc: the module turns off cleanly and leaves no held state | in-game | Crashes turning into stuck games | S179 (a faulted tbc tick kept every combatant held), 95719a0 |
| 27 | Re-run the all-spells turn-based suite (`tbc_spells_all.lua`, last full run 2026-11-25) in the `nightly` tier, with every turn ending within a set number of ticks; finish Speak with Dead with a real click-cast | in-game | Spells after a month of turn-based changes | 17c0844 (Conflagration froze), issue #6 (Ice Knife lingered) |
| 28 | HD memory budget: unit test of `cache_mb` Auto for 8, 16 and 32 GB machines with every HD pack on, and a Wine/Mac case that loads no HD creatures | unit | Players on smaller machines | 1b85570 (the game closed on 16 GB laptops), the Mac/Wine report |
| 29 | Save and load round trip with every module on, including a made character (level 3, thief points, spells) and an 8-member party, loaded twice and compared | in-game | Saves from the newest features | Extends `chargen_save.lua` and `party8_load.lua` |
| 30 | Character maker numbers against the game's own tables: XP for level 3, HP, THAC0, saves, thief points and spell counts per class from XPLEVEL and the other 2DAs; fix or remove the screen-size test that one session found already failing | tool (game) | The level 3 start | The "already failing" `test_chargen_ui` case in the class-text session |
| 31 | Replace source-string tests (a test that greps our own source for a line) with tests of behaviour, starting with the HUD placement ones | unit | Tests that pass while the behaviour is wrong | The 15f91da review noted its test was a source match |
| 32 | A release gate in `release.yml`: refuse the tag if the `smoke` tier's last recorded pass is older than the tagged commit | CI | Releases with in-game tests not re-run | Depends on 23 |

## Order of work

1. Rows 1-4 together: one CI file and small test-harness changes. After that, every later row is checked on push. Done 2026-12-25 (CI: `.github/workflows/ci.yml`).
2. Rows 5-8: the Linux build and the stranded branch. Done 2026-12-25 but for half of row 6 and the branch's own changes.
3. Rows 9, 11, 12, 17: pure unit tests for the menu, HUD, toggle and turn-control classes.
4. Row 23, then rows 15, 19, 20 and 27 as its first tiers.
5. The rest as the areas change.
