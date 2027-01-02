# CLAUDE.md

Guidance for Claude Code in this repository.

## What this is

`pst_forever`: a native hook DLL (plus a `version.dll` proxy loader) that extends **Planescape: Torment:
Enhanced Edition** in place. Modules: turn-based combat, upscaled areas/sprites, dynamic lighting + depth,
examine voice-over, 9-member party, dev/test tooling. Architecture: `docs/ARCHITECTURE.md`.
Turn-based plan: `TURN_BASED_COMBAT_EXTENSION_PLAN.md`. Lighting/VFX plan: `docs/VISUALS_PLAN.md`.

Rule for every feature: **loose on presentation, exact on anything a script, dialogue, item or spell can
observe.** Use the engine's own rules; never write a parallel rules engine.

## Target (only this build)

- Game: `C:\GOG Games\Planescape Torment - Enhanced Edition` (GOG **3.2.2.0**). Deploying and testing there is fine.
  `linux\Torment` there is the same release's Linux binary (not stripped): our named reference.
- `Torment.exe`: **x64**, base `0x140000000`, no ASLR, no RTTI/PDB, SHA-256 `99ae1586â€¦a3c5`. The DLL is x64.
  If the game updates again, everything in `resources/re/` is stale: re-fingerprint and re-run `tools/re_pipeline.sh`.
- PST-UB-Reloaded is installed (WeiDU). Don't uninstall mods without asking.

## Reverse engineering: search, don't read

- **`python -P tools/re.py <cmd>`** is the way into the dumps (`-P`: the script name shadows stdlib `re`) (SQLite index `resources/re/index.sqlite`;
  rebuild with `python tools/re.py build` after any dump change):
  - `find REGEX` names in both binaries with the Linuxâ†”Windows mapping
  - `code NAME [--win] [--lines A-B]` pseudocode (Linux is named; `--win` is the hook target)
  - `xref NAME [--win]` callers/callees Â· `str TEXT` strings + users Â· `grep REGEX [--win]` over all pseudocode
  - `asm NAME [--lin] [--lines A-B]` disassembly + IDA prototype (Windows by default: hook prologues)
  - `data REGEX [--win]` who reads/writes a global Â· `data FUNC --uses [--win]` globals a function touches
  - `addr NAME` Windows VA/RVA/bytes/unique signature (for the symbol manifest)
- `python -I tools/vtable.py lin CLASS | win VA [N]`: vtable slots with names (Linux) / ported names (Windows).
- `python -I tools/exe_bytes.py VA N [--rel32|--u32]`: raw bytes of the on-disk exe at any VA (code or
  `.data`), as C++ array, with rel32/RIP target or dword value. Use it for every manifest entry.
- The dumps are complete (every function: pseudocode, disassembly, calls, data refs, prototype; proof in
  `resources/re/*/dump/verify.json`, asserted by the tests). Don't open IDA for lookups; use `re.py`.
  Never open `all_Torment.c`/`.asm` (tens of MB) or list `dec_all/` directly.
- Logic comes from the **Linux** pseudocode (`resources/re/lin`, real names, same 3.2.2 release). Addresses and
  offsets come from the **Windows** side; both are x64 so offsets usually agree, but confirm in the Windows code.
- Ported names (`resources/re/win/dump/names_win.tsv`) are ~85â€“90% right. Confirm a function on both
  sides before hooking it. When you confirm or name one by hand, add it to `resources/re/win/manual_names.tsv`.
  Then `FROM=match bash tools/re_pipeline.sh` (match + both full dumps + index; machine time, run in the background).
  Third column there = the Linux address (static functions are `sub_*` there) or `-` (Linux has no such function).
  EEex's 345 run-time function labels are a second check: all agree but three (`docs/EEEX_PLAN.md` phase 5), and
  `test_eeex_audit.py` fails when a new one does not. The re-dump takes minutes, not hours, when the IDBs exist.
- IDA 9.1: `C:\Program Files\IDA Professional 9.1\idat.exe` (headless `-A -S"script.py"`); Hex-Rays works for x86 and x64.
- Other references: `resources/iesdp-gh-pages` (formats/opcodes/actions), `resources/ext/InfinityLoader`
  (Bubb's loader, design reference; its PST:EE header is 3.1.4 x86), `D:\gemrb` (previous GemRB fork; reference only).
- `resources/BG2-HD-Visual-Project` (git-ignored; https://github.com/Gaurox/BG2-HD-Visual-Project, MIT incl. its
  InfinityEngine-Enhancer fork: code may be ported with its notice): BG2EE HD maps/sprites/effects pipeline + renderer.
  Plan for our `hires` module: `docs/HIRES_PLAN.md` (hook map to our addresses, recipes, phases).
  Upstream InfinityEngine-Enhancer: `resources/InfinityEngine-Enhancer` (git-ignored, MIT); read its roadmap spec
  `docs/superpowers/specs/2026-06-10-graphics-enhancement-roadmap-design.md` before proposing a rendering feature.
- `resources/EEex-Torment-main` (git-ignored; https://github.com/sad0/EEex-Torment, credited in README): the EEex port
  for OUR exact Torment.exe (3.2.2.0 x64, same addresses). Facts only, no code (no license file). Read `docs/EEEX_FINDINGS.md` first (what it confirmed, engine facts, where both mods touch the
  same code), then its `AUDIT.md`, `PATTERNS.md` (821 labels with RVAs), `eeexlua/notes/*.md` (hook sites with
  registers), `bindings/in/Torment-v3.2.2.0.h` (struct layouts; unproven bytes are `_ptpad_<offset>`). Work it
  implies: `docs/EEEX_PLAN.md`. Compare with it: `python -I tools/eeex_audit.py layout STRUCT | offsets [--write] |
  addrs | names [--all] | compat [--patches FILE]`. `tests/tools/test_eeex_audit.py` fails on a `kOff*`/shared address nobody
  compared yet: look at its field, then `offsets --write` (`tools/eeex_offsets.tsv`). EEex-PSTEE CAN run on our build: coexistence is plan phase 3.

## Build, deploy, test

- Toolchain: MSVC 2019 BuildTools v142, CMake, `-G "Visual Studio 16 2019" -A x64`. The user PATH has a stray
  quote (Nsight entry) that breaks `vcvars64.bat`: build scripts must set a clean PATH before calling it.
- **Default loop: `tools\check.ps1`**: build, L0 unit tests, static hook verification against the on-disk
  `Torment.exe`, then the quick tool tests in `tests/tools/quick.txt` (string literal sizes, the address-0 codegen guard on that
  build, translations, changelog; skipped with a note when no Python has pytest). Prints only errors and the summary. `-Build DIR` = another build folder (a second session at work, or a
  slow D:); `deploy.ps1 -Build DIR` takes the binaries from there.
- Release zips: `pack_release.bat` (window) or `python -I tools/pack_release.py --version V [--only mod,lighting,areas,creatures,
  effects,portraits] [--no-build]` -> `build\package\V\*.zip` + `UPLOAD.txt` (what goes where). Every zip's layout = the game folder.
  `--check-install [--move-to DIR]` = files in the game's `pst_forever` that no zip brings. The mod zip alone = `tools\package.ps1
  [-Version V]` (same files as deploy). Lighting and HD art are on Nexus Mods only, never on GitHub. `.github/workflows/release.yml`: a pushed `v*` tag
  builds (VS 2022 runner), runs unit tests, packages and makes the GitHub release (notes = the tag's `## vX.Y.Z - DATE`
  section of `CHANGELOG.md` + `docs/RELEASE_INSTALL.md`, via `tools\release_notes.ps1 -Tag vX.Y.Z`; no section = the release
  fails; `tests/tools/test_changelog.py`). New version: add the section, commit, `git tag -a vX.Y.Z`, `git push origin main
  --follow-tags`; the zips of `pack_release.bat` are uploaded to Nexus Mods by hand.
  After asset zips are built: `tools\sync_assets.ps1 -Version V` imports them into the asset repo `E:\pst-ee-forever-assets` and pushes (GitHub rebuilds the 5 zips as a release); `docs/ASSET_REPO.md`.
- Nexus Mods uploads: `nexus_upload.bat` (window) or `python -I tools/nexus_upload.py [NAME ..] [--prepare|--upload]` (neither = only says what is out of date; `--prepare` rebuilds old zips with the asset repo's tools and downloads new builds): both mods' builds
  from their newest GitHub release, the art zips from the asset repo's `dist`. Rows `tools/nexus_files.py`; key, file IDs and zip paths only in `.env` (names in `.env.sample`), never in git.
  An upload is public at once: only when the user says so. `tools/nexus_notes.json` = very short description of each file's next version (at most 255 characters). `tools/nexus_uploaded.json` = the art each file was last uploaded with (commit it). Test `tests/tools/test_nexus_upload.py`.
- Packed data (`.HDS`, `.HDM`, `.DEP`, the lighting maps `height/normal/ao.bin`) is zstd level 19, written by `tools/packing.py`
  (`pack`/`unpack`), read by `src/core/unpack.*` (zlib and unpacked files still work), decoder `third_party/zstd`. Repack old files:
  `python -I tools/packing.py [PATH ..]` (compares each with the old one first, keeps dates). `.PVRZ` stays zlib: the engine reads it.
- `tools\deploy.ps1` copies `version.dll`, `pst_forever.dll`, `pst_forever_config.exe` and `pst_forever\` into the game folder (closes the game first).
- Options window `pst_forever_config.exe` (`src/config_tool/`): one custom-painted GDI+ canvas (`ui.cpp`), model in `config_model.*` (ini + Baldur.lua
  rows, install probes, `config_tool.ini` for the window's own theme/first-run flag), CLI and entry in `main.cpp`. What it shows is the catalog
  `src/core/options_catalog.*` (pure; categories, featured options with blurb, formatted `details` ("- " bullets, "# " headings), preview media
  name, needs, sample sounds, slider keys, sub switches `subs`; every ini key it does not claim becomes a row in the Advanced part at the end of
  its page (`AdvancedCategory`; testing keys like `tbc.auto_party` and `[dev]` go to the Advanced page) with a plain label and explanation from
  `RowInfos()`, the ini comment behind "Technical note"; `test_options_catalog.cpp` fails on an id that is not in the shipped ini or a row with
  no `RowInfo`). The shipped
  `data/pst_forever.ini` is still the schema (defaults, the comment above a key = its details text; 0/1 defaults are switches except the `kNotBool`
  keys in ini_doc.cpp: add a new numeric key with a 0/1 default there). New option: add the key to the ini, a `Feature` row to the catalog
  or a `RowInfo` (and a `Dependencies()` row if it does nothing without another key: both windows grey it with "Requires X"), media if it has any. Presets on the Start page of both windows (Vanilla, Vanilla with enhanced graphics, Recommended): `src/core/presets.*`
  (every ini key is in a group: graphics, sound, interface, text, gameplay, or kept as it is; unit `test_presets.cpp` fails on a key with
  no group, so a new key in a new section needs a `kSectionGroup` row, a key that belongs elsewhere a `kKeyGroup` row; a number that acts with
  every switch off needs its vanilla value in `kVanillaNumbers`). Badges say what we suggest, not the switch's state: Recommended / Optional / Not recommended
  (`Rec`, from the shipped default unless the row says otherwise; `BadgeFor`; Baldur.lua rows: `kLuaOptions` in
  config_model.cpp, Disable Cosmetic Attacks + Always Run = 1, WASD keymap staged by `g_wasd_want`). Previews: `data/config_media/` ->
  `<game>\pst_forever\config_media` (deploy, mod zip): `tools\record_config_media.ps1` records the footage (helpers `tests\ingame\cfg_hold.lua`,
  `cfg_ab.lua`, fog and haze `cfg_air.lua`: no prefix = a survey of ten places), `python -I tools/make_config_media.py` cuts it (1280x720, plus `NAME_card.mp4` 480x270 for the cards; `--cards`); playback cost:
  `pst_forever_config.exe --page combat --bench OUT.txt` (decode/paint ms, frames per clip, thread busy %); clip checks
  `tests/tools/test_config_media.py` (no stray last frame, every clip has its card copy); HD effects compare = one BAM frame
  from the files (`tools/hires/effect_compare.py`, venv python); record_config_media rows with `ini` must be shot rows (a
  clip row's game runs in record.ps1's job, which waits for the lock with_ini holds: a deadlock). Updates
  (`src/config_tool/updater.*`, pure `core/update_logic.*`, unit `test_update_logic.cpp`): GitHub latest release -> the
  mod zip `pst_forever-vX.Y.Z.zip`, SHA-256 from the asset digest, unpacked with System32 tar.exe (Linux: `pst_forever-linux-vX.Y.Z.7z`, unpacked by our own decoder `config_tool/linux/unpack_7z.*`
  over `third_party/lzma`, unit `tests/linux/test_unpack_7z.cpp`; package.sh needs 7-Zip), only `SafeInstallPath`
  files copied, what changed since the player's version from the release bodies (`ParseNotes`, `ParseNewerNotes`: up to the `---` line;
  short list in the band, all of it behind "What's new"; `--check-update` prints it), the running exe renamed `.old` (deleted at the next start); version = CMake `git describe` (`PSTF_VERSION`).
  Probes `--version`, `--check-update`, `--install-zip FILE --game DIR`, env `PSTF_FAKE_VERSION=v0.1.0` (pretend older: the
  band shows, also in `--shot`; `--open whats_new` = its "What's new" view) and `PSTF_UPDATE_AUTO=1` (clicks Update now: the full flow; use a scratch `--game` folder with
  a dummy Torment.exe); how, and what has no preview, in `docs/CONFIG_MEDIA.md`; mp4 is decoded by `media.cpp` (Media Foundation source reader). Icon `src/config_tool/app.ico` from
  `tools/make_config_icon.py`. The release zip has no ini: the DLL (embedded copy, `src/core/defaults.rc`) at start and the window
  write it if missing or add new keys to an old one, values kept (`IniForBuild`, old file `.bak`). A removed key goes in `kRetiredKeys`, a changed
  default gets a `RecChanges()` row (`src/core/rec_changes.*`: id, old value, one sentence why): players still on the old value see it once in both
  options windows ("Use it" / "Keep mine") and as one line in the game's message log; answers in config_tool.ini `rec_answered`/`rec_told`, unit
  `test_rec_changes.cpp`, in game `tests\ingame\rec_change.lua` (run line in its header; probe `PSTF_RecAnswers([answered, told])`). `kOldDefaults`
  (ini_doc.cpp `UpgradeValues`) switches without asking: only for values that must not stay (a crash). CLI: `--keymap`, `--upgrade` (deploy runs it),
  `--set S.K=V`, `--lua S/K=V`, `--lua-path FILE` (Baldur.lua picked by hand, kept in config_tool.ini; window button Find Baldur.lua; search order incl. Proton/Wine prefixes in pure `core/lua_locate.h`, unit `test_lua_locate.cpp`), `--where-lua`, `--game DIR`, `--check` (install warnings, exit 5 if any), `--shot FILE.bmp [--page ID] [--theme light|dark]
  [--scroll PX] [--search TEXT] [--open FEATURE] [--adv] [--click X,Y]` (picture of the window, `--open` = that feature's details view,
  `--adv` = Advanced parts open, `--click` = a click first, e.g. on the scrollbar track: pages start, combat, gameplay, hd, light, atmosphere, fx, motion, rolls, party, mp, sound, audio (= Voice), game, advanced). GUI
  subsystem: run it with `Start-Process -Wait -PassThru` for the exit code (`cmd /c` does not wait). Look at it with `--shot`, then convert the BMP
  (`PIL`) and read it. Install warnings (`src/core/install_check.*`: wrong Torment.exe by SHA-256, the 32-bit build, lighting on with no
  `assets\lighting\<WED>\lights.txt`) show at the top of every page; unit `test_install_check.cpp`. A user may have the window open: deploy cannot
  overwrite the exe then, test the `build\Release` copy with `--game`.
- Start choice (`[menu] start_choice`, pure `core/start_choice.*`, unit `test_start_choice.cpp` and `test_ini_doc.cpp`): on a fresh install
  `AskStartChoice` (core/config.cpp, called by PSTF_Init / the Linux Start before the modules install, because turn-based combat and the party
  only switch at startup) runs `pst_forever_config --start-choice` (`plat::RunOptionsWindowAndWait`) and waits: two cards (Vanilla with enhanced
  graphics / Recommended, `StartChoiceValues` = the preset plus every `[party]` key by the bigger-party switch), Start the game / I'll configure it myself
  (the same process becomes the full window; the game waits for it). The window saves start_choice=0; closing it answers too; if the ini still
  says 1 afterwards (window missing or failed) the DLL writes 0. An older ini gets 0 when it is updated (`kAnsweredForOldIni` in ini_doc.cpp
  `UpgradeValues`), so players who had the mod never see it; a preset picked in the options window answers it too. Never with `PSTF_AUTOLOAD` or
  `[dev] autoload`; env `PSTF_START_CHOICE=0` never, `=1` always. Picture: `pst_forever_config --start-choice --shot F.bmp [--click X,Y]`
  (a click on Start the game saves and ends the run). Log `start choice:`.
- **`tools\launch.ps1 [-Save PREFIX] [-Lua FILE] [-Close]`**: starts the game straight into a save (newest by default)
  and runs FILE in the engine's Lua state once the world is up; prints our log lines; exit 0 = loaded and the
  script raised no error. ~3 s to a loaded save. Smoke test: `tools\launch.ps1 -Lua tests\ingame\smoke.lua -Close`.
  **Test with everything on, like the player's game** (user's rule): all HD art as the ini has it, and movies on. `-NoHires` (env
  `PSTF_HIRES=0`) is only for finding out whether a bug comes from the HD art. Keep `Disable Movies` = 0 in Baldur.lua: the autoload
  skips the intro movies by itself (`engine::InstallMovieSkip`, log `movie: RES skipped|asked for`), all later ones play in full.
  **Several sessions share one game**: launch/deploy/with_ini/with_option take the lock in `tools\game_lock.ps1` and wait
  for each other (`game lock: ... waiting`). A run that ended early: launch.ps1 prints `the game closed by itself` and the last
  `dev: screen` line, which carries the age of the last real keyboard/mouse input (`a person did this?` = someone was in the menus).
  How: sets Baldur.lua `Last Save PST`, env `PSTF_AUTOLOAD=1`/`PSTF_RUN_LUA`, the `dev` module presses Continue.
  Baldur.lua on this machine has `Cheats=1` (console) and `Disable Movies=0` (1 skips ALL movies, the five spell movies too);
  backup of the original in `build\backup\`.
- `python tools\pstf.py CMD` queries a running game over the dev pipe (`lua`, `actors`, `actor ID`, `hooks`, `shot`).
- MSVC takes at most 16380 characters in one string literal (C2026) and 65535 bytes in joined ones (C1091); g++ has no limit, so a long
  Lua or menu text that passes the unit tests on Linux can still fail the Windows build. Split it into several `m += R"LUA(..)LUA";`
  pieces (a newline at the end of each); `tests/tools/test_string_literals.py` checks every source file.
- CI (`.github/workflows/ci.yml`): every push and pull request builds on Windows with `-T v142`, runs `pstf_tests` and all of
  `tests/tools` (packages: `tests/tools/requirements.txt`). A tool test that needs something outside the repo says so with
  `tests/tools/needs.py` (`needs.game`, `needs.re_dumps`, `needs.skip_module_without_game()`) or its own skipif, so a machine
  without it skips instead of failing; a new test that reads the game must too. Plan for more: `docs/TEST_GAPS.md`.
  A second CI job builds and runs the unit tests on Linux (g++) and runs the tool tests on an LF checkout. Same build in a cloud
  session: `cmake -S . -B build-linux && cmake --build build-linux -j && build-linux/pstf_tests` (CMakeLists.txt leaves out the
  Win32 file readers and the four test files that use them: options_panel, install_check, hires, text_voice). A new test file goes
  into `PSTF_TEST_SRC`; one that needs Win32 also into the Linux REMOVE_ITEM list. Shader text: `test_gl_caps.cpp` refuses a
  shader that is not `#version 130` or names something with a word GLSL reserves (`half` was one: strict drivers refuse it).
- **Native Linux game** (`docs/LINUX_PORT.md`): `libpst_forever.so` from the same sources and with every module (`PSTF_GAME_SRC`), options window too.
  Windows calls go through `src/platform/platform.h` (never `windows.h` in shared code); Linux addresses = `tools/linux_symbols.tsv` ->
  `python -I tools/linux_symbols.py [--check]` -> `src/engine/symbols_linux.h` (generated). A change in a file of `PSTF_GAME_SRC` (CMakeLists.txt)
  must build on both, and a new hook or offset needs a row there too (what differs: "A new hook or offset" in that doc). Big party patches:
  `python -P tools/party_sites_linux.py [--check]` from `tools/party_patches_linux.tsv` (pip: capstone, keystone-engine). Tests: `build-linux/pstf_linux_tests` (fake game), `tests/tools/test_linux_*.py`, `test_party_sites_linux.py` (`tools/linux/pytest_wsl.sh BUILD_DIR`), real game in WSL:
  the in-game tests `python3 tests/linux/ingame.py GAME HOME [--jobs 2] [--only REGEX]` (they read the run lines in the tests' headers; `--only` matches `name.lua`),
  two windows `$env:PSTF_MP_LINUX='1'` before `tools\mp\test_*.ps1`,
  `tests/linux/game_voice.sh GAME HOME [0]` (0 = the toggle check), `tools/linux/{deploy,launch,package}.sh`, clips `tools/linux/make_clips.py`. From Git Bash pipe `wsl .. | cat`, else its
  output lands out of order; the game under WSL needs `GALLIUM_DRIVER=d3d12`. Engine fact: Mesa reads GL_FRONT back black (`plat::kGlShownBuffer`).
  The Linux game's own crashes (an endless loop: joining a game, Bandages on the inventory screen; a 4-byte copy into 2) are repaired in `src/engine/engine_fixes.cpp`, always, log `engine: the Linux game's own faults: ..`. There too, for
  both games: a new body's unset number of action sounds (crash Torment+450B94 after a Customize), test `tests\ingame\action_sounds.lua` (run line in its header;
  prefix `pstfSoundsOff = true` = the crash), probe `PSTF_ActionSounds([on[, id, count, frame]])` -> on, caught.
  Engine fact: the Linux `DrawFlush` with nothing queued spoils the shader of the next plain fill (white squares), so flush through `EngineFlushBatch`;
  probe `PSTF_FlushGuard([on])` -> empty flushes, spoiled (0 = the A/B), test `tests\ingame\flush_guard.lua`. Tools in WSL: gdb, apitrace, xvfb, xdotool, libcairo2-dev, libpango1.0-dev, libx11-dev.
- RE tooling guards: `python -m pytest tests/tools -q` (exe hashes, dump completeness, key mappings). The inventory counts are PST:EE +
  PST-UB; with another content mod in WeiDU.log (`tests/tools/installed_mods.py`) they only must not shrink.
- RE pipeline: `bash tools/re_pipeline.sh` (see `docs/ARCHITECTURE.md` Â§2); ~2.5 h, run in the background.
- Exist now: `check.ps1`, `deploy.ps1` (`-Remove` = back to vanilla), `launch.ps1`. Not yet: `pstf.py` (pipe).
- **Turn-based fight test**: `tools\launch.ps1 -Lua tests\ingame\tbc_fight.lua -Env @{PSTF_TBC_AUTOPARTY='1'} -Until 'tbc: fight 1 over' -Close`
  (exit 0 = a full fight ran; `tbc:` log lines carry turns, reasons and HP). Screenshots of the running game:
  add `PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='5000'` to `-Env` (half-size BMPs from the game's own GL frame;
  create the directory first â€” the log says `shot <path> cannot write` when it is missing).
- Symbol manifest is compiled in: `src/engine/symbols.h` (shared by the DLL and `pstf_verify`). Unit tests use
  `tests/unit/mini_test.h` (no doctest dependency).
- Runtime log: `<game>\pst_forever\logs\pst_forever.log` (hook status, every examine line played).

## Crashes and debugging

- Installing tools is allowed (debuggers, analyzers, Python packages): ask nothing, note them here.
  Installed: WinDbg + `cdb` (`winget install Microsoft.WinDbg`; `%LOCALAPPDATA%\Microsoft\WindowsApps\cdbX64.exe`).
  Also ffmpeg (`C:\ffmpeg\bin`, Gyan full build) and gifski 1.34 (copied there from the GitHub release; winget's MSI hangs).
  g++ and CMake are in WSL's Ubuntu (`wsl -d Ubuntu -u root`): the Linux CI build runs there; build in `/var/tmp`, its `/tmp` is wiped.
  PyAudioWPatch (`python -m pip install --user PyAudioWPatch`; run `tools/audio_loop.py` with `python -P`, not `-I`: user site).
- README media: `tools\record.ps1 -Out build\rec\X.mp4 -Width 1920 -Launch @{Save=..; Lua=..; Env=@{..}; Until=..}` records the
  screen with ffmpeg ddagrab while launch.ps1 runs (ffmpeg starts at `autoload: world ready`: the full-screen switch kills
  Desktop Duplication before that). It records the game sound too (`tools/audio_loop.py`, WASAPI loopback of the default
  output; synced by the wall clock of the first sample vs the first frame, log `record: audio offset N ms`; `-NoAudio` = video
  only). `AcquireNextFrame failed: 887a0026` at the end is the game closing, not a cut. Each recording also writes
  `<name>.events.txt` (lua notes / voice lines at their second in the video: use it for cut points). `-Clicks -DrawMouse`:
  a log line `showcase_click: DX,DY` (px from the screen centre) glides the real mouse there and clicks (probe `PSTF_CenterAt(x,y)`).
  YouTube Shorts (rules & links in [docs/SHORTS.md](docs/SHORTS.md)): `tools\showcase\record_short.ps1 [-Only hammer,spells,moves,blood,dice,voice,party8]` records each clip
  alone (game music 0 while recording, put back after) to `build\rec\short\`; `python -I tools/showcase/make_short.py
  [--preview]` cuts `short.mp4` (1080x1920 60 fps; SEGMENTS table = clip, times, crop focus, titles, volumes; music
  `sounds/planescape main title ambient guitar lofi.mp3`). BG3 Short ("What if PST's combat was like BG3?"): `tools\showcase\record_bg3.ps1 [-Only melee,moves,spells,party8,hezobol,thorn]` -> `build\rec\bg3\<clip>.mp4`; mouse clips play the party with the REAL mouse (`tools/showcase/bg3_lib.lua`: step-queue director, the engine Lua has no coroutines; `showcase_mouse: move|click|rclick c|s|u X,Y [MS] [W,H]` log lines -> `tools/human_mouse.cs` arcs/overshoot/tremor in record.ps1 -Clicks; the engine mouse space is smaller than the desktop, aim with probe `PSTF_CursorWorld()` -> world x,y, engine mouse x,y, picked id); caster clips = scenarios S08/S05 delayed 420 ticks. `python -I tools/showcase/make_bg3.py [--preview] [--music FILE]` cuts `bg3_short.mp4` (music Sewer Battle from 0:50, not in git).
  Spell area preview Short: `tools\showcase\record_area.ps1 [-Dry]` (save 990, `area_clip.lua`: aimed by `PSTF_SpellAreaAim`, no mouse) ->
  `python -I tools/showcase/make_area.py [--music FILE]` -> `build\rec\area\area_short.mp4` (credits BG2RadarOverlay; music `build/music/music4.mp3`).
  4-minute 1920x1080 combat montage: `tools\showcase\record_bg3.ps1 -OutDir build\rec\montage` (all 11 clips, ~50 min) then
  `python -I tools/showcase/make_montage.py [--preview]` -> `build\rec\montage\montage.mp4` (SEGMENTS = chapters top right;
  music Sewer Battle then the game's BT5 battle theme from its ACMs; spells.mp4 went black after ~122 s: the Conflagration bug, fixed 2026-12-23). Discord/NVIDIA overlay toasts show for ~15 s after launch: the scenarios in
  `tools\showcase\` wait that long. `python -I tools/readme_gifs.py [--only X.gif]` cuts docs/media GIFs (clip times in
  its table), `tools/readme_media.py` the stills. Blood clip: set `[tbc] start_radius=0`/`join_radius=0` while recording (real-time melee).
  Feature video (about 6.5 minutes, 2560x1440): `tools\showcase\record_showcase.ps1 [-Only a,b] [-Dry] [-List]` -> `build\rec\showcase\<clip>.mp4`
  (turn-based on, left portraits, full screen, music 0; ini and Baldur.lua put back at the end), then `python -I tools/showcase/make_showcase.py
  [--preview|--times]` (rows in `showcase_cut.py`, cut by the clips' `title X` notes, so a re-recorded clip needs no new times;
  `vs:A:B:MARKA:MARKB[:SPEED]` = two halves with a line, original | with the mod, SPEED 0.3 = slow motion). An `Orig = $true` clip is filmed with everything
  that changes the picture off (`Set-Original`): every comparison's original half needs it (user's rule: old art, no lighting, no in-between frames). Clip `skeleton` = the Dead Nations'
  Riddling Skeleton with a real roll, filmed again until it wins.
  While record.ps1 runs, `build\tmp\recording\<PID>` exists: the user's task sound hook (`~/.claude/wc3_play.ps1`) stays silent then.
- The engine writes a full minidump per crash to `Documents\Infinity Engine - Enhanced Edition\crash\dump.3.2.2.0.NNNN.dmp`.
  First step on any crash report: `tools\dbg.ps1` (newest dump; `-Dump FILE`, `-Extra "cdb cmds"`): exception, registers,
  faulting code, stack with `pst_forever.pdb` names. `python -I tools/crash.py [DUMP] [--all]` (or `--va RVA ...` for the addresses in our log's CRASH block) names Torment.exe frames
  from our RE names (cdb has no symbols for the exe) and needs no debugger.
- Our own log gets a `CRASH (first chance) ...` block (module+RVA, registers, code pointers on the stack) from the
  vectored handler in `src/core/crashlog.cpp`. Every tick handler and the world overlay run under SEH (`GuardedCall`):
  a fault there logs `faulted` and turns that feature off instead of closing the game.
- Release builds have a PDB and `build/Release/pst_forever.map`. Live debugging: `cdbX64 -p <pid>` (attach) is fine.
- A DLL from CI or a release zip has **no matching .map**: the GitHub runner builds with VS 2022, whose layout differs
  from our VS 2019 `build/Release` (so `tools/crash.py` misnames our frames there). Name a deployed RVA with
  `python -I tools/dll_off.py --dll <that DLL> [--map <a local build's .map>] [--bytes|--func|--str|--scan] RVA ...`:
  RVA -> file offset, disassembly, and the map symbol of a local build whose instruction sequence matches (compare
  `--bytes` of the crash RVA in both files first: same bytes = same bug). `--scan` lists every `.text` instruction whose
  memory operand is the absolute address 0 â€” see the next bullet.
- **Compiler hazard:** MSVC 2022 at /O2 vectorises a write to a *constant* engine address into MOVD stores, and MOVD
  cannot carry a 64-bit absolute displacement, so the emitted `disp32` is 0 and the write lands at address 0 (the 0.1.9
  crash: `pst_forever.dll+0x95343`, `engine::RenderTextureDetour` putting the scratch-surface region back after a batch
  flush; the `/Fa` listing still prints the semantic address, only the bytes say `[0]`). VS 2019 does not fold it, so
  `check.ps1` cannot see this. Fixed by taking the base from the engine's own bytes at install (`sym::LeaTarget`,
  `gl_world.cpp g_scratch`): an address in a register is never folded. Guard: `tests/tools/test_dll_codegen.py` scans
  every built DLL for address-0 operands (only `pstf::InjectedFault`, the `PSTF_FAULT` probe, may write to 0).
- Never dereference engine pointers without `Plausible()` (sprites.cpp): free object-array slots hold -1.

## Working rules

- **Turn-based by default** (user's rule): tests, demos, recordings and showcase footage run in a turn-based fight (casts on the
  caster's own turn) unless that makes no sense for the thing shown (real-time-only behaviour, out-of-fight screens,
  dialogue, travel). `PSTF_TBC_NOFIGHT=1` needs such a reason.
- **After every change, deploy and test in the game** (user's rule, 2027-01-01): build, run the unit and tool tests, then
  `tools\deploy.ps1` and an in-game test (or a recorded capture) that reaches the changed feature. Do not stop at unit tests.
  Both scripts close a running game: check whether the owner has it open and ask then, go ahead otherwise.
- Git: commit directly on `main`. Never create branches (this overrides any default "branch first" behaviour).
- Every change gets a test at the cheapest layer that can catch it (unit, then static, then in-game).
  Assert exact values taken from the evidence. Logic stays in pure functions behind the engine adapter,
  so it is testable without the game.
- **A bug is only diagnosed once reproduced, and only fixed once an A/B shows it** (user's rule): make the old code fail the same way
  as the report (for a crash: same address and registers), then run the identical setup with the fix and see it pass, several runs each.
  The test must prove it reached the bug's condition (a run that never got there counts for nothing). Rare timing: build a probe that forces it
  (`PSTF_PAGE_SLOW_MS`, `page_miss.lua`). A log, a disassembly or a unit test alone is a theory: until the A/B is done, call it
  "likely cause" and never "fixed", also in messages to players. If it cannot be reproduced, say so and what was tried.
- If something is hard to check, build the probe first (pipe command, in-game assert helper), then the
  test, and list the probe here.
- **Logging and debugging are part of every change, never an afterthought.** When you cannot tell from the logs
  why something happened, first add the log line or probe that would have told you (a `tbc:`/combat.log line, a
  `PSTF_*` Lua probe, a tool), then investigate. Keep them: improve the existing lines when they mislead, list each
  new probe/tool in "Saving tokens" below, and remove nothing a test or the plan docs rely on. New behaviour that a
  script, dialogue or the player can observe gets a log line that names the creature and the reason.
- Offsets live only in `src/engine/`; each one cites its evidence (Linux function + Windows EA).
- Every hook goes through the symbol manifest with expected bytes. On a mismatch the module turns itself off; never crash the game.
- License GPL-2.0-or-later (`COPYING`): every new source file starts with `// SPDX-License-Identifier: GPL-2.0-or-later`.
  GemRB code may be ported (keep its copyright lines); EEex/InfinityLoader code may not (no license).
- **Every change works on Windows and on Linux** (user's rule): a feature or fix is done when both games have it. Shared code calls `plat::`, never
  `windows.h`; a new hook, offset or patch site gets its row in `tools/linux_symbols.tsv` in the same change (big party: `party_patches_linux.tsv`);
  a new data file goes into both packages (`tools/package.ps1`, `tools/linux/package.sh`). Before a commit: `check.ps1`, the Linux build with
  `pstf_tests` and `pstf_linux_tests`, `tests/tools/test_linux_symbols.py`. If it can't work on one of them, say so to the user and in `docs/LINUX_PORT.md`.
- New features get an ini toggle; with all toggles off the game must behave exactly like vanilla.
- **Every new or changed option shows in both options windows**: the external `pst_forever_config.exe` and the in-game
  panel (`[menu] ingame_options`) both build their pages from `src/core/options_catalog.*`, so add the ini key plus a
  `Feature` row or `RowInfo` there (not to one window). Then make it apply in game where feasible: a `RegisterLive(id, setter)`
  in the module's install, always, also when it is off at the start. The setter puts the hooks in the first time it is switched on
  (the installer once only: a second one finds changed bytes and fails), a flag decides after that; it calls `LiveFailed()` when
  they don't fit (the panel then says restart). No hook goes in while the setting is off (`alloff.lua`). UI.MENU is read once, so
  menus and Lua are added at the start whenever `menu.ingame_options` is on, with the part's flag off. The setter reads its
  sibling keys with `ConfigOnDisk()` (`Config()` = the values at the start). Run `tests\ingame\options_audit.lua` and `live_on.lua`
  (run lines in the options window bullet below).
- **A graphical option gets a preview** (user's rule): anything new or changed that a player can see (graphics, effects, HUD, animations) comes with
  its picture or clip in the same change: media in `data/config_media`, its row in `tools/record_config_media.ps1` and `tools/make_config_media.py`,
  `Preview` and media name in its `Feature` row. A before/after (`Compare`) when a still shows the difference, a clip when it is about movement.
  The left half is what the player gets with the option off; when that is not the original game, `PaintMedia` (ui.cpp) names it. No preview only
  where it makes no sense (nothing to see, or too small to see): then say so to the user and in "Not made" of `docs/CONFIG_MEDIA.md`.
- **Solid things never glow.** Some effect BAMs are objects, not light (Nordom's bolts, trap darts, blades, spikes, gears).
  `data/vfxglow.tsv` (glow 0) is the one list of them: anything that adds glow, bloom, light or soft edges to effects, at run
  time or baked into art, must read it. New solid BAM: add a row there with the reason, then rebuild its HD file
  (`effects.py build --force --only RES`). `SOLID` in `tools/hires/effects.py` is only for things that do light the scene but
  keep a crisp outline (ice spikes `S056ITRL`). BAMs not in `vfxemit.txt` (smoke, shadows) get no added glow.
  Before an HD batch, look over its BAMs for solid ones. Test: `python -m pytest tests/tools/test_hires_effects.py -q`.
- Designing graphics (icons, banners, panels, effects): when the user gives a reference (video, screenshot),
  download it (`yt-dlp` into `build\ref\`), pull frames every 0.1-0.2 s (and 30 fps around the key moments) with
  `ffmpeg -vf "crop=..,scale=..,tile=.."` and read them: timings, shapes, colours, fades, positions. Recreate it
  faithfully, but in the Planescape: Torment UI style: bone/ivory lines, dark umber fills, bronze, verdigris and
  blood-red accents, a thin dark rim so it reads over any floor, the game's serif fonts (VOLLKORN, PTSERIF; EXOCET
  for titles). Art comes from a `tools/make_*.py` script (drawn 4x, box-filtered, `--preview` strip) into
  `data/override` BAMs; then check it in game with screenshots against the reference frames.
- No engine object access off the game thread. No raw engine pointers kept across frames or given to Lua/plugins.
- **Option descriptions say only what a player doesn't already know** (user's rule): never "it's only for show", "changes nothing in the rules", "works as
  before", or the title or short line again in other words. Say what it does, when it shows, what it needs and what it costs. The ini comments too.
- **Player texts go through the text tables** (`core/text.h`, `docs/TRANSLATING.md`): never a bare English literal the player
  sees (HUD, floating text, `Infinity_DisplayString`, menus, both options windows, install warnings). Add a row to
  `src/core/text_en.inc` (`PSTF_TEXT(section, name, "English")`, `{0}`.. for numbers and names, never printf `%d`) and use
  `Tx(T::section_name)` / `Txf(T::x, {..})` in C++, `pstfTx('section.name', ..)` in our menus' Lua (`pstfT` is prepended to
  our UI.MENU part; a backtick in any translation is escaped by `LuaText`). The options catalog stays English in its file
  (keys `cat.*`, `opt.<id>.*`, `row.<id>.*`, `unit.*`), the ini comments are `ini.<id>`. Then run
  `build\Release\pstf_tests.exe --write-lang` and commit `data/lang/en_US/strings.tra` (`test_text.cpp` fails until then).
  Text the engine shows (dialog.tlk) is already in the game's language: read the engine's own words only through `engine.*`
  keys (translators type the game's word). **A new or changed English text is translated in all ten languages in the same change**
  (user's rule): `python -I tools/lang.py update LANG` for each, the translations (spell, class and ability names from that
  language's dialog.tlk), then `lang.py aligned`; `tests/tools/test_lang.py` names every key that is behind. Log lines, combat.log and the ini file stay English. Language at start: log
  `text: <lang> (game .., setting .., folders: ..): N texts replaced` + one `text:` line per refused key or syntax error;
  `[text] language` (auto = Baldur.lua 'Language'/'Text'); `python -I tools/lang.py new|check|update LANG`, `pseudo --game DIR`
  (fake language qps_PS: every text through the tables reads `[Àççëñŧëð·····]`).

## Saving tokens (keep this list current)

- When you repeat a multi-step check or search twice, turn it into a script or `re.py` subcommand and list it here.
- Prefer `re.py code X --lines` slices over whole functions; prefer `xref`/`find` over reading code.
- Probes so far: runtime log above (`voice: examine strref N (ms) played`; `tbc: X: stop (...)`, `ends turn (... ft left)`, `menu: UI.MENU ... bytes`;
  `smooth: interpolation installed, N ms iterations (~R draws/s, EE tick M ms = T ticks/s, fps F)` and `lua note: smooth: ok frames=.. ticks=..`).
- Stutters (`src/core/perf.*`, rules `perf_logic.h`, unit `test_perf.cpp`): every main-loop iteration is timed in the frame tick;
  one over max(20 ms, 3 x the median of the last 64) logs `perf: hitch N ms ... engine frame E ms, ours M ms: <what> ms (count), ..`
  (tick handlers by name, world pre-draw / composite / floor / overlay, HD table/frame reads and uploads, depth file reads; rows in
  "(...)" are waits or spans holding other rows, not counted). A slow path of ours gets `perf::Scope s("what")`. Probe
  `PSTF_Perf([reset])` -> frames, hitches, worst, median, p99, p999, ours_worst, last hitch line. Test: `tools\launch.ps1 -Save
  000000126 -Lua tests\ingame\perf_fight.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'perf_fight: ok|TEST FAIL'
  -Close -Timeout 500` (fails when HD tables were read on the game thread in the fight or our work in a frame reached 10 ms).
  Engine fact: a fight's start and end turn the whole party to new animation BAMs in the same frame (S2C/STC, C2S): a creature's
  other BAMs (same last four letters) get their `.HDS` tables and `.DEP` depth files read on a thread at its first draw
  (`core/bg_loads.*`; `PSTF_HiresSprites()` `tables_ahead`/`tables_sync`, `PSTF_LightSprites()` log: read ahead / on the game
  thread). HD files stay open (`frame_reader.cpp` `Open`, 96 handles): an antivirus scans every open. The engine's own BAM
  loads at a fight's start (~50 ms, `the rest is the engine`) are left.
- Smoothness of the whole game: `tools\frame_bench.ps1 -Out build\frames\NAME [-Only hive,party8,lower,..] [-Runs 2] [-Sample]` (eleven places, ~45 s
  each: arrive, stand, walk, scroll, fight; full screen; driver `tests\ingame\frame_bench.lua`; build nothing meanwhile), then `python -I tools/frames.py DIR [DIR2]`
  (table or before > after), `--why N` (what the slow frames spend), `--worst N`, `--samples N` (functions on the stack, needs `-Sample` and the .map of the DLL
  that ran). Compare several runs. Every frame of a stretch by hand: `PSTF_PerfRecord([label])` -> `logs\frames_<label>.csv` (no label = stop); env `PSTF_SAMPLE=1` adds a 0.5 ms
  stack sampler (Windows). The log says once a minute `perf: last minute: N fps, slowest 1% N fps, longest frame ..`, and `file: the engine took N ms to load X`.
  What made spikes (2026-12-30) and must stay off the game thread: first opens of our `override\PF*` files (the virus scanner, 3 to 5 ms each: `ReadOwnFilesOnce`), the
  dice atlas (`die_draw.cpp`), Ignus's body files, freeing the 160 MB the preload held when the cache fills (`Preloader::trash_`), decoding a read-aloud
  voice (`engine/sound_ahead.*`: the engine's own `CopyWaveData` on a thread; narration log `decoded ahead`). The turn order cards' faces come in one a drawn frame (`CardEntrance` in card_fx.h, `c.wait` in Lua: nine
  portraits = 24 texture pages took 15 to 20 ms of a fight's first frame). The motion maps of HD effects are read on the
  frame reader's thread (`GetFlow`; 13 ms each before, until they are there the effect steps as the engine draws it). HD uploads take what the frame before left over (`PumpBudgetMs`, `UploadPace`),
  the warm list holds 128 to 384 MB by free RAM (`WarmHoldBytes`). Left: the engine decodes the start of each new song at once (~7 ms), driver stalls after a load (28 to 63 ms, HD upload), and one 45 ms `(world update)` in 19 fights whose cause is unknown.
- Mouse moves (`src/engine/motion_filter.h`, pure `MotionFilter`, unit `test_input.cpp`; `engine::InstallMouseMoves` on `ProcessEvents`' two SDL_PollEvent calls, put in with
  `[smooth] interpolation` or `[tbc] enabled`, no key of its own): moves in a row are one, a frame handles one at its end. Engine fact: every single move evaluates the `enabled` Lua of ALL
  items of every menu about three times (~0.5 ms a pass with our HUD) and the loop runs until SDL's queue is empty, so a 1000 Hz mouse held a frame up for 50 to 1500 ms (hitch
  lines "the rest is outside the engine frame"). Tests that move no real mouse never see such things. Probes `PSTF_MouseMoves([on])` -> hook in, on, folded, left for the next frame (0 = the
  A/B), `PSTF_MouseFlood(hz, ms, x0, y0, x1, y1)` = a fast mouse. Test: `tests\ingame\mouse_flood.lua` (run line in its header). A player's session recorded frame by frame:
  `tools\launch.ps1 -Lua FILE -Env @{PSTF_SAMPLE='1'}` with `PSTF_PerfRecord('play')` in FILE; count what a slow frame ran by wrapping the Lua globals.
- Fog of war while exploring: `tools\fog_bench.ps1 -Out build\frames\NAME [-Only hive,lower,..] [-Runs 2] [-Sample] [-FogOnly]` (`tests\ingame\fog_walk.lua`: 30 s from one
  unexplored spot to the next on a covered map = `fog`, the same walk on the uncovered one = `seen`; ~80 s a place). 2026-12-30: no difference, uncovering costs nothing; the
  frames of 10 to 12 ms on both are map pages and creatures' files read as they come into view (one read took 23 ms while the HD preload ran). Slow frames with
  `dialogue test` are the test's own. Probes `PSTF_Fog([how])` -> cells, explored (0 = cover again, 1 = uncover all), `PSTF_FogGoal(min_px)` -> x, y of the nearest unexplored
  walkable ground. A picture that shows in a moment: `hires::PictureSoon(mos)` inflates its pages on threads (the read-aloud panel's bestiary picture, asked for
  when the entry is queued); test `tests\ingame\narration_picture.lua` (run line in its header; its pages must not be on this PC's warm list).
- HUD check: add `PSTF_SHOT_DIR`/`PSTF_SHOT_EVERY_MS` to the fight test and look at a shot (cards, panel, line).
- Manual-turn HUD test (hover preview, selection lock, party AI off): `tools\launch.ps1 -Lua tests\ingame\tbc_hud.lua
  -Env @{PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='1500'} -Until 'shot_003' -Close`. Probes: `PSTF_PreviewAt(x,y)`
  (fake cursor), `PSTF_PathFt(x,y)`, `PSTF_WalkCost(x,y)` (cost, walkable ground 1|0), `PSTF_PartyId(slot)`, `PSTF_Note(text)` (log line).
- Lua probes (`[dev] lua=1`): `PSTF_Version/EngineMode/RoundLength/WorldTime/RoundsForSeconds/TbcSim/SelfTest/Screen`, with tbc on also
  `PSTF_TbcState/EndTurn/MakeEnemyNearest/SpritePos`, with `[smooth] interpolation=1` also
  `PSTF_SmoothState/Frames/Ticks/TickMs/Fps` (draw iterations vs world ticks, EE's tick interval and fps),
  `PSTF_SmoothTrace(id, frames)` + `PSTF_SmoothTraceResult()` (per-frame trace of one creature: shown pos, view;
  result = frames, walk frames, still frames, wobble px, longest hold ms; `python -I tools/smooth_trace.py [LOG] [--rows]`
  summarises the log rows), `PSTF_LockCamera(id)` (the HUD scroll lock, -1 off), `PSTF_SmoothLockFrames()`,
  with `[tbc] camera_follow=1` also `PSTF_ViewCenter()` (view centre, -1 with no world screen) and
  `PSTF_CameraSteps()` (follow steps + 1 while a quick pan runs; with `camera_smooth=1` the steps count
  drawn frames, so they grow faster than `PSTF_SmoothTicks`),
  callable from the in-game console (Ctrl+Space, needs `Cheats` or `Debug Mode` in Baldur.lua) or from a
  temporary `<game>\luaAuto.cfg` (runs at boot, before LoadOptions). Every call logs `lua: NAME -> value`.
  Details, engine facts and open questions for turn-based combat: `docs/TBC_RESEARCH.md`. The party that plays itself: `docs/PARTY_AI.md`.
- Test-driver probes (env `PSTF_TEST_TICK=1`: Lua `pstfTestTick()` runs after the round-clock shift on the
  iterations that advance the world â€” with `[smooth] interpolation=1` the extra draw-only iterations are
  skipped, so frame counts in tests stay calibrated to the tick rate):
  `PSTF_TbcCurrent()` (id, round, party, used, acting, ft), `PSTF_CombatMode([mode[, who]])` (asks for turn-based/real
  time on the next tick; the duration tb driver uses it so a player's `turn_based=0` cannot make a run "no fight"),
  `PSTF_FightId(i)`, `PSTF_EvalAs(id, bcs[, 1])`
  (queue BCS on any creature; 1 = take over), `PSTF_MakeEnemy`, `PSTF_SetHp`, `PSTF_Effects/HasEffect(id, op)`,
  `PSTF_Objects([caster|-3])`, `PSTF_Stats(id)`, `PSTF_HoverAt(x,y)` (asks each candidate's engine `IsOver`: the
  selection circle at the feet, so hover the feet point, not the body; the real cursor uses the engine's own pick,
  CGameArea +0x244; log `tbc: hover card: X (engine|probe IsOver pick ...)`), `PSTF_RollProbe(kind, ok, roll)`, `PSTF_BarSlots()`.
  Env `PSTF_FEEDBACK_LOG=1` logs every engine FeedBack (why a cast failed); `PSTF_TBC_NOFIGHT=1` = probes, no fights.
- In-game suites: `tests\ingame\tbc_rules.lua` (round clock: Blur, Adder's Kiss, regen), `tbc_spells.lua` (needs the Dead Nations save, no longer on disk),
  `tbc_bar.lua` (hotbar), `tbc_hud2.lua` (hover/dice screenshots), `smooth.lua` (frame interpolation: the loop
  iterates faster than the world ticks while `tick_ms` still equals EE's own; run
  `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\smooth.lua -Env @{PSTF_TEST_TICK='1'} -Until 'smooth: ok|TEST FAIL' -Close -Timeout 200`),
  `smooth_lock.lua` (walk under the engine lock camera: no hold >= 0.75 tick, wobble <= 1 px; run
  `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\smooth_lock.lua -Env @{PSTF_TEST_TICK='1'} -Until 'smooth_lock: ok|TEST FAIL' -Close`;
  `[smooth] lock_camera=0` must fail it with wobble â€” the toggle check), engine fact: a walker's step lands every OTHER tick,
  `smooth_rest.lua` (after a walk down-left and back, 75 resting ticks each: the creature is drawn exactly at its engine
  position, `PSTF_SmoothShown(id)`; run `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\smooth_rest.lua -Env @{PSTF_TEST_TICK='1'}
  -Until 'smooth_rest: ok|TEST FAIL' -Close -Timeout 150`), engine fact: the walk accumulators (sprite +0x442C/+0x4430) stay
  set after a walk ends and can be a pixel off pos; the slide uses them only while they land on pos to the pixel
  (`smooth::WalkExact`), else a resting creature showed a pixel off and hopped back up to a second later,
  `smooth_cam.lua` (the follow camera runs in the draw pass: while the creature whose turn it is walks, the
  camera steps once per drawn frame instead of once per tick; run
  `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\smooth_cam.lua -Env @{PSTF_TBC_AUTOPARTY='1'; PSTF_TEST_TICK='1'} -Until 'smooth_cam: ok|TEST FAIL' -Close -Timeout 220`;
  `[tbc] camera_smooth=0` makes it report `camera stepped once per tick` instead â€” that is the toggle check).
  After a run: `bash tools/tlog.sh [pattern]` â€” `bash` is broken on this machine (WSL `/bin/bash` missing), so
  grep the log with `Select-String -Path '<game>\pst_forever\logs\pst_forever.log' -Pattern 'smooth|tbc:'`.
- Both ends of an attack in view (`[tbc] camera_action`, live, on, needs `camera_follow`; pure `FrameBoth`, `ActionShot` in `camera_logic.h`, `WatchShot`/`FrameShot`
  in tbc_module.cpp): when the attack, spell or item use of the creature whose turn it is starts in reach, the view pans once per target so both are clear of the HUD; no
  move when they are already. It moves only for a body off the screen or behind a HUD piece (`InSight`; pieces = Lua `pstfHudRects`, the room to move them into = `pstfFreeView`, hud.cpp; a new HUD item at a screen edge goes in both). Other PCs get `NetMsg::Shot`. Probe
  `PSTF_CameraShot([on])` -> on, moved, already clear, actor, target, both boxes in UI px; log `tbc: camera: ..`, combat.log `CAMERA`. Test: `tests\ingame\camera_shot.lua`
  (run lines for Ignus and spells, Nordom, classic layout in its header; its `optoff` case = the toggle check).
- World text size (`[text] world_size`): `tests\ingame\world_text.lua` clicks an info point with the real mouse
  (`PSTF_Input('world X Y; wait 250; click 1')`: `PSTF_ClickObject` alone never reaches the text branch of
  `CGameTrigger::OnActionButton`, the engine's button-state gate takes it, and the wait lets the engine's own pick
  catch up with the motion), toggles the switch live and clicks again, asserting sizes 14 / 10 / 14; run
  `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\world_text.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
  -Until 'world_text: ok|TEST FAIL' -Close -Timeout 300`. Probes: `PSTF_WorldText()` -> hook installed, switch on,
  the size field and zoom of the last world text the detours touched, count; `PSTF_NearestTrigger()` -> id, x, y of
  the info point closest to the party (type 65 triggers whose STR_REF, +0x57C, is not -1). Engine facts: the first
  click on an info point creates the CGameText through its constructor (win 140215140) and never calls SetText,
  later clicks on the same point reuse it through SetText (win 1402197DD), so both are hooked; the constructor
  hook length is 17 (the pushes and `sub rsp,58h`, whole instructions). With the switch off the detours only
  undo their own 14, back to the engine's own size remembered the first time the ON path replaced one, so a
  size from the game's font options is left alone (all toggles off = vanilla).
- Spells in tests as in a real game: `AddXPObject(Myself,3000000)` (real level-ups), then
  `SpellNoDec(target, 2xxx)` (PST:EE: needs the caster's own level, not memorised); items with
  `GiveItemCreate("RES",Myself,1,0,0)` + `UseItem("RES",Myself)`. No forced caster levels (ReallyForceSpellLevel).
  PST level-ups wait for the Level Up button, so AddXP alone leaves the level low: raise it with
  `ChangeStat(Myself,LEVEL|LEVEL2|LEVEL3,N,SET)` (TNO's class levels are kept apart). The engine picks the SPL
  ability for the caster level and refuses a spell whose first ability needs more, without a word (SpellPST).
  Script strings parsed at run time (`C:Eval`, `PSTF_EvalAs`) lose spaces and most punctuation (EEex finding;
  compiled BCS keep them). Never a bare `RestParty()` in tests: it heals 0 per pass in PST and hangs with a hurt
  party; use `RestPartyEx(0,10,FALSE)` like the inn dialogues (TBC_RESEARCH.md Â§3.6).
- Test save: the Hive, `-Save 000000126` (many Hive thugs to turn hostile; `tbc_rules`, `tbc_sim`, `tbc_hive`).
  `tbc_hive.lua`: Swarm Curse pacing, Adder's Kiss, Whispering Flask/Embalming take the action, save sound.
- Duration audit (every timed spell, item and EFF effect, real time vs turn-based vs its visuals): `docs/DURATION_AUDIT_PLAN.md`, run by `docs/DURATION_AUDIT_RUNBOOK.md`;
  `python -I tools/duration_list.py summary|tsv|show RES` sorts every timed SPL/ITM/EFF feature into its classes (test `tests/tools/test_duration_list.py`).
  One spell's whole duration: `tools\duration_follow.ps1 -Res RES -Caster Grace -Cast 'SpellNoDec(Myself,NNNN)' -Owner self|foe -Turns N [-Level L] [-Stats ...] [-Mode tb|rt|vanilla]`
  writes `build\duration\RES.owner.mode.txt` (drivers `tests\ingame\duration_follow.lua` for tb and `duration_follow_rt.lua` for rt/vanilla; test `tests/tools/test_duration_follow.py`).
  The real-time driver turns the party AI off, moves the Hive foe next to the caster for `-Owner foe`/`-FoeAttacks`/`-CasterAttacks`, and implements those attack flags after the cast (F-14; Swarm Curse, Armor and Enoll Eva verified).
  The turn-based driver forces turn-based mode (`PSTF_CombatMode(1)`), turns the engine party AI off, teleports the caster next to the fixed foe on its turn for foe/attack rows and next to the named party target for a named cast (`SpellNoDec("Morte",...)`), but stays put when already within 3.75 ft of the destination (F-28: the jump outward provoked an attack of opportunity and dropped the queued Curse cast; row 3 is now cast-turn r6, END own-turn 7), waits for the `-Level` change to apply before making the foe hostile, parks every other hostile 300 px away on an `-Owner foe` cast so `NearestEnemyOf` is the fixed foe (F-26; Halo row 5 had picked another thug), lets the caster's cast turn resolve (it no longer ends the caster at +6 frames, F-23), ends DONE if the owner dies in the cast turn, and uses a 60 + Turns*45 s timeout (F-15/F-16/F-20/F-23; Curse/Swarm verified; rows 7-9 rerunning after the F-23 fix).
  `duration_follow.ps1` holds the game lock across launch **and the log read** (F-18), uses a `$PID`-private temp Lua (F-21, same in `spell_follow.ps1`), and `-Objects` logs the caster's objects/projectiles, owner effects, feedback and setup lines at the end of the cast turn to `build\duration\<RES>.<owner>.<mode>.objects.txt` (F-19/F-22 debug).
  Acid Storm (F-33): its six op 12 hits per victim are a five-second series (`SyncSpellOnsets`), one at each of the victim's turn starts. Never hold a CProjectileArea's pulse timer: the cloud then never goes away and hits whoever walks on every tick.
  The full all-spells suite passes its own gate: 93 spells, 93 ok, 0 fizzle, 0 stall, no hold cap; its full-run vetted measurements are still order/position dependent (F-27; focused SPWI107/SPPR103/SPPR105 match the vetted values), so `spell_results.h` stays the vetted baseline except SPWI212's D2 cast-turn hp is 0. `engine::MultiFire` now sets the readied-spell field before `MultiFireLeft` for scripted casts and the suite uses the raw left count (F-30): focused SPWI405 -173, SPWI410 -160, all seven missiles. The RT driver now treats a tracked-stat change as landed (Halo/Prayer have no icon in real time; F-31) and follows stats-only effects until the stats return or `rtSeconds`; the RT batch is rerun. D4-D6/P1/P3 still to check. F-22's apparent Prayer failure was the F-23 driver cut and is rerun. The full 3.6 batch must be rerun with the fixed driver.
  All runbook 3.6 rows: `python -I tools/duration_batch.py --mode tb|rt|vanilla [--only 1,2]` (skips the blocked rows; logs `build\duration\run_<row>_<mode>.log`, summary `build\duration\batch_<mode>.tsv`; test `tests/tools/test_duration_batch.py`).
  `--fps 160` runs the rt and vanilla rows four times faster (times are world ticks, so the result is the same). Judge them: `python -I tools/duration_check.py --mode tb|rt|vanilla --all`.
  Names over creatures and status icons of the lasting spells, out of a fight: `tools\status_audit.ps1 [-Only RES,..] [-Pause]` (`build\duration\status_audit.log`), judged by
  `python -I tools/status_audit.py LOG [--all]` (TWICE, NOICON, OTHER icon, BYSTANDERS, NOCAST; it also reads a spell suite's log). Log `tbc: name over ID shown|ends: ".."`,
  `tbc: X: effects without a spell: op N, <why>`. An aura renews short effects: `OrphanMap` (status.h) keeps them with their aura (`pulses`), holds the icon in the gaps (`held`), and a
  renewal is never a spell arriving. Engine fact: Pain Mirror and Balance in All Things share a counter, the second one fizzles while the first is up. Morte's taunt (op 358) = "Taunted".
  Every spell a player aims at a spot, by a real click: `tools\area_spots.ps1 [-Only SPWI402,..]` (`build\duration\area_spots.tsv`, `spot_<RES>.log`). Effects of items and creatures' attacks (34 on a foe, charms on
  the user, poison = 20 HP): `tests\ingame\item_effects.lua` (run line in its header). A creature the spell draws into the fight counts as hit outside its turn (`LandedWithTheJoin`, F-41). Findings F-36..F-41: Globe, attached objects, Shroud, icons, poison.
  Plan defaults D1/D2 (user chose them 2026-12-29): an effect that lands on a creature outside its turn covers N of its own turns (`far_spells` `CGameSprite::AddEffect` notifier -> `EffectCoversFirstTurn`, first turn start skips the 75-tick step; `test_tbc.cpp`). Runtime type **1** effects such as Halo's op 373 AC are **permanent**, not clocked: adding 1 to `ClockedType` made the AC vanish (row 5 stats 8 instead of the base+2=10), so 1 was reverted. Halo's type-4096 timer is added by the projectile path, bypassing the AddEffect notifier (no grace); D1 tracks unseen timed effects with `g_landed_seen` identities plus `SeedEffectGrace` at fight start. A/B own-turn 1 is now r56/4200 (was r55/4125); the 58-turn run ends at own-turn 57 (own56 r1/75; stats [10] through 56). The TB driver also parks other hostiles 300 px away when the owner is a foe (F-26: row 5 had cast on another Hive thug; now row 5 passes). A new persistent effect gets its tbc first pulse in the cast turn only when it is on the creature whose turn is running (`FirstPulseNow`, `test_tbc.cpp`); an effect landing on another creature waits for its owner's turn (Prayer's own aura still pulses at cast; Acid's poison waits). The tbc add-time pulse was not the cause of Acid's cast-turn hit; F-19 was the engine cloud's initial AreaEffect (fixed below). Swarm Curse's hits are at its victim's turn starts and its animation runs on world time (`SwarmHits` counts them per victim from the engine's own list, `BiteSwarms`, `engine::SwarmBite`; never by the projectile's target: a cast at a spot has none); `CasterProjectiles`/`LingeringOf` no longer wait for a landed swarm. Verified in game: Curse END own-turn 7, self Blessing END 7, Swarm hits at own turns 1-3 and END 4; Aid on Morte cast r30 END 31 and Prayer cast r14 END 15 after the driver fixes. Results per spell: `docs/DURATION_RESULTS.md`. Which spell a nameless effect belongs to (status.h `OrphanMap`: Shroud, Mantle, shields), also after a load: `tests\ingame\load_status.lua` (run line in its header). **A lingering or area spell is tested by a real hotbar cast at a spot too**, a scripted cast gives it a target: `tests\ingame\area_point_cast.lua` (run line in its header; prefix `pstfPoint = {name = 'Acid Storm', rounds = 4, hits = 0}` for another spell).
  Vanilla = `with_ini -AllOff`: with combat off, `PSTF_TEST_TICK=1` still registers the probes the driver needs (`InstallTbc`'s early return; no status icons there). Row 1 verified in all three modes (F-12/F-13): on at 0.7 s, off at 30.7 s, `icon=none` in vanilla.
  A driver that follows one creature's turns calls `PSTF_SharedTurns(0)` and `PSTF_Swarm(0)` first: `PSTF_TbcCurrent` is who has the player's orders, not whose turn it is (F-09).
  Seconds in a test: `PSTF_WorldTicks()` / 15. `pstfTestTick` runs twice per world tick (the `EE tick 33.33 ms = 30 ticks/s` of the log is the loop, not the world clock: F-11).
  Test tick with combat off: `PSTF_TEST_TICK=1` still calls Lua `pstfTestTick()` when `tbc.enabled=0` (log `tick: handler ... tbc test tick (combat off)`), so a vanilla-mode driver gets its ticks; players never set the env var. Regression test `tests\ingame\tick_combat_off.lua` (run line in its header): logs `tick_combat_off: ok` with `PSTF_TEST_TICK=1`, times out without it.
- Vetting a spell by hand: `python -I tools/spell_vet.py RES ...` (description, the suite caster's SPL header, plan row,
  last measurement, vetted?), `python -I tools/spell_vet.py --log` (per spell of the last suite run: effects before/after
  as op:type:ticks, onsets, saves, holds), `tools\spell_follow.ps1 -Caster Grace -Cast 'SpellNoDec("Morte",1302)' -Owner
  Morte|self|foe|hit -Stats 14,84 -Turns N [-Level L] [-Saves pass]` (one spell turn by turn: effects, stats, state,
  icons of its owner at each of its turn starts). Vetted spells: `tests/unit/spell_expect.h`.
- Game resources: `python -I tools/ieres.py spl|itm NAME` (effects per header), `desc NAME` (TLK description),
  `named REGEX` (SPL/ITM by TLK name), `find REGEX [EXT]`, `raw NAME.EXT [OUT]` (override, then chitin.key/BIFs).
- Lighting (`[lighting] enabled=1`, `docs/VISUALS_PLAN.md`): `tools\launch.ps1 -Save 000000076|126|164 -Lua tests\ingame\lighting.lua
  -Env @{PSTF_TEST_TICK='1'} -Until 'lighting: ok|TEST FAIL' -Close` (round trip 0 px, lit changes pixels, GPU = CPU model,
  shots `pst_forever\logs\light_<AREA>_{off,lit,light,falloff}.bmp`). Probes: `PSTF_LightDebug(0 lit|1 light|2 roundtrip|3 falloff|4 off)`,
  `PSTF_LightState()`, `PSTF_LightCheck()`+`PSTF_LightCheckResult()` (pixels our pass changed), `PSTF_LightCompare()`+
  `PSTF_LightCompareResult()` (falloff buffer vs `DebugFalloffAt`), `PSTF_LightShot(path)`; env `PSTF_LIGHT_DEBUG=N`.
  Log: `lighting: <WED>: N baked lights ...` per area. Data: `<game>\pst_forever\assets\lighting\<WED>\` (copied from GemRB).
  Area travel in a test = a player's click on a travel region: `JumpToPoint` the party next to it, then `PSTF_ObjectPoint(id)`,
  `PSTF_CenterAt`, `PSTF_ClickObject(id, x, y)` (the region's own OnActionButton: the party walks in, the engine changes the area;
  ids/points from `PSTF_Regions()`; Hive 126 `to0402` -> AR0402, ~3 s; used by S106 and `narration.lua`). Scripted LeaveAreaLUA/Panic,
  ActionOverride, MoveGlobalsTo do not travel. The engine is in cutscene mode during the transition.
  Volumetric fog (`[atmosphere] volumetric`, `volumetric_light` 0..200 %, live, on, needs `ground_fog`; pure `volume_logic.h`, shaders `volume_glsl.h` +
  `volume_low.inc`, passes `volume_fog.*` in `src/modules/lighting/`, unit `test_volume_fog.cpp`): ten layers over the floor, each lit by every light of the light
  pass with walls (height map, WED polygons) and creatures (`Post`) in the way. While it draws, the composite draws the haze only (`u_air.x` 0); off, or when its
  shaders fail, the flat fog is drawn as before. Both use `airBank`/`airShare` of `air_glsl.inc`: change the banks there. `Show` runs after the composite and before the
  UI marks. `PSTF_LightAir` values 11..14 = layers drawn, lights in them, lights with a creature in the way, its GPU ms; `PSTF_LightSet('volumetric', 0)` = the
  flat fog. Its fog ends at the outline of a tall thing, so it has more "hard steps" than the flat one. Test: `tests\ingame\volumetric_fog.lua` (run line in its header;
  shots `logs\vol_<name>_{flat,on,noshadow,nolight,share,share_flat}.bmp`).
  Dust, ash and embers (`[atmosphere] particles`, `particles_strength` 0..200 %, live, on; pure `src/modules/atmosphere/particles_logic.h`, drawing `particles.cpp`,
  shader `particles_glsl.h`, unit `test_particles.cpp`): each speck is a function of its grid cell and the air clock (as `DropAt`), nothing is kept. Which kinds: `data/particles.tsv`,
  a row for every area (`tests/tools/test_particles.py`), an area of another mod goes by its ARE type flags. Embers rise from the `fire` rows of `animlights.tsv` while the engine draws
  them, the night's torches (`BurningFires` in lighting_module.cpp) and the table's painted fires; never from the baked "fire" lights, nearly all of which are floorboards. User's
  rule: very slight, and ash, soot and sand are dark, never white specks. In a test there are none until it sets `PSTF_LightSet('particles', 1)`. Probe `PSTF_Particles()` -> specks, embers, fires in
  view, ms (of the frame after the call before), kinds. Log `particles: AREA: ..`. Test: `tests\ingame\particles.lua` (run line in its header; shots `logs\dust_<name>_{off,on,later}.bmp`).
  Ground fog and haze (`[atmosphere] ground_fog`, `haze`, both live, strengths 0..200 %; shader `airAt` in `kCompFs`, pure `AreaAir`, `FogFall`,
  `FogForHour`, `AirClock` in `src/modules/atmosphere/atmosphere_logic.h`, its GLSL in `air_glsl.inc`; amounts and hue per area in `data/fog.tsv` -> `assets\lighting\`, no row = no fog, haze 40; last column `wind` = px a second, streets and open ground only: else the fog hovers and churns in place, as in Diablo II Resurrected). The fog
  goes by the height map, the WED wall polygons (`WallMask::RenderHeights`, pure `WallHeightAt`: px above the polygon's line on the floor, so what
  hides a creature hides the fog behind it) and a creature's px above its feet, takes its light from a blurred copy of the light buffer with the creatures
  cut out (`AirLightPass`, else their ghosts stand round them) and stands still in a pause. Average the fog that is left (`fogFall`), never the heights: that draws a stepped dark rim along walls. The search map (where one can walk) plays no part, on purpose. `PSTF_Occlusion(0)` = no walls (the A/B). Debug mode
  12 = fog and haze alone. Probe `PSTF_LightAir()` -> fog, haze, seconds drifted, mean fog, mean haze, share fogged, fog on creatures, GPU ms, sharpest light step, hard fog steps in 10000
  (measured the frame after the call before). Test: `tools\launch.ps1 -Save 000000166 -Lua tests\ingame\lighting_air.lua -Env @{PSTF_TEST_TICK='1';
  PSTF_TBC_NOFIGHT='1'} -Until 'lighting_air: ok|TEST FAIL' -Close` (shots `logs\air_<name>_{off,fog,haze,on,nowalls}.bmp`; other areas: prefix
  `pstfAir = {fog=false, name='house'}`, `walls=true` = walls in view must hide some). The daytime cut (65 %) is only for areas with a day
  (`FogForHour(night, has_day)`, area flag 0x400): underground and indoors always get the full number of `fog.tsv`. Under 30 there can't be seen.
  Closed doors stand in the fog like walls (`ClosedDoors` in walls.cpp: the engine's closed outline, pure `DoorColumns`, open bit read every frame;
  59 of 190 doors have no wall polygon of their own). Probe `PSTF_FogWall(x, y)` -> px above the floor the fog takes that point for (-1 = open floor),
  closed doors; log `walls: closed door ...`. Test: `tests\ingame\fog_doors.lua` (run line in its header; shots `logs\fog_door_{on,off}.bmp`). Keep the banks soft: hard noise edges look like spilled milk.
  Layer views + wipe (showcase): `PSTF_LightDebug` 9 height map (shaded by the normals; creatures amber), 10 normals
  (creature x/z doubled for the view), 11 AO; `PSTF_LightSplit(f[, left_mode[, from, ms]])` shows left_mode (4/2 = the
  engine's picture) left of f of the view, the current mode right, a bone line between; from+ms sweeps it (eased per drawn
  frame, `WipeAt`). Test: `tools\launch.ps1 -Save 000000990 -Lua tests\ingame\lighting_layers.lua -Env @{PSTF_TEST_TICK='1';
  PSTF_TBC_NOFIGHT='1'} -Until 'lighting_layers: ok|TEST FAIL' -Close` (shots `logs\layer_<mode>_<split>.bmp`).
  Lighting Shorts: `tools\showcase\record_light.ps1 [-Only walk,spells,layers] [-Dry]` (bg3_lib + `light_lib.lua` +
  `light_<clip>.lua`, save 990; -Dry = shots every 700 ms to `build\rec\light\dry_<clip>\`; parks the mouse mid-screen:
  at a window edge it scrolls the view off the lock camera), `python -I tools/showcase/make_light.py [--only ignus|layers]
  [--preview]` (cut points = the clips' `title X` notes, rows in SHORTS; reuses make_short.build).
  Fog and rain Shorts: `tools\showcase\record_air.ps1 [-Only ids] [-Dry]` (places in `air_places.json`, clip `air_clip.lua`), then `python -I
  tools/showcase/make_atmo.py [--only fog|rain] [--preview]` -> `build\rec\air\{fog,rain}_short.mp4` (rows in bars of the music; fog filmed at the default 100 %: user's rule).
  Fog, haze and rain clip (README GIF, website): `record_light.ps1 -Only maze,air -Width 2560`, `python -I tools/showcase/make_air.py`, then
  `readme_gifs.py --only atmosphere.webp` and `website_media.py --only cuts`.
  `tools\record.ps1 -Grab auto|dda|gdi`: auto falls back to gdigrab when Desktop Duplication gives no frame (2026-11-30:
  the display on the GTX 1660, D3D's default adapter the 4060 Ti without one; the game then runs in a 1024x768 window and
  gdigrab takes the desktop under its client area: a GL window's own surface reads as one stale frame).
  Lighting right after a load where nothing glows (the emissive buffer is only valid on frames with a capture,
  `u_emisValid`; its stale alpha once left the view unlit): `tools\launch.ps1 -Save 000000202 -Lua tests\ingame\load_shadows.lua
  -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'load_shadows: ok|TEST FAIL' -Close` (AR0200, tests\saves; any save with no glow
  in view; fails at < 50 % of the view changed by our pass). Saves with Ignus (126, 990) capture every frame and never show it.
  UI marks unlit (`lighting_logic` `MarkWeight`/`MarkShows`, `MarkBegin`/`MarkEnd`/`MarkShow` in lighting_module.cpp): the engine's selection and hover
  circles (`CGameSprite::RenderMarkers`, frame.cpp `MarkerRender`, hook put in by `engine::InstallMarkerHook` with or without the interpolation) and
  our movement line (tbc `DrawPathFloor`) and target rings (spellarea) are drawn into the world BEFORE the composite, so it lit them with the
  floor (night, shadows, fog over a circle). Each one is wrapped in `engine::UiMarkBegin(rect)`/`UiMarkEnd` (gl_world.h): the view under it is
  copied before and after, what it changed goes into the mark buffer with the colour it left, and right after the composite those pixels go
  back as drawn where the scene still has that colour (a creature drawn over the circle later changed it: lit as usual). A new UI overlay
  drawn at the floor point wraps itself the same way; something lit like the ground (dust, blood, the spell area's glow) does not.
  Test: `tools\launch.ps1 -Save 000000166 -Lua tests\ingame\lighting_markers.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until
  'lighting_markers: ok|TEST FAIL' -Close` (shots `logs\markers_{on,off,vanilla}.bmp`); probe `PSTF_LightMarkers([on])` -> mark draws before
  the composite, after, copied (last frame), mark px, px that show as drawn (asks again), on (0 = copied but lit: the A/B); log `lighting: marks: ..`.
  The rain's wet floor is drawn after that and leaves them alone (`markAt` in rain_glsl.h, `RainScene::mark_tex`): a new full-view pass after the
  composite must do the same. `PSTF_LightMarkers` counts in the finished picture. Test: `tests\ingame\rain_markers.lua` (run line in its header).
  Phase 4/5 (glow draws, effect lights, bloom, atmosphere): `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\lighting_fx.lua
  -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'lighting_fx: ok|TEST FAIL' -Close` (Dak'kon casts SPWI107).
  Probes: `PSTF_LightFx()` (glows, table hits, fx lights, frames with one, strongest light x/y; logs RenderTexture call
  counts and the OR of world-pass blend flags), `PSTF_LightBloom()`, `PSTF_LightAtmo()`, `PSTF_LightSet(name, value)`
  (A/B toggles), debug mode 5 = glow mask (red) + bloom (green). Glow table: `python -I tools/vfxscan.py run`
  (-> `<game>\pst_forever\assets\vfx\vfxauto.tsv`, needs `tools/sprite_depth/sprite_depth.py` for the BAM decoder);
  table misses are logged as `lighting: glow draw not in the vfx table`.
  Emitters: additive draws plus `assets/vfx/vfxemit.txt` (vfxscan: BAMs named in Torment.exe or SPL/ITM/EFF/PRO/VVC/BCS).
  Draws with their own cell or additive blend are re-drawn into an emissive buffer (per-pixel glow mask, bloom
  source); normal-blend FX-surface blits are sprite+effect composites, so they give lights only. Probes:
  `PSTF_LightCoverage()` (capture px / frame-rect px, <0.9 = per pixel), `PSTF_LightTrace(prefix|'*')` (logs each
  distinct draw path/resref/flags). Hand lights: `data/vfxlight.tsv` (deployed; Ignus `????IGYB`); buff colour
  lights from opcodes 8/9/52/61/353 (`engine::ColorEffects`). Test: `tests\ingame\lighting_lights.lua` (same env as
  lighting_fx). The engine flashes one white frame when Magic Missile launches (vanilla, cast+22 ticks).
  Script casts: `SpellNoDec`/`ForceSpell` at a party member can fizzle (feedback 5); SPWI107 at Morte works.
  FX surface: every effect is drawn alone (`CInfinity::FXRender` one cell, then one `FXBltToBack`; blits = cells), so a
  blit whose cell is an emitter is the effect's exact pixels (captured per pixel, softened with the screen blend,
  `[lighting] fx_soften`). Probe `PSTF_LightFxCells()` -> blits, pure, softened, cells, "RES cyc/frame anchor x,y rect
  wxh pure;..." (area px; the cell's anchor = the owner's feet). Hand glow overrides: `data/vfxglow.tsv`.
  Feet (`[lighting] shadow_feet`; lighting_logic `FindGroundLine`/`ShadowPoint`, drawn as a mesh by `DrawCutoutFeet`): the
  ground line = lower hull of the frame's silhouette, every point on it keeps its own spot, the figure turns into the plain
  cut-out (hinged at the anchor) higher up the legs; a small patch per foot; hovering frames (Morte) keep the plain one. Look without the
  game: `python -I tools/shadow_sheet.py OUT.png BAM[:cycle] .. [--dir X,Y,K]` (old over new; `gaps [REGEX]` = px the old one
  missed by); change it together with the C++. Test: `tests\ingame\lighting_feet.lua` (save 126, same env; `PSTF_LightSpriteCheck()`
  5th/6th value = foot points, with a shadow; log `lighting: feet: creature at ..` names the ones that miss). Ground the height
  map has over 6 px gets no shadow at all (`wallAt`), also for a creature standing on it. `creature_shadows` still uses the plain one.
  Falling (`[lighting] shadow_fall`; `LieCurve`): in ?DFB* (dies) and ?GUP* (gets up) BAMs the shadow slides into the body, timed by
  how much each frame's silhouette overlaps the lying pose, at most 25 % per frame; down = every point on its own spot + `kLieHeight`
  px. `shadow_sheet.py` shows it for those BAMs. Test: `tests\ingame\lighting_fall.lua` (save 126, same env, `-Until 'lighting_fall: ok|TEST
  FAIL'`, shots `logs\fall_*.bmp`). Probe `PSTF_LightFall(x, y)` -> how far down, shadow reach px, px off
  the floor, px from the lowest point to its shadow; log `lighting: fall: BAM cycle C ...`. Creatures that float when up (Morte,
  `FloatsUp`) skip the slide: the plain cut-out meets them as they drop.
  Leaps (`[lighting] shadow_jump`; `LeapCurve`): height per frame from the animation's side view (middle cycle; a step forward moves
  the feet up/down the screen in the other directions), from 16 px on, not in WLK/RUN/STD/STC; in the air = the plain cut-out. Annah's
  DAT2ANNB = 49 px. Log `lighting: leap: BAM ...`. Test: `tests\ingame\lighting_jump.lua` (save 000000200, same env, `-Until
  'lighting_jump: ok|TEST FAIL'`, shots `logs\jump_*.bmp`).
  Ignus (`[lighting] shadow_burning`, `AddBurningBodies`): self-lit draws (emit 8) are in no coverage buffer and cast nothing of their own
  from the sprite buffer, with the body mask in `data/shadowbody/*.DEP` (`python -I tools/sprite_depth/sprite_depth.py bodies`: palette split
  flame/body; deployed to `assets\sprites\body`). Their frame IS in the sprite info buffer, flagged (`kSelfLitG`, lighting_logic
  `SpriteGSelfLit`/`CoverGate`): the emissive capture is drawn in draw order and a creature in front of a self-lit one never erases his pixels
  from it, so the composite gates his unlit cover off where the last creature drawn at a pixel is another creature (issue #3, "ignus appears to
  have a very high z index"), and on where he is frontmost or no creature info is there. The follow-up on the same issue gates the WHOLE
  capture, not just the cover alpha: keep-bright, the fx boost and the untinted-cover ramp read the capture colour too, so a creature in front
  used to show his flame through the front creature ("should not be see through or overlayed on him"); `ecg = ec * gate` in the composite
  zeroes every capture-derived term there, so the front creature shows its own lighting (including whatever shadow the self-lit one throws on
  it) instead. A front creature over another effect's capture loses only the enhancement terms (the effect itself still shows via the engine's
  own draws, the untinted/drawn terms and the bloom halo, which are not the capture). No new ini toggle: render correctness, same as the #3
  gate. The flag is written by the sprite pass, so the gate needs `sprite_lighting` and depth files (Ignus's frames and the front
  creature's): without them the cover applies everywhere, as before the fix. The bloom's bright pass reads the same capture, so his
  halo still showed through a front creature by day (the user's A/B: `PSTF_LightSet('bloom', 0)` removed it): it now leaves out a
  capture texel with alpha (his) where the info buffer's last creature is another one (`BloomSourceGate`); effects' captures have no
  alpha and keep their bloom over creatures, and his visible flames still bloom round the front creature's outline.
  `PSTF_LightMask` 11th value = that bloom gate. His own light would fill the shadow, so it takes
  `shadow_burning_strength` % of that light too, along the key direction. Test: `tests\ingame\lighting_ignus_body.lua` (save 126 day /
  000000990 night, same env, `-Until 'lighting_ignus_body: ok|TEST FAIL'`, shots `logs\ignus_body_*.bmp`; prefix
  `pstfStrengths = {0,40,70,100}` = one shot per strength); the gate itself: `tests\ingame\ignus_z.lua` (save 000000990, same env, `-Until
  'ignus_z: ok|TEST FAIL'`, shots `logs\ignus_z_{lit,cover,walk_on}.bmp`; probe `PSTF_LightMask(ax, ay)` -> info r g b a, emis r g b a, gate,
  self at an area point: gate 0 = a creature drawn in front covers the self-lit one there, self 1 = the last creature drawn is the self-lit
  one; his drawn frame changes height with the animation, so the test scans for a flagged pixel instead of assuming one). `PSTF_LightShadows()`
  10th value = bodies cast.
  Fire and air elementals of Encounters (`data/vfxlight.tsv`: `anim:` rows with `glow=PREFIX*`, `stands` = body with its feet on the floor;
  `shadowless PREFIX*` = casts nothing): MFIE (0x7310, only the dark red figure in the flames casts), MELF (0xE24C, solid rock), MAIR/MAIS (air). A burning
  creature goes out with the flames in its picture (dead, knocked down, unconscious) and back on as it gets up: percent per frame in `data/fireframes.tsv`
  (written with the bodies by `sprite_depth.py bodies`, needs that mod installed), `FireNow` for the light, `EmitDecision` for glow and bloom; under
  `kFireOut` it is lit and casts like anybody. Probe `PSTF_LightFire(id)` -> light 0..1 (-1 none), glows; `PSTF_LightShadows` 11th value = air creatures
  drawn; `PSTF_LightSet('fire_out', 0)` = burns on (the A/B). Tests `tests\ingame\fire_elementals.lua`, `fire_knockdown.lua` (run lines in their headers). Their
  `.DEP` files: `launch.py enc-depth --only "^(MFIEG|MELF)"` in the asset repo; they ship in its Encounters lighting zip.
  Phase 2 (sprite buffer, `tests\ingame\lighting_sprites.lua`, same env as lighting_fx): `PSTF_LightSprites()` (creature
  draws seen / with depth / drawn, frames, mean LM, depth files), `PSTF_LightSpriteCheck()` (buffer px, coverage px,
  both; measured on the next frame), debug mode 6 (creatures violet, engine shadow blobs green, key shadows yellow).
  BG2/IWD bodies (the Encounters mod; `CGameAnimationTypeMonsterIcewind::Render`) are several cells in one blit: the body twice
  in some directions, the weapon on its own. `CreatureCells` (gl_world.h) makes one body entry plus `layer` entries of them. Test
  (needs that mod): `tests\ingame\encounter_shadows.lua`, run line in its header. Probe `PSTF_LightCreatures(PREFIX)` -> bodies, weapon
  layers in the last frame's creature list; 0 bodies for a creature in view = not captured, so no shadow and no lighting.
  `src/core/inflate.*` = our zlib decoder (for .DEP); `src/modules/lighting/sprite_depth.*` = SPD1 reader.
  Shadows (`tests\ingame\lighting_shadows.lua`, same env, save 126): `[lighting] bam_shadows=0` NOPs the four
  "cell has shadow" checks so palette entry 1 (the BAM blob) is always cleared; our contact shadows (ellipse per
  creature draw) + key shadows replace it. Probe `PSTF_LightShadows()` -> contact count, bam hidden, buffer used,
  last creature light x/y/red, key shadow count, point lights with creature shadows, point shadows drawn (log line
  `lighting: shadows: N casters, ... nearest light at F of its radius` says why there are none). Key shadows = the
  sprite as a cut-out facing the key light (`KeyShadowFrame`: height along the light, width across it); contact
  blobs only for creatures without one. `[lighting] point_shadows`: each baked/fx light draws its creatures' cut-outs
  (`PointShadowFrame`, away from the light) into a mask its floor light is multiplied by (test
  `tests\ingame\lighting_point_shadows.lua`, save 76; probe `PSTF_LightAt(i)` -> x, y, height, radius, count: baked
  torches are small, many sit higher than they reach the floor). Ignus' glow (vfxlight `noshadow`) is never
  blocked by Ignus himself but throws everyone else's shadows: `tests\ingame\lighting_ignus_shadows.lua` (save 990,
  night, same env; shots `logs\ignus_shadows_{on,off}.bmp`). `shadow_fill`: key/contact shadows take only the
  ambient share, lights fill them. `creature_shadows`: a creature in another's key shadow loses that share of its
  ambient (`KeyShadowOn`, composite `keyShadowOn`, 32 casters); look test `lighting_creature_shadows.lua` (save 126)
  + `python -I tools/shot_diff.py OFF.bmp ON.bmp [--rect ..] [--out DIFF.png]` (idle animations also differ: look
  for a solid patch, not the speckle). Every cut-out reads its caster's OWN depth silhouette (floor/point shadows:
  the caster's depth frame; creature_shadows: the per-frame atlas `kSil*`, lighting_logic `SilTexel`), never the
  shared coverage buffer: inside one frame rect that is the whole crowd (the black-rectangle bug). Crowd test:
  `tests\ingame\lighting_crowd_shadows.lua` (save 126, same env; `PSTF_LightSet('crowd_coverage', 1)` = the old
  read, must be darker); `PSTF_LightSpriteCheck()` 4th value = floor shadow darkness sum. Creature lights: `data/vfxlight.tsv` `anim:N` rows (Ignus `anim:36 ... noshadow
  glow=????IGYB`): at the creature's SHOWN position (`engine::InterpDrawPos`, smooth-interpolated), steady;
  noshadow = nothing blocks it, no contact/key shadow; glow = its BAMs are emissive. Probe
  `PSTF_LightCreatureTrace(frames)` then `()` -> samples, moving, holds, largest step px (light, sprite anchor):
  per drawn frame, so it sees the draw-only frames between ticks (the walk check in lighting_shadows.lua). Engine fact: PST realizes creature palettes without flag 4
  (cdb: 0x300C0), the blob alpha is the BAM palette's own alpha byte.
  Sprite AO + painted emitter glow + hand area lights (`tests\ingame\lighting_ao.lua`, save `000000076` â€” 126 has no
  baked emitter in view; same env as lighting_sprites): `[lighting] sprite_ao` (ao.bin at the creature's feet scales its
  ambient only; one value per creature, `AoUnder` = the floor round its feet, second target of the sprite info pass: read per pixel
  column it drew a vertical line down a body beside a slab, test `tests\ingame\lighting_ao_line.lua`, any save in AR0202, run line in its
  header; `PSTF_LightAo` 5th value = that AO at a point, `PSTF_LightMask` 12th = the drawn creature's), `painted_glow` (a baked light's painted flame at (x, y - z) goes into the emissive buffer), `area_lights`
  (`data/arealights.tsv` -> `assets\lighting\`, lights.txt fields after the WED). Probes `PSTF_LightAo(x,y)` -> AO
  factor, raw ao, hand area lights here, painted emitters drawn; `PSTF_LightSpriteMean()` -> mean luma of the lit
  creature pixels (measured next frame).
  Area animation lights (`[lighting] anim_lights`; `data/animlights.tsv` -> `assets\lighting\`, one row per BAM an area places:
  `light r g b radius z kind strength(0..2) dx dy` or `none`): torches, crucibles, orbs, portals light the scene while the engine draws
  them (`StaticShown` = CGameStatic::Render's tests: flag 1, ready, slow machine, hour bit of the schedule), each replaces the GemRB
  pool lights within 80 px, and is raised in front of the wall its flame is painted on (`SeatOnSurface`: height map at the glow + 12 px;
  a lower light sat behind the wall and was blocked). Table: `python -I tools/anim_lights.py list|sheet OUT.png|offsets|check [--only RE]`
  (`check` = every placed BAM has a row; `tests/tools/test_anim_lights.py`). Probe `PSTF_LightAnim([i])` -> lights shown pools statics
  rows seated names / one light's x y z radius strength on BAM; log `lighting: <WED>: N animation lights ...`, `animation light X ... on|off`.
  Test: `tools\launch.ps1 -Save 000700012 -Lua tests\ingame\lighting_anim.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until
  'lighting_anim: ok|TEST FAIL' -Close` (AR0202 torches; `anim_lights` 0 = the toggle check; shots `logs\anim_light_{on,off}.bmp`).
  Day/night (`tests\ingame\lighting_night.lua`, night save `000000166`): the engine's time-of-day tint (CInfinity
  +0x2EC; applied = min(+0x2E4, +0x2EC) + +0x2E0) is divided out in the composite and replaced by our ambient
  (moonlight / dusk warmth / night light gain / lightmap pools, `[lighting] day_night` keys). Probe
  `PSTF_LightGlobal()` -> tod, applied, day/night flag; log `lighting: time of day: ...` when it changes.
  Striped light on walls = the height map, not the shader: GemRB's generator (`D:\gemrb\tools\lighting\depth.py` `column_cap`) stood walls on
  16x12 px search cells. `python -I tools/smooth_heights.py [--only RE] [--dry] [--backup DIR]` straightens the wall feet in the installed
  `height.bin`/`normal.bin` (mark `SMO1` in the header = done, ~3 min for all; run it after regenerating maps, before `pack_release.py --only
  lighting`); old maps in `build\backup\lighting_maps*`. The Encounters maps (AR95xx) too: also in `E:\pst-mapgen\lighting` and the asset repo
  (a copy of the tool is there; `--maps DIR --manifest FILE`). Test: `python -m pytest tests/tools/test_smooth_heights.py -q`. Save: 000700207 (AR0400).
  Rectangles, bars or hard cuts in the light on roofs and domes = the generator again (it fits every 1036 px tile to the floor by itself). New maps for an area:
  `E:/pst-depth/venv/Scripts/python.exe -P tools/make_heights.py AR0200 [..] [--review DIR] [--install --backup DIR]` (~35 s an area, to `build\heights`; MoGe-3 over the
  whole area with one floor scale, tiles add only fine detail; its weights are CC BY-NC-SA: non-commercial). Needs `D:\hires\work\AREA\AREA-x1.png` and `D:\gemrb\tools\lighting`.
  All 123 areas and Encounters' eight are done and installed (2026-12-30; old maps `build\backup\lighting_before_moge`; Encounters' AR95xx come from its 4x pictures in `E:\pst-mapgen\hd`; AR9504 and AR9508 are not in the installed mod and keep theirs). Read the printed
  line per area: scale far from 1 or a big turn = look at the review sheet. Walkable ground is height 0 even on a roof (the engine stands creatures there); black
  void = 1024, which the shader lets light through, so black wall tops keep their height (`void`); a search map with no floor or with the void as floor = the model's own floor
  (`useless_walkmap`). Tests: `tests/tools/test_make_heights.py`; pictures in game `tests\ingame\height_maps.lua` (run line in its header; lit against off shows the bars).
- Rain in Sigil (`[atmosphere] rain`, `rain_strength`, `rain_chance`, `rain_sound`, all live; `src/modules/atmosphere/`: rules `atmosphere_logic.h`,
  clock, sync, sound and drawing `atmosphere_module.cpp`, shaders `rain_glsl.h`; ours, not the engine's weather). Which areas: the `rain` column of
  `data/fog.tsv`. When: `WeatherAt(world ticks, chance)`, so a reload has the same weather. Drawn after the lighting composite (`DrawRain`), needs
  the lighting pack. Wet floor and splashes = `BuildSurface`: walkable (user's rule; the search map's terrain, `WalkMap`), under 6 px in the height map, unless the first thing up the screen from it is a wall polygon without
  a baseline (the top of an arch); check an area with `python -I tools/rain_surface.py OUT.png AREA`. Only the host's game decides the weather
  (`NetMsg::Weather`, every 1 to 5 s); a guest shows clear skies until it hears from the host. With env `PSTF_TEST_TICK` or `PSTF_DLG_TEST` it never rains
  unless the test asks. Sound: `data/override/PFRAIN.WAV` from the user's `sounds/rain.ogg` (`python -I tools/make_rain_sound.py`), looped by our own OpenAL calls. Probes
  `PSTF_Weather([rain 0..100|-1[, wet[, now]]])` -> rain, wet, shown rain, shown wet, role, sent, got, area's share, drops, splashes, sound, ms;
  `PSTF_WeatherAt(ticks)`; `PSTF_RainAt(x, y)` -> open, height, open share. Tests: `tests\ingame\rain.lua` (run line in its header; its `rain` 0 step = the toggle
  check), two windows `tools\mp\test_weather.ps1`.
- Night lights of an area (so far AR0400; `[lighting] night_lamps`, off by default: the user's call): torches and fires `data/nightlamps.tsv` (picture + light), windows and lanterns that
  shine `data/nightglow.tsv` -> `python -I tools/night_glow.py AREA` (writes `glow.bin` into the installed lighting pack), plain lights with `night` as the last field in
  `data/arealights.tsv`. Torch model `tools/blender/night_torch.py` (Blender 4.5 in `D:\ie-autospriter`, run line in it) -> `data/nightlamps/*.png` -> `python -I
  tools/night_lamps.py` -> `data/nightlamps.bin`. `[lighting] torch_art` 0 auto (HD where the floor's tiles are HD), 1 original pixels, 2 HD; log `lighting: AREA: HD floor, torches in HD`.
  Test: `tests\ingame\night_lights.lua` (run line in its header; also with `-NoHires`; shots `logs\nightl_<place>_{orig,on,off,day,dayoff}.bmp`).
- Light behind walls (`[lighting] wall_block`; pure `WallShade` in `walls_logic.cpp`, `WallLightPass` in lighting_module.cpp): a light whose
  creature's feet are known (`BakedLight::grounded`: creature, buff and flash lights, effects drawn at a creature's feet point) is kept off
  the pixels of every WED wall polygon the feet are behind, faded in over 16 px. Baked, animation and hand area lights are left out (a painted torch is in
  front of its wall), so are missiles. `WallMask::Render` needs the world viewport set first. Probe `PSTF_LightWalls()` -> lights behind a wall, largest
  share, on. Test: `tools\launch.ps1 -Save 000700207 -Lua tests\ingame\wall_light.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until
  'wall_light: ok|TEST FAIL' -Close -Timeout 90` (shots `logs\wall_light_*.bmp`).
- Other mods' areas and creatures (`src/core/engine_names.h`, pure, unit `test_engine_names.cpp`): `ResName` (a resource name may hold `-`, `_`, `#`:
  Blizzard in Baator's `ARG-EP`), `AnimSection`, `LightMapInside`. An area we have no lights and no maps for keeps its painted brightness
  (`AreaScene::known`). Engine fact: for a 24 bit light map `CResBitmap::GetPixelColor` lets y = height through and `GetTintColor` blends row + 1, so
  near the bottom edge it reads in front of the picture (Torment.exe+47E888, now and then); `AreaTintLuma`/`AreaTintColor` keep our points off it. Probe
  `PSTF_LightMapEdge([on[, guard]])` -> points moved, builds, cells across, down, guarded (0 = the old reads, guard 1 = that read crashes every time).
  Test (needs that mod): `tests\ingame\mod_areas.lua`, run line in its header; prefix `pstfEdgeOff = true` = the crash. That mod's files are never changed or shipped.
- Gore (`[gore]`, `src/modules/gore/`, GemRB ScenePolish port): `CGameSprite::AddBlood(dir, type)` hook; gushes 3/4/5,
  artery 6, exploding death 7 become material effects (RESDATA.INI `armor` per animation, `data/hitarmor.tsv` from
  `python -I tools/hitmat.py` - re-run after a mod changes RESDATA - refined by `data/hitmat.2da` ANIM/ARMOR rows; EE
  animation ids go past 255: the exact id first, then its RESDATA section = id - 0xF000, `AnimSection` in `core/engine_names.h`; never the low byte). The BG2/IWD bodies of Planescape Torment: Encounters have
  their own ANIM rows (decimal id, `ANIM57920` = 0xE240): without one it counts as flesh. `python -I tools/hitmat.py audit [REGEX]` = every animation a creature uses with its material, races and names (after a mod).
  In-game check: `tests\ingame\gore_golem.lua` (maze constructs are METAL: no blood, no drips; run line in its header). Crits 10..17 keep their animation plus an
  exaggerated spray. Stains draw at the floor point (after `CInfinity::Render`, before objects: under the actors,
  lit by the lighting pass). Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\gore.lua -Env @{PSTF_TEST_TICK='1';
  PSTF_TBC_AUTOPARTY='1'} -Until 'gore: ok|TEST FAIL' -Close -Timeout 300`. Probes: `PSTF_GoreState()`,
  `PSTF_GoreHit(id, severity[, crit[, anim]])`. Deploy upgrades an existing ini (new keys get their defaults).
  Drips (`[gore] drips`; rules `DripRate`/`DripClock` in gore_logic.h): bleeding materials only (`Bleeds`), drops from
  75 % HP, 0.5 to 5 a second, each lands as a floor stain. (Blood painted on the sprite was tried and dropped: a pattern
  anchored at the feet and masked by the silhouette slides over moving limbs.)
  Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\gore_drips.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
  -Until 'gore_drips: ok|TEST FAIL' -Close` (Morte bone = none; `PSTF_GoreDrips(0)` = the toggle check). Probe
  `PSTF_GoreDrips([on])` -> bleeding in view, drops, on; log `gore: X (MAT) bleeds at hp/max, drips R/s` per whole drop/s.
  Looks (`gore_shader.h`, one quad per particle, `Shape::form`; user's rule: never cartoony; their reference is a dark-fantasy cover
  splash: near-black red, crisp ink-like, long thin streaks flung one way; no teardrops or glints): fine specks fly as thin streaks and big
  drops as lumpy blobs (`DropStretch` x 0.4 / size), each hit throws a tight fan of fast specks that land as long flicks with a bead at the
  end (`SplatStretch`, angle from the landing velocity), slow drops land as lumpy ink blots with a crown of thin spikes and specks all round; low-HP drips leave the body falling
  and thin (a streak) and splash wide; `gore_preview ... drips` draws them, chips and debris are tumbling shards (3 to 5 corners, a third thin splinters), lit on one face. The area runs y down and the
  viewport y up, so the quad's turn is flipped in Draw. Picture without the game (real shader, Mesa under Xvfb): `tools/gore_preview/`
  (build line in `gore_preview.cpp`; `compare.py floor|page` = the floor and a before / after page).
  Spells never count as critical hits (`BloodTypeFor`; Spiritual Hammer marks its damage as critical, 7 blows at once): they bleed by damage, the engine's own
  critical animation stays. Probe `PSTF_GoreSpells([on])` -> on, spell hits taken out, criticals drawn, drops thrown (0 = the A/B). Test: `tests\ingame\gore_spells.lua` (run line in its header).
- Deaths (`[deaths] gibs`, `petrify`, `elements`, live, on; pure `src/modules/deaths/death_logic.h`, module `deaths_module.cpp`, unit `test_deaths.cpp`): looks only, the corpse
  stays the engine's. Who died of what: the kill listener (`engine::combat`), gibs = below -8 HP by a melee type. The body's picture is changed as it is drawn
  (`BodyLook`), its frame by `SetDrawPose`. Engine fact: `MoveToBack` puts a creature under everybody the moment it dies, still standing; `SetKeepPlace` (frame.h) holds its draw back
  to its own depth while `Upright`. A body no longer drawn keeps its draw slot, so its pieces stay behind whoever is in front. Art `tools/death_art.py` -> `data/deaths`
  (BG2:EE SPBLOOD, SPCHUNKS; the gib sounds are Icewind Dale's, 0.07 s behind the weapon's hit and as loud as it: they start on the same tick and were 7 dB under it, so nobody heard them; test `tests\ingame\gib_sound.lua`); HD copies in the HD effects download. Pieces go with the corpse; the engine drops those corpses at a
  load and when the party leaves the area. Probes `PSTF_Deaths([gibs[, stone[, elements]]])` (13th value = draws put back in their place), `PSTF_DeathOf(id)`. Tests (run lines in their
  headers): `tests\ingame\deaths.lua`, `deaths_tbc.lua` (save 000000990), `deaths_travel.lua`, `effects_anchor.lua` (somebody in front and behind), `own_effects.lua`.
  Clips of a game window that may be covered: `tests\ingame\deaths_show.lua` saves the game's own picture every tick (`frames` rows of `record_config_media.ps1`).
- Occlusion map: 8 bit, so a shader compares slots with a margin (`> u_owner + 0.5`), else a creature hides its own effects. Guard `tests/tools/test_own_effects.py`.
- Whatever we draw after the creatures and that belongs to one asks `engine::CreatureDrawSlot(owner)` + `OcclusionTex` and the walls at its feet
  (`SoftSeg::slot/walls`, `Warp::slot`, `Quad::slot`). Slots go by creature id in draw order (`OcclusionSlotFor`), so self-lit creatures (Ignus), ones without a depth
  file and a game with the lighting off count too. The paralysis glow has its own mask (`kPulseMaskFs`: green = held one in front, red = somebody over
  it). Probes `PSTF_StatusFxPulse([on[, front]])` (front 0 = the old look), `PSTF_StatusFxPulseMask(x, y, w, h)`. Tests: `tests\ingame\pulse_front.lua`, `pulse_walk.lua`, `wall_glow.lua`, `effects_front.lua`
  + `python -I tools/front_check.py` (old | new sheet), run lines in their headers. Not gated: spell distortion warps (no owner).
- Particle occlusion (`src/engine/occlusion.*`, issue #2 "wrong z-index of bleeding, effects"): the composite
  priorities are fixed (gore air 40, lighting 50, gore glow 60, statusfx 65), so a poisoned or bleeding creature's
  particles drew over a creature standing in front of it. Every creature blit of the world pass is now re-drawn into a
  scratch RGBA8 with normal blend (no additive/glow flags) and its alpha writes `(slot+1)/255` into an R8 slot texture
  (last writer wins = frontmost creature); the gore and statusfx shaders discard a particle whose pixel is claimed by a
  creature that is not its owner (`u_owner`, gated by `u_occ_on`). The anchor is the originating creature: a particle is
  hidden only behind a creature drawn in front of its owner, never behind everybody. Every creature the engine draws is
  captured; only without the creature draw hook (`RenderingSprite`) is it the lighting's creature list, matched by the feet within 6 px; sprite alpha <= 0.5 and wall-clipped pixels claim nothing. The map is a per-frame texture, so
  it needs no depth values; probes read the last completed frame (a snapshot: list, blit-time transform and the map;
  `SpriteDraws` itself stays this frame's list only, or the lighting composite drew stale creatures with none in view).
  The capture runs only while gore or statusfx has particles to draw (`OcclusionWant`, kept for 1 s; log
  `occlusion: capture on|off`), so an empty screen re-draws no creature twice.
  No ini key: a bug fix restoring the intended layering, inside `[gore]`/`[statusfx]` which have their own toggles, and
  `PSTF_Occlusion(0)` is the A/B off. Probes: `PSTF_Occlusion([on])` -> on, ready, captured, w, h (the log line adds wanted);
  `PSTF_OcclusionAt(ax, ay)` -> the draw slot claiming that draw-space pixel; `PSTF_OcclusionSlot(id)` -> the owner's
  own slot (-1 when not captured). Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\particle_occlusion.lua
  -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'poccl: ok|TEST FAIL' -Close -Timeout 400` (slot map and
  per-creature column claims, A/B shots `logs\poccl_{off,on}.bmp` two ticks apart, the slot swap when the front
  creature crosses behind, and nothing carried over after the party travels to0402 once the poison expires).
- Particles behind walls (`src/engine/walls.*`; pure rules `WallCovers`, `WallStrips` in `walls_logic.cpp`, unit `test_occlusion.cpp`): the
  WED wall polygons that cover a particle's owner are drawn into a mask (RGBA8, one bit per polygon, 32 per pass at most) and the
  gore, statusfx and ground puff shaders drop the pixels under them (`WallHides`). Same rule as the engine's
  `CInfinity::FXRenderClippingPolys`: the feet against the polygon's baseline (its first two vertices); no baseline = always in front;
  flag 2 = off (a door's other position). Airborne particles go by the owner's feet, floor stains by their own point. A new particle
  pass must ask for its bits too. Not masked: spell distortion warps (no feet to go by). Engine spell pictures are clipped by the engine.
  WED file pointers are not 8-byte aligned: check them with `InFile`, not `PlausiblePtr`. No ini key; `PSTF_Occlusion(0)` = the A/B off.
  Probes `PSTF_Walls()` -> polygons, masks drawn, used in the last pass; `PSTF_WallAt(feet_x, feet_y, x, y)` -> hidden by the polygons, GPU
  mask bits; log `walls: AREA: N wall polygons hide particles behind them`. Test: `tools\launch.ps1 -Save 000700205 -Lua
  tests\ingame\wall_particles.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'wall_particles: ok|TEST FAIL' -Close
  -Timeout 60` (the player's save "occlussion effect test", AR0400; shots `logs\wall_particles_{on,off}.bmp`).
- Screen shake: `tests\ingame\screen_shake.lua` (save 000000990, env `PSTF_TEST_TICK=1`, `-Until 'screen_shake: ok|TEST FAIL'`): Elysium's Fires'
  shakes end (the spell re-arms a 1 px one while its pillars play, ~4-6 s, the same in real time: vanilla). Log `smooth: screen shake starts|still
  running|over`. Never call `PSTF_CenterAt` every tick in a recorded clip: the picture jitters (centre once).
- Turn-based APR + menu screens: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_apr.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_apr: ok|TEST FAIL' -Close -Timeout 400`
  (TNO 1 1/2 APR swings 2,1,2,1; the inventory mid-fight keeps fight and order). Probe `PSTF_TbcAttacks()` -> wanted,
  swung, APR x2 of the active creature; combat.log `APR` lines. Path preview vs engine walk: `tests\ingame\tbc_path.lua`
  (same env without AUTOPARTY, `-Until 'tbc_path: ok|TEST FAIL'`); probes `PSTF_PreviewPts(x,y[,id])`, `PSTF_EnginePath(id)`,
  `PSTF_SearchByte(x,y)` (search-map occupancy: a standing creature is 0x02, dear ground to the engine's search, not a wall).
  `PSTF_CenterOn(id)` (initiative card click). BG3 bar layout = a UI.MENU text transform (`src/modules/tbc/ui_layout.h`,
  log `tbc: BG3 layout: ...`); hotbar BAMs `data/override/PF*.BAM` from `python -I tools/make_ui_bams.py` (deploy copies
  them into `<game>\override`). `launch.ps1`/`deploy.ps1` close a running game: check `Get-Process Torment` first, the
  user may be playing.
- Menus in a turn-based fight (`MenuTick`, `HoldEffectClocks`, pure `HeldClockStep`): the world stands still and buffs keep their time on every menu
  screen. Engine fact: the map screen starts the world clock by itself, and each change of screen takes a tick off it (nine looked like a loaded game and
  ended the fight). Log `tbc: the world ran behind the menu screen: stopped`. Tests: `tests\ingame\tbc_menus.lua` (run line in its header, ~75 s), a buff
  through save, main menu and load: `tools\tbc_mainmenu.ps1` (~20 s; deletes only the save it made).
  Never take `now < last` for a loaded game, ask `ClockSaysLoaded`: nameless effects (Curse) lost their icon that way. Test: `tests\ingame\menu_curse.lua` (run line in its header).
- HUD across screens (`tests\ingame\tbc_screens.lua`, save 126, env `PSTF_TEST_TICK=1`, `-Until 'tbc_screens: ok|TEST FAIL'`):
  item icon aspect, Blessing status icon, hover card out of a fight, hotbar pages, bar after the inventory,
  nothing of ours on the options screen. Our menus (PSTF_BAR, PSTF_PORTRAITS, PSTF_STATUS, PSTF_TBC) are put on/off
  the stack every frame by Lua `pstfHudGuard()` (an engine bar pushed again goes over ours: `pstfHudRaise()` from
  its onOpen re-pushes ours). Probes: `PSTF_Status(id)` (icons + raw parent effects), `PSTF_IconSize(bam)` (frame 0
  of cycle 0: BAM V1/BAMC/V2), Lua `pstfStat`, `pstfHov`, `pstfBarPages()`. `src/core/gameres.*` reads override +
  chitin.key/BIF (BAM sizes, SPL/ITM icon and name). CGameEffect parent: +0x90 type, +0x94 resref, +0x9C flags.
- 9-member party (`[party] size` 7..9, 8 = default and recommended; also in multiplayer, where the host's size counts for all): the ninth place, the
  multiplayer arrays and messages (`src/engine/party_net.*`, `party_packet.h`, patches in `tools/party_patches.tsv`,
  `tests/tools/test_party_patches.py`) in `docs/PARTY8_PLAN.md`. Probes `PSTF_PartyLimit([n])`, `PSTF_PartyNet()`. The `party8*.lua`
  tests take `party.size=9` too, with save `000000201` (`tests\saves\000000201-PSTF-9-Party`) in place of `000000200`; only
  `party8_talk.lua` needs 8 and `000000200`. Two windows: `tools\mp\test_party9.ps1` (lobby, travel, leave and join, save; ~1 min).
  Nothing on screen overlaps or gets too small with 6 to 9 members (both layouts, seven screens, formations / Quickloot bar, status
  icons, plaque, magnifier, lobby rows, save rows): unit `test_big_layout.cpp` runs the menus' own Lua; a new HUD item at the bottom goes in there.
- Party of eight, how it was done: `docs/PARTY8_PLAN.md`; `python -I tools/party_refs.py [--list|--bounds]` lists every use of the
  CInfGame party arrays; `python -I tools/party_scan.py` lists 6-sized locals / "%d" names in the functions we patched.
  Tests (Hive): `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\party8.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
  -Until 'party8: ok|TEST FAIL' -Close -Timeout 200` (joins to 8, quick-saves = `000000001`), then with `-Save 000000001`:
  `party8_load.lua` (`-Until 'party8_load: ok|TEST FAIL'`), `party8_fight.lua`
  (env `PSTF_TEST_TICK=1; PSTF_TBC_AUTOPARTY=1`, `-Timeout 300`), `party8_screens.lua` (env `PSTF_DLG_TEST=1;
  PSTF_TBC_NOFIGHT=1`, `-Until 'party8_screens: ok|TEST FAIL|faulted'`: record/inventory/spells/map for all 8).
  Probes: `PSTF_Party/PartyNames/Trigger/CanSave/Formation/UnselectAll/ScreenCaches`.
  Dialogues and banters with 8 (`[party] player_series`, save guard; rules `party_rules.h`): `tools\launch.ps1 -Save 000000200 -Lua
  tests\ingame\party8_talk.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'party8_talk: ok|TEST FAIL' -Close -Timeout 600`.
  Probes `PSTF_PartySeries([0|1])` -> on, hooked, texts, lines, save-guard repairs; `PSTF_DlgSpeaker([quiet])` (who speaks the
  node on screen); `PSTF_Banter([frequency[, probability[, quiet]]])` -> frequency, probability, last picked member. Engine
  fact: a reply's actions are parsed once per cached DLG (reply +0xC0); with player_series every pick parses again.
  8-point formations (`[party] formation8`, tables `party_layout.h` kFormationPts/kFormationFace: the engine's 7 + our
  8th; GetOffsets + GetFacings hooked, the 8th rotated by the engine's RotateOffsets): `tools\launch.ps1 -Save 000000200
  -Lua tests\ingame\party8_formation.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'party8_formation: ok|TEST
  FAIL' -Close -Timeout 300` (points = engine rotation, facings, 11 real walks: 8th within 48 px of its spot unless blocked;
  `formation8=0` fails it at once: the toggle check). Probes `PSTF_Formation(f, angle)` (pts, rot, face, want, ids, calls),
  `PSTF_GroupMove(x, y[, f])` (the selection walks there in formation, as a ground click). Engine fact: members past the
  7th keep their current offset to the leader and their own facing (lin GetOffsets L401 / GetFacings). Open menu screens in
  tests with `e:GetActiveEngine():OnLeftPanelButtonClick(N)` (1 map, 3 inventory, 4 record, 5 mage, 6 priest),
  not `SelectEngine` (skips the screen's portrait update: empty record sheet).
  Screen objects with per-member arrays grown for 8 (party_patches.tsv): CScreenInventory ground-pile cache,
  CScreenMap markers. Stable 8-member save: `-Save 000000200` (`tests\saves\000000200-PSTF-8-Party`; the
  quick saves 000000001-* get overwritten by party8.lua). Spawned companions need their joining dialogue's
  own actions (Vhailor: `Polymorph(Vhailor)`, else the statue animation has no portrait/paper doll). `CheckSymbol` accepts bytes the party layout retargeted (manifest rewrite).
- Maneuvers (`[tbc] maneuvers`, `opportunity_attacks`; rules in `src/modules/tbc/maneuvers.h`, GemRB fork port): Run,
  Withdraw (party side only), Block, Trip/Knockdown on the hotbar (icons: `python -I tools/make_move_bams.py
  [--preview OUT.png]` from `graphics/move_*.jpg`; the engine's Guard button is left out),
  directed AI (`DirectedAi`: run to close, block when hurt and surrounded, 20 % takedowns), attacks of opportunity.
  Melee swings are Swing's Hit call **site 3** on Windows (Ignus' fire = site 1; roll log `(site N)`): the THAC0 / outcome
  filter sits there. Knocked down = op 0 AC -4 for 5 s (save vs death; +4 to hit it, gone with its round clock at its
  next turn start) via `engine::ApplyEffect` (DecodeEffect + vtable AddEffect); no op 39 (its sleep overlay). The pose
  is ours: `engine::PoseLying` holds the PST animation's die cycle (anim SetSequence vtable +0x170, cell frame +0x118),
  played backwards to get up, from the CGameSprite::AIUpdate slot hook (`InstallSpriteUpdate`), which also paces the
  armed swing (Trip, Knockdown and the weapon actions alike: half speed to the hit, 2x after; `SwingPace`, `ArmedSwingStarts`; combat.log `PACE` lines per tick: phase, updates, anim run/cycle/frame/seq). A trip hit plays the engine's armour hit sound
  (`PlayArmorHitSound`) and the target's damage sequence. Engine melee reach = Chebyshev cells (CAIUtil::CountSquares)
  + RANGE_FUDGE 1 while sprite+0x49BC is set; a reaction starts a new attack round (+0x48B2 = 0xFFFF) or it waits a
  whole round to swing. Withdraw walks: the walk/run cycle is chosen only in the anim's SetSequence (re-set on a flip).
  Path points are sparse waypoints; Ignus floats (no walk path: AoO caught a tick late, his update paused for the swing).
  `[tbc] no_push` = CheckBumpable redirected (2 call sites): combatants are never pushed in a fight.
  Block's look (pure `block_fx.h`, unit `test_maneuvers.cpp`; the user asked for WoW's Shield Block look): a faceted shell
  of light round the whole creature (10 sides, amber rim, faint warm inside) as soft additive strips
  (`engine::DrawSoftSegments`, add; the engine's lines only as a fallback): Shield fx = one 1.5 s effect when Block is
  taken (grows out of the chest, flashes, fades; nothing stays up while blocking: user's call), Sparks fx = sparks only on
  a stopped blow, on the attacker's side (Fx `ax,ay` = its feet; no facing getter). Taking Block plays a flourish on the
  acting PC: the attack cycle to its middle frame and straight back (`GuardPose::StartFlourish`). Guard pose (maneuvers.h `GuardPose`,
  `GuardUpdate` in SpriteUpdate): swung at while it blocks (the current creature or the AoO reactor, attack sequence,
  target = it), a PST character animation shows its attack cycle (`engine::PoseSwing`, anim SetSequence like PoseLying)
  up to the middle frame, holds it while the swing at it lasts (`kCalmTicks` 4 after it) and lowers again; its stacks gone or its turn = off at once (test
  `tests\ingame\tbc_guard.lua`, run line in its header: held at most 8 ticks after the swing; back to ready: `StandFromGuard` sets the anim's
  ready cycle itself, then the sprite's; the sprite's SetSequence alone left the attack cycle standing for good in game); hit points down or the
  engine's damage/die sequence = dropped (the engine's pain; ours if it set none), the same swing does not raise it again;
  an idle twitch that re-sets the cycle gets the swing back (`engine::AnimCycle`). Non-PST animations get no pose.
  Tests: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_moves.lua -Env @{PSTF_TEST_TICK='1'} -Until
  'tbc_moves: ok|TEST FAIL' -Close -Timeout 400` and `tbc_moves2.lua` (same, `-Until 'tbc_moves2: ok|TEST FAIL' -Timeout 600`:
  withdraw walk cycle, AoO swing, knock-down AC +4 / fall / get up, Submerge the Will icon + shield on the round clock,
  no walking in place). Probes: `PSTF_Maneuver(name)`, `PSTF_Stance(id)`, `PSTF_Aoo()`, `PSTF_Class(id)` (CLASS/SPECIFIC.IDS),
  `PSTF_MoveStats()` (13th = AI runs begun after it had walked: must stay 0), `PSTF_AnimProbe(id)` (run flag, cycle, frame, sequence), `PSTF_Pose(id)`,
  `PSTF_Guard(id)` (guard phase 0-3, frame, cycle length, counters raised/dropped/lowered),
  `PSTF_Attached(id[, quiet])` (PST attached spell objects: ticks to each end; 3rd value "kind:ticks;.."); env `PSTF_AOO_TRACE=N` (reach checks + reaction
  ticks); combat.log `MOVE`/`AOO`/`AI`/`PUSH` lines. Sounds `data/override/PFSND*.WAV` (Ogg in WAV, from the GemRB fork).
- Combat mode switch (`[tbc] turn_based`, `mode_key` 0x24 Home, `realtime_hit_chance`): the plaque button `pstfMode` in PSTF_BAR
  (BG3 layout: the bar's top-left corner, 128 px wide; classic: right of the bars, 150 px wide, 128 on a 1024 px screen; both 6 px
  clear of the engine's centred 752 px formations bar, so of the 690 px Quickloot bar too, test `tests\ingame\formation_bar.lua`, run line in its header -- in both it never moves while the bar opens and closes (the classic
  group lifts above an open bar, the plaque does not); art `make_hud_bams.py --only PFMODE` = the bronze plaque, the words
  "Turn-based combat"/"Real-time combat" are label `pstfModeText` (VOLLKORN, `pstfModeText()`/`pstfModeColor()`); hidden while the attack
  die's box shows (`pstfModeShown()`: its fill is see-through and it covers the spot; the box stays ~2.75 s per roll, so tests click only
  when `pstfModeShown()` and run without AUTOPARTY); a click plays
  `sounds\turn_based_enter|exit.wav` (button only: `kModeButton`, 6th PSTF_CombatMode value counts them); the classic layout keeps
  PSTF_BAR up out of fights for it) or the key asks for the other mode, taken on the next world tick (`SetTurnBased`: real time = `NoFights()` + the running
  fight handed back, saved to the ini). Lua `pstfTurnBased`, `pstfModeAt` (button rect). A fight's end re-selects the party's
  pre-fight selection when the lock left nobody selected (`SelectionAfterFight`, census.h; `engine::SelectSet`). Real time: the hover
  "NN%" is for the first selected party member. Probe `PSTF_CombatMode([mode[, who]])` -> turn_based running fights switches pending
  (mode -1 = the other one). Log `tbc: combat mode: ...`, combat.log `MODE`. Test: `tools\launch.ps1 -Save 000000126 -Lua
  tests\ingame\tbc_mode.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_mode: ok|TEST FAIL' -Close -Timeout 300`
  (real click on the button, no fight in 200 ticks of real time with a hostile beside the party = the toggle check, hit chance).
  The key reads `GetAsyncKeyState`, which injected SDL input does not set: the test uses the button and the probe.
- Hotbar numbers and switching (`[tbc] bar_uses`, live, on: one switch for all of them; pure `src/modules/tbc/bar_uses.h`): times memorised, stack size,
  charges, a weapon action's uses. Engine fact: a button's count (+0x294) and charges (+0x298) are written only for one that has them, so
  `PSTF_BarUses(0)` clears them before each SetState; `PSTF_BarUses(row)` -> "3;-1;..", raw "count,charges;..". Out of a fight the bar is read again as
  soon as another one is selected (`PSTF_BarWho()`, Lua `pstfBarFor`), not only once a second. The engine's Guard button is never on it. Test:
  `tests\ingame\bar_switch.lua` (run line in its header; at most 150 ms from the portrait click to the new bar, 830 before).
- Another mod's bottom bar (`ui_layout.h`): `SelectButton` = anything in WORLD_ACTIONBAR_LEFT that calls `showContextMenu(`; the BG3 layout needs at least
  four. Blizzard in Baator cuts the abilities button in two, the second half opens list 106 (the engine's innate spells, for which its own bar has no
  button): `ExtraBarLists` finds such numbers and the hotbar shows them with the abilities (Lua `pstfBarExtra`), else they were lost with the button. Log
  `tbc: another mod's bottom bar buttons open more lists ..`, `tbc: BG3 layout not applied: <why>`. Test (needs that mod): `tests\ingame\mod_bar.lua`, run line in its header.
- Hotbar keys (`pstfBarKeyTip`, `pstfBarKeyOn`, `pstfBarKey` in hud.cpp `kLuaBar2`; `on "F1"` items of PSTF_BAR): F1..F12 = the first 12 buttons
  of the page, Ctrl+F1.. the 13th on, Shift = description; keys in the keymap or used by mode_key / end_turn_key are left alone. `[tbc] bar_keys` (live, on): the key in the button's corner (`pstfBarTag<k>`,
  "F1", "C-F1"; `pstfBarKeyTagOn`: only while pressing it reaches the button). Engine facts:
  the UI gets a key before `CScreenWorld::OnKeyDown`; the engine's own F-keys need WORLD_CONTEXT_BAR open; that popup and our rows share one
  `CInfButtonArray`, so `pstfBarCollect` puts its state and scroll back (`pstfBarPopup`). Probes `PSTF_BarState()` -> state, scroll;
  `PSTF_BarKeyFree(n, ctrl)`; `PSTF_KeyMods()` -> alt, ctrl, shift. Log `lua note: hud: hotbar button N by key: ...`. Test (both layouts):
  `tests\ingame\bar_items.lua`. The clock over the pause gear is drawn under the BG3 mode plaque, so the plaque says the time
  (`pstfClockOn`): `tests\ingame\gear_time.lua`. Run lines in their headers; unit "big layout: the hotbar's keys".
- Journal/bestiary popups out of a fight (`[tbc] hide_journal`, 1): the engine's journal menus (vanilla `JOURNAL`,
  Book of Torment's `JOURNAL_NEW` family: `_MODE`, `_BESTIARY`, `_ORIGINAL` skins over it, plus the original-skin
  `JOURNAL_ORIGINAL`) cover the fight HUD. While a
  turn-based fight runs, `pstfJournalWatch()` (hud.cpp, called from `pstfHudGuard` every frame) steps them out: when
  the journal is the engine's screen (the button opened it, `e:GetActiveEngine() ~= e:GetEngineWorld()`) one more
  `OnLeftPanelButtonClick(2)` closes it the engine's own way -- screen and every menu over it; popping the menus alone
  leaves the engine screen up, a black frozen screen with the fight paused for good (the bug this replaced). The click
  goes only while the journal screen is the active engine (the button toggles: a click on the world screen would open
  it); a menu-only journal (pushed without a screen, or menus left over the world) is popped. Nothing comes back until
  the world screen is active again (the fight can end with the inventory, a load or the death screen up). Everything hidden is remembered in `pstfJournalHidden` (the
  order found) and comes back when the fight ends or the option goes off (live: `tbc.hide_journal`, under the Combat
  HUD feature): the journal button again plus the tabs over it, or the menus pushed back bottom first. Logs
  `hud: journal/bestiary hidden while the fight runs: ...` / `hud: journal/bestiary back after the fight: ...`.
  Engine facts (`tests\ingame\journal_toggle.lua` maps them): the journal button is left panel 2 and it toggles -- a
  second click closes the screen back to world; the bestiary tab does not survive a close (a re-open shows the book
  only, hence the tabs pushed back over it). The engine's `JOURNAL` menu's onopen pushes the BotN skin
  (`SkinsOptionsSliders[3][6]`, `JOURNAL_NEW` or `JOURNAL_ORIGINAL`) and the journal's Bestiary button pushes
  `JOURNAL_NEW_BESTIARY`; a fight does not start while the journal screen is up ("fight waits while a menu screen is
  up"). Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_journal.lua
  -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_journal: ok|TEST FAIL' -Close -Timeout 400` (its step 5
  switches the option off mid-run: the toggle check); the player's path with shots: `tests\ingame\journal_visual.lua`
  (`journal_probe.lua` maps the left-panel buttons to menu names).
- Hover card vs the engine's name/health over the head (`[tbc] hover_card` 0/1/2 never/fights/always, `head_text` 0 never /
  1 only where the card does not show that creature, `hover_subtitle` (class / Hostile line, off), `hover_level` ("Lv. N", off), `round_title` (off); rules `HoverCardShows`/`HeadTextShows` in hover.h): the engine draws that text in the
  UI pass (`uiHandleTooltip` -> `CInfGame::RenderCharacterTooltip`, call 140457DA8 redirected, `engine::InstallHeadTextFilter`;
  id -1 = draw nothing), so it lay over the HUD. Its tooltip stays on a creature a few frames after the card leaves it
  (`kCardLingerMs`). Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\hover_text.lua -Env @{PSTF_TEST_TICK='1'}
  -Until 'hover_text: ok|TEST FAIL' -Close` (head_text 1 with the card off = the toggle check; a real mouse on the game window breaks it). Probe
  `PSTF_HeadText([reset])` -> hook, shown, hidden, last id, card id, mode; log `tbc: head text over X: ...`.
- Turn order cards (`[tbc] card_death`, `card_grey`, `card_statuses`; pure `src/modules/tbc/card_fx.h`, unit `test_card_fx.cpp`;
  reference clip `build\ref\portrait_death\clip.mkv`, BG3 at 0:37-0:42, timings measured at 30 fps): a dead creature's card fills red
  (0.2 s), holds (0.2 s), falls 0.95 of its height while it fades (0.43 s, t^1.7), its gap closes from 0.96 s over 0.24 s (`CardRow`
  keeps it after the fight's order dropped it; no panel behind the row, so the gap shows the world); the active card grows over 0.13 s
  (ease-out) and the old one shrinks in 0.04 s (`GrowStep`, Lua `c.big`; reference `build\ref\portrait_grow`, the same video at 0:48 / 0:50); grey wash = turn done this round or cannot act (STATE bits as `LosesTurn`, knocked
  down, unconscious); statuses (`ShownStatuses`, 16 px, rows of 3) under each card (`pstfSt(100 + i, k)`). The falling card is its
  own menu PSTF_CFALL1..4 (menu opacity fades BAMs and text, never fills or mosaics: the falling face is `PFCARDRD.BAM`). Engine
  fact: item `greyscale` does not reach a `mosaic` (drawItem renders it with fixed flags 0x1008001). Cards move between world ticks
  too (`CardFrame` on draw-only iterations). Art `make_hud_bams.py --only PFSTRIP,PFCARDTR,PFCARDRD`. Probe `PSTF_Cards([quiet])` ->
  deaths, greys, dying now, fall menus, "ID:look:icons;..". Log `tbc: turn order card of X: grey, <why> | in colour | dies ...`.
  Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\card_fx.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until
  'card_fx: ok|TEST FAIL' -Close -Timeout 500` (its last step sets `card_death` 0 live: the toggle check). The last foe's death ends
  the fight, and the row with it: no fall for that one.
- Spell area preview (`[spellarea]`, `src/modules/spellarea/`; per spell table + evidence `docs/SPELL_AREAS.md`; pure rules
  `spell_area.h`: `kAreas` by projectile number, `kSingle` = takes one target; unit `test_spell_area.cpp` fails on a player spell in
  neither; GL `engine::DrawAreaGlow` (floor) / `DrawAreaShade` (post-draw), idea from BG2RadarOverlay, MIT, notice in `third_party/`).
  Engine facts: PST hardcodes nearly every spell's area in its projectile class, .PRO files are only used for the rest; range =
  dx^2 + (4/3 dy)^2 <= r^2 plus a line of sight from the centre. `python -I tools/spell_areas.py list [REGEX] | check` (SPL/ITM uses by
  projectile; `check` after a mod adds spells). Env `PSTF_AREA_LOG=1` logs every area search a spell makes (`spellarea: engine search:
  circle x,y r N by RVA filter EA.. found IDS`), probe `PSTF_AreaSearches()`; `PSTF_SpellArea()` -> on, res, area, takes ("+" = own side), frames,
  level; `PSTF_SpellAreaAim(caster, RES, x, y[, target])` aims without the mouse, no arguments = off. Tests (save 000000990): `spell_areas.lua`
  (every area spell cast, shown = searched; prefix `pstfAreaRest = true` = all the others, which must search nowhere), `spell_areas_odd.lua` (cones, facings, levels, to 6 px) and `spell_area_aim.lua` (hotbar + real mouse), run lines in their headers.
  One target ([spellarea] `single`, live): the same ring under the creature a single-target spell, item or attack is aimed at, and under the one an
  attack of the turn is on its way to (`LookSingle`, `tbc::AttackAim`; Cleave and Piercing Shot draw their own, `DrawActRings`). Probe
  `PSTF_TargetRing()` -> creature (-1 none), colour 0 foe 1 friend 2 helped, SPL / ITM ("" = attack), frames drawn; log `spellarea: ring under`. Test
  with the real mouse: `tests\ingame\target_ring.lua` (run line in its header; it switches the option off itself: the toggle check).
- Cursor hints on a party turn (BG3): the hover card no longer lists hit chance/AC/needs; "NN%" sits next to the cursor
  over a foe (plain cursor; Lua `pstfHov.aim/cx/cy`, log `tbc: hover X: N% to hit for Y`), and a move preview that leaves a
  foe's reach shows "Provokes attack of opportunity" above its distance (`PreviewProvokes`, same rule as the walk start; Lua
  `pstfTbc.aoo`, log `tbc: preview: X walking to x,y provokes ...` when the set changes). Test: `tools\launch.ps1 -Save
  000000126 -Lua tests\ingame\tbc_preview_aoo.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_preview_aoo: ok|TEST FAIL' -Close`
  (Withdraw clears the warning: the toggle check).
  The hover move preview waits while the turn's party member casts (`PreviewBlock`, path_line.h: cast order / item use,
  acting, spell still going off, its projectile in the air + 5 ticks, aiming); Lua `pstfTbc.pv` = the reason ("" = shown),
  log `tbc: hover preview for X: <reason> (action N)` on each change. Test: `tools\launch.ps1 -Save 000000126 -Lua
  tests\ingame\tbc_preview_cast.lua -Env @{PSTF_TEST_TICK='1'; PSTF_FEEDBACK_LOG='1'} -Until 'tbc_preview_cast: ok|TEST FAIL' -Close`
  (Dak'kon's Magic Missile: no line from the order until the missiles land, then it comes back).
- Turn control (`[tbc] turn_lock`, issue #4; pure `src/modules/tbc/turn_control.h`): who commands a party member's turn is the engine's own
  `CGameSprite::Orderable` (`engine::Orderable`: what SelectCharacter asks), checked every tick: `Control` Player / Engine (panic, confusion,
  berserk, charm, feeblemind: `Economy::engine_controlled`, ends by itself) / Helpless (turn lost, also mid-turn). `Hold` = what the
  turn still has in progress (order on its way, acting, spell not over by `TurnWaitsForSpell`, reaction): `MayEndTurn` / `MayOrder`. While no
  order is allowed `LockSelection` selects nobody: with an empty selection the engine drops clicks, hotbar and keys itself. New input of ours on a
  party turn must ask `OrdersOk()`. Lua `pstfTbc.locked/busy/canEnd`. A state bit can be stale as a turn begins, so a locked start is
  decided after `lose_check` (`unsettled`). Player's End Turn = `PSTF_PlayerEndTurn()` (button and key; false = refused); `PSTF_EndTurn()` is the
  test driver's: it asks at any time and comes once the spell is over. Probe `PSTF_TurnLock([on[, quiet]])` -> on, locked, orders, can end, control,
  hold, turns the engine took, lost, refused. Log `tbc: X is confused: the engine moves it ..`, `X: End Turn waits: ..`, `End Turn refused (..)`.
  Pause after a spell or item (`[tbc] spell_pause_ms`, 2000; `SettleClock`, `SpellWait::Settling` in economy.h, real ms without paused time):
  the hold stays `Spell` until it is over, AI turns wait too; `PSTF_TurnLock` 10th value = ms left. Test: `tools\itest.ps1 -Save 000000126 -Lua
  tests\ingame\tbc_spell_pause.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_spell_pause: ok|TEST FAIL'` (`tbc.spell_pause_ms=0` fails it: the toggle check).
  Tests: `tools\itest.ps1 -Save 000000126 -Lua tests\ingame\tbc_turn_lock.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_turn_lock: ok|TEST FAIL'`
  and `tbc_action_lock.lua` (same; Magic Missile and a melee attack), `tbc_multi_lock.lua` (save 000000990: Ice Knife aimed by real clicks); `tbc.turn_lock=0` fails both: the toggle checks.
- Walking into reach (`[tbc] too_far`; pure rules `approach.h`, fields `engine/reach.*`): while aiming (hotbar spell/item, or a foe under the plain
  cursor) the line ends where the creature will stop; not enough feet = red line, "Too far!" (Lua `pstfTbc.far`), and the order is refused with the
  action kept. Engine fact: a walk path is searched on a thread and only `AIUpdateWalk` takes it (sprite +0x4508), which we hold at 0 feet, so
  an order out of reach waited for ever; `Economy::Feed(.., pending)` sees the search (party turns only). Attacks with feet left still walk as near
  as they can. Logs `tbc: X: order RES at ..: N ft to walk into reach ..: too far|walks`. Mouse and HUD (`[tbc] click_through`, `engine/ui_point.*`): the
  engine's `uiIsPointOverMenu` takes every enabled item for solid, `ignoreEvents` or not; text over the world has `Thru(...)` in hud.cpp
  (`not pstfThru and (..)`), a new label of that kind needs it too. Probe `PSTF_OverUi([x, y])` -> plain, through. Test: `tools\launch.ps1 -Save
  000000126 -Lua tests\ingame\tbc_reach.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_reach: ok|TEST FAIL' -Close -Timeout 400`
  (`tbc.too_far=0` or `tbc.click_through=0` fails it: the toggle checks). Look of the line (`[tbc] path_glow`, `DrawPathFloor`, shaders in
  `soft_draw.cpp`): `tests\ingame\path_look.lua` (run line in its header).
- Turn Undead (`[tbc] turn_undead`, a maneuver, so turn-based fights only; pure rules `src/modules/tbc/turn_undead.h`, engine side
  `turn_undead.inl`, unit `test_turn_undead.cpp`): only priests from the character maker (class 3 and `sound::MadeCharacter`), never Fall-From-Grace
  (the user's rule). The button has no description: the game has only the name (strref 106520), and the user wants no text of ours there. Needs and uses the action. The rules are the
  engine's (the user's call, 2026-12-31; before it was the 2E table): `engine::TryToTurn` (`engine/turning.*`) calls `CGameSprite::TryToTurn` once per undead foe of the
  fight (GENERAL.IDS 4) in sight within half the visual range (`TurnReachPx`); its `rand()` call is redirected, so `FateOf` knows what it did: roll 0..3 + undead level against
  the priest's level (turned; 5 less = destroyed, an evil priest controls it for 60 s). It shows `SHAIR` itself (op 141, BG2:EE's `data/override/SHAIR.BAM`, PST:EE has none).
  Only the flight is ours: the engine's is an action counted in ticks of the creature's own AI, so a turned one gets op 24 panic (param2 1) for a round per priest level, on the PC that
  runs it (`NetMsg::TurnUndead`), and `DropOrders` takes the engine's action away. Controlled ones drop their orders too, as control begins and ends. Friendly undead are left alone
  (the engine's own mode would turn them too). The party AI does not use it. Mouse on the button (`pstfBarLayout` -> `PSTF_TurnHover(x, y, size)`, `tbc::TurnUndeadAim`) = its area and rings under whom it
  can turn, drawn as a spell area (`[spellarea] preview`, probe `PSTF_SpellArea()` -> "Turn Undead"). Icon `PFTURN` from `graphics/move_turn.jpg` (the user's skull) by `make_move_bams.py`; sound `ACT_06` = BG2:EE's
  (`sounds/turn_undead.ogg`, `sounds/README.md`), only when somebody was affected. Probe `PSTF_TurnUndead([id[, roll 0..3]])` -> may, undead in reach,
  "tries turned destroyed immune controlled", last attempt; `PSTF_Maneuver('turn')`; `PSTF_GroundFx(7, id)` = its light. In game: scenarios S193 (needs
  `with_ini.ps1 -Set 'mp.enabled=1'`, as S193c/d do; `tbc.turn_undead=0` fails it: the toggle check), S193b (Grace has none), S193c (evil), S193d (good, the
  same file). Two windows: not tested yet.
- Maneuver ground effects = filled noisy puffs (`src/modules/tbc/ground_fx.h`, `engine::DrawSoftPuffs`): Run dust burst +
  trail, Withdraw smoke burst + trail, knock-down dust. Look at them: `tools\launch.ps1 -Save 000000126 -Lua
  tests\ingame\tbc_groundfx.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'; PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='150'}
  -Until 'tbc_groundfx: ok' -Close` (TNO stands at ~572,475 of the half-size shot). Probe `PSTF_GroundFx(kind, id)`.
  Trip hits play the crushing armour sound (`PlayArmorHitSound(id, sym::kHitSoundCrushing)`, HIT_03<armor>).
- Delayed effects that arrived together are classified together (`SyncSpellOnsets`): a 75-tick onset timed with its
  spell's visuals resolves now (Stygian Ice Storm's 8d8 lands with the ice drop; log `..., with its spell's visuals`).
  Test: `tools\launch.ps1 -Save 000000990 -Lua tests\ingame\tbc_ice.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_ice: ok|TEST FAIL' -Close`.
  A projectile born outside its caster's turn flies on (`ProjectilePace`): `tests\ingame\tbc_ignus_fire.lua` (save 990,
  same env, `-Until 'tbc_ignus_fire: ok|TEST FAIL'`; Ignus' fire starts the fight and must land before his turn).
- Buff/debuff timing: `tools\launch.ps1 -Save 000000990 -Lua tests\ingame\tbc_decay.lua -Env @{PSTF_TEST_TICK='1'} -Until
  'tbc_decay: ok|TEST FAIL' -Close -Timeout 600` (Blessing, Vilquar's Eye, Curse, Prayer, Submerge: on in the cast turn,
  icon -1 per owner turn start, gone on the right turn). `ChangeStat` is queued: set levels before the fight starts.
- Buffs: PST attached spell objects (op 375: Submerge the Will, shields) end on their own world-time stamp (+0x3FC),
  outside the effect lists: `ShiftEffectClock` moves them too. Their effects (and Power of One's) have no parent
  resref: `AttributeOrphans` (status.h) gives them the spell seen on its way (a delayed effect with a parent).
- All spells: `tools\make_spell_save.ps1` builds `tests\saves\000000990-PSTF-AllSpells` (Grace joins, 3M XP, TNO knows
  every mage spell, Grace every priest spell; `C:AddSpell`) and copies it to the save folder; `tools\install_test_saves.ps1`
  copies `tests\saves\*` there on a new machine. `tools\spell_suite.ps1 [-Only SPWI119,...]` casts every spell in a fight
  (`tests\ingame\tbc_spells_all.lua`, ~17 min, `-Trace` logs the caster's action/aura/attached objects) and writes
  `tests\unit\spell_results.h` (only when the run passed); `test_spells.cpp` needs `ok` = a real engine cast for every
  spell in `tests\unit\spell_table.h` (`python -I tools/spell_list.py`, also `tests\ingame\spell_list.lua`). A new spell
  (mod) = re-run both. The suite raises levels (TNO 20, Grace 14), casts area spells at the creature (a scripted
  `SpellPointNoDec` at [x.y] is dropped by the engine for most), removes each spell's effects after it (Fist of Iron's
  op 60 spell failure fails every later cast), jumps the caster beside a foe > 20 ft off, retries a miss once.
  Outcome columns per spell (log line + spell_results.h): `st` derived stat deltas, `state` new STATE bits, `icon` the
  spell's status icon (rN:buff|debuff) at the end of the caster's turn, `chp`/`cst` caster HP/stats; the foe always fails
  saves (`-Saves pass`: always saves) and has 1000 max HP. Plan per spell: `docs/SPELL_TEST_PLAN.md`.
  Probes: `PSTF_Stat(id, stat...)` (any derived stat by STATS.IDS number via CDerivedStats::GetAtOffset, one "v,v,.."
  string), `PSTF_SetHp(id, hp, max)` (max = base max HP too: the engine clamps HP to max), `PSTF_Status(id[, quiet])`
  (count, "RES BAM strref rN buff|debuff;" list), `PSTF_State(id[, quiet])`. Probes: `PSTF_Casts(id)` (the engine's "casts" feedback count; the FeedBack hook is on with tbc, env
  PSTF_FEEDBACK_LOG also logs every FeedBack), `PSTF_Action(id[, quiet])` (action, busy, path; the log line adds
  SpellPST's cast flag and aura counter), `PSTF_Unapply(id, RES)` (CGameSprite::UnapplySpell + attached objects end).
  Engine facts: the casting aura (sprite word +0x46A8, -1 = may cast) counts the caster's own AI ticks up to
  ROUND_LENGTH (DoAction); the round clock steps it at turn start (`StepCastAura`), else a caster casts every few turns.
  A cast with no casting time (Identify) never shows its action to the economy: its cast feedback spends the action.
  Long casts (Rune of Torment, speed 9) are not cut by the one-round attack limit (`IsCastAction`, 4-round cap).
- Dialogue ability rolls (`[dialogue] rolls`, `src/modules/dlgroll/`, rules in `roll_logic.h`): a reply the engine hides only
  because the Protagonist's STR/DEX/CON/INT/WIS/CHR is too low is listed greyed out (`show_text=0`: dots for letters; `one_per_stat`: the same words for a low and a high ability = one line, the ordinary reply is back after a failed roll, Lua `pstfDlgTwin`; `rolls=0` + `show_locked=1`: listed but dead, test `tests\ingame\dlg_locked.lua`); clicking it opens the BG3 roll panel
  (d20 + floor((ability-10)/2) vs max(10, (needed-10)*2), nat 20/1). A win re-evaluates the node's replies with the engine's
  own `CGameDialogReply::Hold` and the ability set to the needed value (that node only). Hook: `CGameDialogEntry::Display`;
  `Hold` is called directly (its only caller is Display). Panel timing follows `sounds/check_success.wav` (starts at the
  throw: land 2.0 s, bonus 4.4 s, pop 5.3 s, banner 6.25 s; failure banner 7.0 s). Art: `python -I tools/make_dice_bams.py
  [--only NAME,..] [--preview OUT.png]` -> `data/override/PFD*.BAM` (BAMC, palette alpha). DLG conditions:
  `python -I tools/dlg_checks.py dump DLGNAME [REGEX]` / `scan [--start]`. Test: `tools\launch.ps1 -Save 000000126 -Lua
  tests\ingame\dlgroll.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'dlgroll: ok|TEST FAIL' -Close -Timeout 200`
  (DSKELW's STR-gated "pry out the joint bolts": fail, leave, re-enter, win, pick; shots `logs\dlg_*.bmp`). Env
  `PSTF_DLG_TEST=1` runs Lua `pstfDlgTest()` every main-loop iteration (dialogue holds the world still). Probes:
  `PSTF_DlgState()` (rolls, overrides, engine reply numbers, conditions, abilities), `PSTF_DlgNode()`, `PSTF_RollForce(n)`
  (next natural d20 of any roll panel), Lua `pstfDlg.rows`, `pstfDr` (panel), `pstfDlgFakeMouse`. Engine facts: reply flags +0 (1 text, 2 cond,
  8 end), number byte +0xA4 (-1 hidden), condition text +0xA8; CGameDialogSprite +0x54 = dialogue running.
  Other UI mods (Book of Torment v2.2: WORLD_DIALOG is a stub that pushes one of four skin menus): every global
  `getDialogEntryText*` gets the roll-row check (BoT's SDB/TTON skins draw rows with getDialogEntryText2/3; log
  `dlgroll: roll rows also handled in another UI mod's reply function(s): ...`; BoT's setDlgResponsesColor skips roll rows), and every menu with a
  `table "dialogTable"` list gets its own die `pstfDlgIcon<n>` placed from that list's area x (`dialog_lists.h`; log
  `hover die added to N dialogue list(s): MENU (x X), ...`; vanilla = WORLD_DIALOG x 226). Unit `test_dlgroll_ui.cpp`
  (BoT-shaped menus; runs the chunk in Lua 5.2 with BoT's text functions).
  Other UI mods at load (`core/ui_mods.h`, unit `test_ui_mods.cpp`): log `menu: other UI mods in UI.MENU: ...` (BoT by its
  `--g-bt_` marks, HGO by its `A7_..._LABEL` option rows; says when BoT's options button `--g-bt_1 (` is missing = HGO went
  in first). Our menu text starts and ends with marks (`pstfMenuOurs` = 1, then 2); a second after a load, log `menu:
  pst_forever menus loaded` or `... NOT loaded` / `... only PARTLY loaded` (+ an on-screen line): the check for
  "the combat HUD is gone with mod X" reports.
- Roll panel (`src/modules/rolls/`): the d20 rule + timeline (`d20.h`) and the PSTF_ROLL menu (`roll_panel.cpp`) shared by
  the dialogue and lock rolls; a module opens it with Lua `pstfDrOpen{title, ab, card, mod, dc, roll, done, alive, back,
  note, pause}` (see roll_panel.h). Lock rolls (`[locks] rolls`, `src/modules/locks/`, rules `lock_rules.h`, adapter
  `engine/locks.*`): the ExecuteAction calls of PickLock/BashDoor are redirected; at the lock a party member waits
  (ACTION_NORMAL) while the panel is up (world paused), then the engine's own action runs with its UtilRandInt call site
  forced, so triggers/sounds/XP stay the engine's. Difficulty 100 = key only (vanilla, no panel). Test:
  `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\locks.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until
  'locks: ok|TEST FAIL' -Close -Timeout 240` (the Hive door ar0400d1: fail, blocked retry, bash, key-only; shots
  `logs\lock_*.bmp`). Probes: `PSTF_Locks(actor, radius)` (id:door|box:locked:difficulty:x,y:name), `PSTF_SetLock(id,
  locked, difficulty)`, `PSTF_LockState()`, `PSTF_LockForget()`; log `locks: ...` per approach/roll. The saves on disk
  have no containers in view (Hive outdoor = doors only); a door's script name is +0x5E8, a container's +0x478.
- Roll panel: a click on the die itself rolls, as the Roll Dice button (`pstfDrDieHit`, an invisible button over the resting die,
  enabled only while a roll can be made; Lua `pstfDrRollClick(how)`, log `lua note: roll panel: rolled by die|the Roll Dice button`).
  `die3d.lua` rolls by a real click on the die (PSTF_Input at `pstfDr.dx, dy`).
  A click on the panel while it rolls skips to the result (`pstfDrSkip`, from 300 ms to the result hit): the clock goes to where
  `check_*_skipped.wav` starts in the full sound (`RollTiming::kSkipOk` 5373, `kSkipFail` 5672; `tests/tools/test_roll_sounds.py` measures it), watchers follow
  (`NetMsg::RollSkip`). Test: `tests\ingame\roll_skip.lua` (run line in its header); log `roll panel: skipped by ..`, `rolls: skipped: sound ..`.
- Real-time 3D d20 (`[rolls] die_3d`, default 1): motion/geometry pure in `src/modules/rolls/die3d.h` (faces, numbers
  and rest poses equal `make_dice_bams.py`'s; unit `test_die3d.cpp`), GL in `src/engine/die_draw.cpp`, drawn from the
  die item's `frame lua` (drawItem evaluates it mid-UI-pass: flush, draw, restore, so later items stay on top), frame 174
  of PFD20 = blank; the BAM is the fallback. Number atlas `data/d20_numbers.bin` (`make_dice_bams.py --only D20NUM`,
  deployed to `pst_forever\assets\dice\`). Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\die3d.lua -Env
  @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'die3d: ok|TEST FAIL' -Close` (shots `logs\die3d_*.bmp`; Lua
  `PSTF_DIE3D = false` = the toggle check). Probe `PSTF_DieState([1])` -> on/off, draws, failures, centre pixel, why.
- Hotbar with long lists + right-click + hidden maneuvers: `tools\launch.ps1 -Save 000000990 -Lua tests\ingame\tbc_bar2.lua
  -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_bar2: ok|TEST FAIL' -Close` (shot `logs\bar2_desc.bmp`). The engine shows 10 of a
  list longer than 12 (scroll arrows in slots 0/11, `CInfButtonArray::pList` + scroll index +0x2264; a list of exactly 12 has no arrows: `mageScreen:
  UnmemorizeSpell(level, 0)` makes one in a test): probes `PSTF_BarCount()`,
  `PSTF_BarScroll(index)` -> first, last slot. Right-click = `OnRButtonPressed` (engine spell/item description); maneuvers
  open our `PSTF_DESC` (Lua `pstfMoveDesc`). Engine quirk: list slot 11 (button type 56) right-clicks index start + 22
  (lin 35F620 L165/L213); `PSTF_BarShift(slot, on)` shifts the scroll index around that one call (hud.cpp `pstfBarRClick`).
- Stuck walkers / smart paths (`[tbc] smart_paths`, pure `src/modules/tbc/walk_watch.h`): the engine's path runs through
  standing combatants (a party walker's search ignores the party: real time would bump them; `no_push` and the turn keep
  them still), the blocked step waits / steps back and re-asks the same path. Every new engine path of the walker whose
  turn it is gets checked in pixel geometry (`FirstBlocked`: the engine walks a pixel line from its exact position, a cell
  edge steps into the next column) against footprint bytes 0x01/0x70 with GetCost 255; a blocked one is walked round:
  our A* (unsmoothed `FindCellPath`, `WalkLegs`), one engine `MoveToPoint` per leg, each planned from where it stands, a
  leg whose engine path still clips someone becomes one cell; an attack is ordered again at the end (`Attack(PlayerN)` /
  script name); an unreachable spot -> `NearestReachable`, nothing nearer -> the walk ends. combat.log `WALK` lines,
  log `tbc: X stuck walking: ...` (30 ticks with a path within 24 px: bump flag, wait counter, terrain[8], next-step byte,
  who stands near). Probes `PSTF_WalkProbe(id)`, `PSTF_WalkStuck()` -> ticks, reports; `PSTF_SmartPath([0|1[, 0|1 = lay ways, follow the line shown]])` -> on,
  re-routes, walks ended, arrived; `PSTF_LiftProbe(id)` (occupied cells round it before/while `SearchMapLift` takes it out);
  combat.log `WALK ... path check` (each new engine path: free / blocked at) and `WALK ... plan from` (cells, bytes and
  costs the planner saw on its first leg). Engine facts: sprite +0x4644 bump flag (search map 0x0E counts if 1, else 0x70),
  +0x4658 blocked-step wait (party waits up to 24 ticks), `SearchMapLift` takes out only the walker's own count.
  Tests: `tools\launch.ps1 -Save 000000200 -Lua tests\ingame\tbc_crowd.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'}
  -Until 'tbc_crowd: ok|TEST FAIL' -Close -Timeout 700` (off: stuck reports = the bug and the toggle check; on: none, detours
  arrive; ordered onto the foe: never stuck) and `tbc_crowd_hive.lua` (save 126, same env, `-Timeout 400`).
  Swarm mates (`MatesLift`, `MateSpots`, `SmartNextLegs`): a mate that walks is no wall, the spot it will stop on is taken. Planned paths
  never cut a corner past a blocked cell (`CornerCut`: the pixel walk clips it, the walker turned round). An AI goes round the crowd only
  if its feet last, else up to it (`CrowdWalkFor`); no engine path for 10 ticks = we look for a way; a walk that ends attacks whoever is in
  reach (`SmartReattack`). Test: `tools\itest.ps1 -Save 000700077 -Lua tests\ingame\tbc_swarm_path.lua -Env @{PSTF_TEST_TICK='1';
  PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_swarm_path: ok|TEST FAIL' -Timeout 500` (12 rats on 3; one line per foe turn: walked, way back, nearest foe).
  A leg whose engine path runs through somebody gets our way laid into it (`LayWay`, log `our way laid into it`), no stop on the way; one-cell legs (log `one cell, to`, a
  stop after each: the stuttering Trelon) are left for multiplayer, end once past the creature (`PastBlock`) and are not counted as legs.
  Script walks home (`GoHomeInFight`, `StayInFight`, economy.h): an enemy's script sends it back to its saved place (`ReturnToSavedPlace`) as soon as its own See() finds
  nobody, in a fight too, so it ran to and fro (Starved Dogs, Trelons); in a fight with a foe it knows of it attacks instead, and a way round keeps the attack queued behind
  a `MoveToObject`. combat.log `AI .. stays in the fight`. Probe `PSTF_StayInFight([on])` -> on, walks back left out, attacks ordered (0 = the A/B). A whole fight that
  plays itself, judged for stutter and back and forth: `tests\ingame\walk_brawl.lua` (run line and prefix keys in its header).
- Attack spots (`[tbc] attack_spots`, pure `src/modules/tbc/attack_spot.h`, idea from BG Pathfinding Redux, MIT, notice in `third_party/`):
  the walk round the crowd ends on the cell in reach (`HitTest`: weapon reach + line of sight) with the least walk + `GapCost` + opportunity
  attacks; it stops early once in reach; no free spot = an AI takes another foe it reaches this turn. combat.log `WALK .. attack spot`.
  Cranium rats (`[tbc] rat_pass`, RACE 10 on the hostile side, turn-based only): the others' counts are lifted (`engine::FootprintLift`) for a
  rat's search (`InstallSearchAround`: CChitin::Update calls SearchThreadMain on the game thread), its steps and our plan; spots
  under a rat are `Covered`, a way is cut where the feet end (`CutAtFeet`), a rat caught on another gets off (`StepOff`).
  Probes `PSTF_AttackSpots([on])` -> on, chosen, early; `PSTF_RatPass([on][, id])` -> on, ways over, got off, turns ended on one (must
  stay 0), passes, on one now. Tests: `tests\ingame\tbc_ratpass.lua` (save 000700077), `tbc_spots.lua` (save 000000200, Nordom); run lines and
  toggle prefixes in their headers.
- Enemy walk animation (no gliding) + AI Run by path length: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_walk.lua
  -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_walk: ok|TEST FAIL' -Close -Timeout 300`. Engine fact: an AI's
  Attack chase turns running off every tick; re-setting the walk sequence each time froze its frame (ForceRun now only
  re-sets when the cycle 4/5 must change). combat.log `AI ... path X ft of 31` lines.
- Inventory potions in fights (`[tbc] inventory_items`; rule `InventoryUse` in economy.h, hook `engine::InstallInventoryUseHook` on
  `CScreenInventory::ApplyItemOnSprite`, symbols.h kRvaInvApplyItem): the engine drinks a potion (item flag 0x4000, target 1/5) straight from
  `DrinkPotion` with no UseItem action; in a fight it is the action of the one whose turn it is, anyone else is refused (log `tbc: X drinks an item
  from the inventory` / `may not use an inventory item now`). Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame	bc_inventory.lua -Env
  @{PSTF_TEST_TICK='1'} -Until 'tbc_inventory: ok|TEST FAIL' -Close` (`PSTF_InventoryUse(0)` = the toggle check). Probe `PSTF_InventoryUse([on])` ->
  used refused on action_used. Lua: the inventory's character is global `id` after a portrait click there (`CScreenInventory::OnPortraitLClick`),
  `characters` is keyed by sprite id and its equipment items carry no resref (match the `icon`); in a fight the portrait click is wrapped
  (hud.cpp), tests call `pstfOrigPortraitL`.
- Switching to real time mid-fight (`[tbc] handback_attack`, `HandBackOrders`, rule `HandBackFor` in census.h): each turn end cleared the AI's
  actions and the nudge re-ordered the idle ones, so a script that attacks only once (on a trigger) stood still after the switch; at the hand-back
  every idle non-party combatant gets the nudge's attack order (log `tbc: X idle at the hand-back to real time ...: ordered ...`, combat.log
  `MODE`). Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_handback.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until
  'tbc_handback: ok|TEST FAIL' -Close -Timeout 400` (a thug with its scripts cleared; its first half is the toggle check). Probe `PSTF_HandBack([on])`
  -> on backs ordered busy left. Hive thugs' own scripts attack every cycle, so they never showed it.
- Reform Party with 8 (`pick_party.h`, a UI.MENU transform of the party module): WORLD_PICKPARTY's six slots become one per member but the Nameless One (never listed; the engine's pick list
  holds 10 ids). The engine's six slots keep their own x (252..669, its own spacing); extra slots continue its last step (84: 753, 837), and the Remove/Done buttons, the menu's width and the
  confirm panel / help text move right with the row (the engine's gap 96 and margin 34: 7 slots = button 929, menu 1108; 8 = 1013, 1192) — the old layout re-stretched the row leftwards (uniform
  83, right-aligned at 827), which left the engine's slots off the menu's art and pushed the extra slot against the buttons. Test: `tools\launch.ps1 -Save 000000200 -Lua tests\ingame\party8_reform.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until
  'party8_reform: ok|TEST FAIL' -Close` (log `party: Reform Party menu has 7 portrait slots`).
- Classic bottom bar with 8 or 9 (`ui_layout.h` `ClassicBarBig`, added after tbc's BG3 transform in init.cpp; up to six members = the engine's own areas,
  more = the buttons move out up to 85 px each way over the background pieces PFBARL/M/R.MOS of `tools/make_bar_mos.py`, groups 63.75 (4:3) to
  85 px; Lua `pstfBarSlot(p)`, `pstfBarShift()`; items are named `pstfClassic*`: `pstfBar*` is the hotbar's): `tests\ingame\party8_bar.lua` (run line in its header, needs `tbc.bg3_layout=0`; with 1 it fails: the
  toggle check; log `party: bottom bar has 8 portrait slots`; eight places for any party size: `tests\ingame\party8_bar_small.lua`, save 126, run line in its header).
- Moving a menu item: `Infinity_SetArea` leaves its `boundingPoints` (click shape, made menu coordinates once at load) behind, so a moved
  wheel button takes no clicks; use `PSTF_MoveItem(name, x, y, w, h)` (`engine::MoveUiItem`, party module) for such items. `party8_bar.lua` clicks them.
- Save/load lists with 8 portraits (`engine/save_portraits.*`, `modules/party/save_list.h`): `tests\ingame\party8_saves.lua` (run line in its
  header; log `party: save list row N: ...`). The load screen's Back goes to the main menu; `optionsScreen:SaveGame` from there crashes the engine (vanilla too).
- Search and sort on the Load and Save screens (`[menu] save_search`, on, live off only: on needs a start; pure `src/modules/menu/save_search.h`, install
  `menu_title.cpp`): the LOAD/SAVE list is pointed at `pstfSaves.<MENU>.shown` (game row numbers to show) with our variable `pstfSaveRow<MENU>`;
  `gameSaves.files` and `currentSave` are never changed, so every button and popup (and `saveScreen:SaveGame`'s row number) stays the game's.
  `pstfSaveSync` (first item before the list, and the list's own actions) keeps the two variables in step; rows read `pstfSaveOrig(menu, rowNumber)`.
  Place in the list (`save_scroll`, live, needs `save_search`; in game `tests\ingame\save_scroll.lua`): the list's `scrollbar func` (engine fact: Lua called after each draw of a list or text with
  position, height, content height; a returned number = the new position, nil = the engine's; every menu push sets positions to 0) puts it back after `onOpen`;
  log `menu: save list LOAD opens where it was left: N of M px`.
  The list gives up 44 px at its top for the band. Kept searches and places: `<DataDir>/save_search.txt`; probes `PSTF_SaveSearch(menu[, text, sort])`,
  `PSTF_SaveTime(folder)` (save folder time, newest first), `PSTF_SaveFold(text)`. Log `menu: save search box added to LOAD SAVE` (or why not) and
  `menu: save search MENU: N of M rows shown ...; text fields: ...` (the row fields the engine gives). Unit `test_save_search.cpp` (runs the Lua);
  in game `tests\ingame\save_search.lua` (run line in its header).
- Outlines on HD creatures (Baldur.lua `Use Sprite Outlines`, `Use Character Highlights`): the engine's blit runs with draw tone 5 (dark rim) or 7
  (highlight); a replaced creature is queued with the plain shader and `DrawOutline` (hires_sprites.cpp) draws the line from the finished HD picture.
  Test: `tests\ingame\hires_outline.lua` (run line in its header). Probe `PSTF_HiresOutline([fix[, measure]])` -> rims, highlights, px (fix 0 = the
  old way, the toggle check).
- Options window install notes: only the Torment.exe hash is cached in config_tool.ini, the downloads are looked for at every start and when the
  window comes to the front. `pst_forever_config.exe --installed` prints what it sees; `tests/tools/test_config_installed.py`.
- Level-up icon (`[menu] level_up_corner`, off, live; `src/modules/menu/level_icon.h`, spot inside a portrait group `LevelSpotLua` in `ui_layout.h`): a layout of
  ours keeps the icon where UI.MENU has it (Argent77's Level-Up Icon Tweaks moves it to the portrait's corner), never at a fixed spot. Test in every layout:
  `tests\ingame\level_icon.lua` (run lines in its header; log `menu: level-up icon ..`). Engine fact: a click on it opens the Level Up screen (`CHARGEN_PROFICIENCIES`).
- Small UI additions (`tests\ingame\qol_ui.lua`, run line in its header; classic bar under `with_ini.ps1 -Set
  'tbc.bg3_layout=0'`; the Empty hint's own tick under `-Set 'locks.rolls=0'`: n == 95/110 then prove the hint
  clears without the rolls' Tick):
  Baldur.lua switches in the in-game panel (`PanelLuaKeys()` in options_logic, fields in `engine/game_options.*`: write the CInfGame
  field + `Infinity_SetINIValue`), the Reveal details button (`[tbc] reveal_button`, `worldScreen:SetHighlightEnabled`, CIRCBUTT 10/15),
  the mode button staying put for an open WORLD_QUICKLOOT (BG3: the bar's left corner; classic: right of
  it, clear of the wider formations bar too, while the rest of the classic group lifts above the open bar, the Reveal
  magnifier right of the plaque with an 8 px gap and its centre on the bar's (above the plaque only on a screen too narrow
  for the two side by side); `pstfQuickLootRect`; log `lua note: hud: Quickloot bar ...`), empty containers outlined
  grey (`[locks] container_colors`, `engine/containers.*` on Render's one OutlinePoly call; rule
  `ContainerOutlineColor`; the grey 0x808080), pointing at an empty one says so with 'Empty' beside the cursor
  (the engine's pick, CGameArea +0x244, `TakeHoveredContainer`; the hint's own tick handler "container hint",
  registered with the container colours and not with the rolls (the hint shows with locks.rolls=0 too), sets
  `pstfCtnEmpty`, the label
  `pstfEmpty` sits in PSTF_REVEAL — that menu is align left top with no size of its own (item areas are screen px)
  and `pstfEmptyTick` lays out the label every frame, the magnifier button has its own layout (`pstfRevealLayout`, run
  by the button's enabled); turning the colours off with a hint up clears it on the next tick, so it cannot stick; log
  `locks: container X empty
  under the cursor: Empty hint by it`). The containers that hold something get no wash of ours: the engine's own
  highlight tint (Render's v66, SetTintColor's yellow 0xFFFF00 under the highlight) is the yellow signal — a
  soft-puff wash was tried and dropped (a glow patch, and any sprite tint goes through the area's ambient anyway).
  Probe
  `PSTF_ContainerColors([on])` -> on, outlines, changed, last id, items, engine colour, colour; log `locks: container X outlined ...`.
  Engine fact: PST:EE has no SNEAKATT.2DA, so Baldur.lua's 3E Thief Sneak Attack alone removes backstab (Hidden Gameplay Options
  brings the table); left out of our windows.
- Litany of Curses (op 358 queues RunningAttack(Morte) every AI update, no STATE bit): `tools\launch.ps1 -Save 000000990 -Lua
  tests\ingame\tbc_litany.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_litany: ok|TEST FAIL' -Close -Timeout 400` (foe beside TNO targets Morte).
- Missile of Patience: `tools\launch.ps1 -Save 000000990 -Lua tests\ingame\tbc_mop.lua -Env @{PSTF_TEST_TICK='1';
  PSTF_FEEDBACK_LOG='1'} -Until 'tbc_mop: ok|TEST FAIL' -Close` (3 shots, then gone). Probes `PSTF_Cursor()` (CInfGame
  +0x78B8, 20 = a hovering missile waits), `PSTF_MopFire(caster, target)` (a target click: caster +0x5124 = id+1).
- Spell glow at night: `tools\launch.ps1 -Save 000000990 -Lua tests\ingame\lighting_hammer.lua -Env @{PSTF_TEST_TICK='1';
  PSTF_TBC_NOFIGHT='1'} -Until 'lighting_hammer: ok|TEST FAIL' -Close` (shots `logs\hammer_night_<lit|off>_NN.bmp`; prefix
  `pstfHammerRuns = {{'night','lit'},{'night','x','fx_soften',0},...}` for A/B). `DayNight(12)` does not change the tint
  in a running area. Engine facts: effects are added untinted; `fx_soften`'s screen blend ignores the night tint, so it is
  day-only (`SoftenAt`).
- Spell visuals lit vs vanilla, night and day: `tests\ingame\lighting_spellfx.lua` (save 000000990; a generated copy with a
  prefix `pstfFxList = {{'Nameless','SPWI803',2803,'foe',260},...}`, `pstfFxModes = {{'night','alt'},{'day','alt'}}`,
  `pstfFxEvery`, `pstfFxTrace = 'A0,SP2'`, `pstfFxSets = {nomask={'untinted_fx',0,1}}`); mode `alt` shoots each tick lit
  and the next drawn frame with our pass off (same animation frame), `raw` = debug 7 (emissive capture), `untint` =
  debug 8 (red untinted cover, green unlit cover). `python -I tools/fx_sheet.py [--crop L,T,R,B] [--scale K]
  [--ticks ..] [--only RES]` -> `logs\fx_sheet_<RES>.png` (columns lit/off). `PSTF_LightTrace('A0,SP2')` takes a
  comma list and logs each draw's colour (DrawColor, `kVaDrawColor`) too.
  Engine facts: every cell draw decodes into a scratch-surface region (`kVaScratch`); the batch flush uploads and
  resets it, so a re-draw after a flush must put the region back (gl_world `redraw`), or it samples another object
  (was: a creature inside Spiritual Hammer, an Ignus over Ignus). Palettes get the night tint only with draw flag
  0x10000 (creatures 0x300C0); most spell BAMs are 0x40/0x41: untinted, so the composite keeps them as drawn
  (`[lighting] untinted_fx`, effect mask buffer). FX blits are premultiplied (glow pixels alpha 0).
  `[lighting] self_lit`: Ignus (vfxlight `glow=`) is unlit at night (capture alpha). `[tbc] ground_fx`: Run/Withdraw
  rings, dust, smoke drawn soft at the floor point (`engine/soft_draw.h`), under the creatures.
- All-spells save: `tools\make_spell_save.ps1 -Keep` re-teaches from the save as it is (Nameless One, Ignus, Dak'kon all
  mage spells; Grace priest), rests and puts the hour back (`DayNight`). The save is at night (hour 1).
- Journal voice-over menus (`TextVoiceMenu`): changed per menu (`core/menu_spans.h`), so Book of Torment's journal skins
  each get their speaker column; log `voice: UI.MENU: N journal screen change(s) ... in M menu(s): NAMES`.
- Voice cuts (`[voice] cut`): a new examine or a dialogue opening clears NARRATIO (channel 0), a dialogue closing
  clears channel 7 (dialogue voice), via `CSoundMixer::ClearChannel` (win 140495FD0). Test: `tools\launch.ps1 -Save
  000000126 -Lua tests\ingame\voice_cut.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'voice_cut: ok|TEST FAIL'
  -Close` (`cut=0` fails with 2 voices on NARRATIO: the toggle check). Probes `PSTF_VoiceCount(channel)`,
  `PSTF_Examine(strref)` (plays through the examine path; 828/856 = voiced Mortuary lines). Log `voice: dialogue ...`.
  Engine fact: channels 0 and 7..13 are "clear on play" yet a fire-and-forget examine line still stacks on channel 0.
- Sounds at once (`[sound] max_voices`, default 64, 0 = vanilla, at most 240: OpenAL gives 256 sources, music and movies need some;
  `src/modules/sound/`): the number both callers pass to `CSoundMixer::Initialize` (12 at start, 8 in `InitSound` after world map travel).
  Engine fact: when full, a new sound replaces the one of lowest priority only if its own is higher (100 * (20 - channel) + 0..99), else it
  is never played. Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\sound_voices.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'}
  -Until 'sound_voices: ok|TEST FAIL' -Close` (`sound.max_voices=0` fails it: the toggle check). Probes `PSTF_SoundVoices()` -> limit, in use,
  peak, OpenAL sources free; `PSTF_PlaySound(res, channel)` -> ms, 0 = not played; `PSTF_SoundRestart()` (as travel does). Log `sound: all N voices in use`.
- Speaker setups (`[sound] surround` (restart), `speakers`, `surround_depth` (live); rules `spatial_logic.h`, `surround.cpp`, `engine/speakers.*`): OpenAL Soft
  1.25.1 (`third_party/openal-soft`, shipped as `pst_forever\openal\soft_oal.dll`) takes the place of the game's OpenAL32.dll in Torment.exe's import table; the
  Linux game uses the system's. Measured on a real 5.1 device: the game's own OpenAL of 2009 plays front left and right only. Engine fact: its listener looks
  away from the map (win 14065CA40), so on OpenAL Soft the whole area came from the rear speakers until we turned it (`ListenerOrientation`); a new mixer
  (world map travel) sets it back, the tick handler "speakers" puts ours in again. Layout names in both windows: `OptionValueName`. Probe `PSTF_Speakers([speakers[, depth]])` ->
  on, asked, device's number, mode, hrtf, depth, listener ours, mixers seen, version (depth -1 = the engine's listener, the A/B); `PSTF_PlaySound(res, channel, id, x, y)` = at a
  point of the creature's area. Log `sound: speakers: asked N, the device plays M ..`. Test: `tests\ingame\surround.lua` (run line in its header; `sound.surround=0` fails it);
  level of every speaker in the running game: `tools\speakers_measure.ps1 [-Device | -Old]` (~40 s; no switch = to a file, no 5.1 set needed); library alone: `tests/tools/test_openal_soft.py`.
- Music with no song file (`engine::InstallMusicFix` in `engine_fixes.*`, always on, both games: a crash fix): engine fact: a soft stop (`musicStop`) with no song loaded
  starts the song list's empty last entry, and `musicGetFrequency` / the stream's tell read table[file number - 1] with no check for 0 (crash Torment.exe+47A22D, then
  +47AA7D; Linux reads just before the table). `StartMusic(slot, 0)` marks a song as current without starting it. Probe `PSTF_MusicFix([on])` -> on, times caught (0 = the
  crash). Log `engine: music with no song file (..)`. Test: `tests\ingame\music_end.lua` (run line in its header; prefix `pstfMusicOff = true` = the crash).
- Closing the game: `tools\quit_time.ps1 [-Runs 3] [-After MS]` = ms from Yes in the quit box to the end of the process (~0.3 s; over 1.5 s fails;
  `tests\ingame\quit.lua` presses it, on Linux with `launch.sh --until 'quit: Yes pressed'`). Engine fact: the game quits with its OpenAL device open, and
  OpenAL Soft then calls abort() while it is unloaded (2 s of Windows error report, event log "Application Error", soft_oal.dll), so `CloseDevice` (`engine/speakers.cpp`)
  runs before ExitProcess; log `sound: the game quits: sound device closed`. A global object with a thread or a condition variable is made with
  `new` and never destroyed: on Linux its destructor waits for ever.
- How an area sounds (`[sound] screen_distance`, `wall_muffle`, `room_echo`, live, all need `surround`; pure `src/modules/sound/space_logic.h`, `sound_space.cpp`,
  `engine/sound_space.*`). Distance on the screen (as Torchlight does it): listener height, full-volume distance and range grow with the view. Engine facts: a sound
  is not started past max(768, SCREENHEIGHT) world px (`CSoundImp` +0x30), whatever the zoom; the listener is always 200 up. Walls: nobody of the party has line of
  sight to the spot (`engine::SeesPoint`) = low-pass; sounds with a range of their own (ambients, big spells) are left alone. Echo: ARE song block +0x50 = row of
  REVERB.2DA; the EE's `CSoundMixer::SetEnvironment` is empty, so it was never heard; twice as loud as the table says. Sounds with no place (dialogue, GUI, music) stay dry.
  A new sound gets its numbers in the AddSound hook, before it plays. Probe `PSTF_SoundSpace([screen[, walls[, echo]]])` -> in, height, near, range,
  filters, muffled, behind now, room, echo, seconds, placed. Log `sound: AREA: echo ROOM ..`, `a sound at x,y is behind a wall`. Test: `tests\ingame\sound_space.lua` (run line in
  its header; `sound.surround=0` fails it); measured off and on: `tools\speakers_measure.ps1 -Space` (~20 s). Unit `test_sound_space.cpp`.
- One copy of each sound (`[sound] same_sound_once`, live; pure `CutsEarlierCopy`, `SoundLedger` in `sound_logic.h`, hook `engine::InstallSameSoundCut` on
  `CSoundMixerImp::AddSound`): a starting sound stops the voice still playing the same WAV; looping sounds are left alone.
  `[sound] same_sound_copies` (1..3, default 3, live, slider "Copies of one sound" on the same card; kNotBool) lets that many copies play
  together: pure `SameSoundCopies`/`CopiesToCut`, the ledger lists earlier copies oldest first and the oldest are stopped. Engine fact: a fire-and-forget voice
  keeps only its OpenAL source and buffer (`TransferBuffer`), so the ledger remembers the name. Test: `tools\itest.ps1 -Save 000000990 -Lua
  tests\ingame\same_sound.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'same_sound: ok|TEST FAIL'` (Blessing: 6 copies off, 3 on;
  eight starts leave 3, with 1 allowed 1; `sound.same_sound_once=0` fails it: the toggle check). Probes `PSTF_SameSound([on[, copies]])` -> on, hooked,
  cuts, last file, copies allowed; `PSTF_SoundCopies(res)`. A test
  that stacks one sound on purpose switches it off first (`sound_voices.lua`). Log `sound: X starts again, its earlier copy is cut` (first 40).
- Spell chants (`[sound] cast_chants`; rules `src/modules/sound/cast_chant.h`, hooks `engine/cast_sound.*` on
  `CGameSprite::ApplyCastingEffect` / `ApplyCastingEffectPost`): BG2:EE's `CHA_<M|F|S><M|P><01..08>` chants shipped as
  `data/override/PFCH*.WAV`, every PST spell mapped in the generated `cast_chant_table.h` (BG2 spell of the same name first, then the
  PST school graphic). `python -I tools/cast_chants.py extract|table|check|list [REGEX]` (re-run `table` + `check` after a mod adds
  spells; `tests/tools/test_cast_chants.py`). Engine facts: the EE engine builds CHA_ itself but PST mode takes the AURA0N branch; its
  gender is the CRE sex byte (+0x787, 1 for nearly everything in PST), we read GENDER.IDS (+0x45). Hard rules: the main characters
  never chant (script names `kMainCharacters` + "F" copies, Player1, any party member but a character a player made: `NeverChants`), nor a creature with its own casting lines
  (the 3 soundset strrefs PST mode plays at a cast start, +0x630: Ravel, Trias). Chants are 8-12 s: stopped at
  the release, when SpellPST's in-progress flag (+0x46AC) drops or the action changes. Test: `tools\launch.ps1 -Save 000000126 -Lua
  tests\ingame\cast_chants.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'cast_chants: ok|TEST FAIL' -Close`
  (`PSTF_CastChants(0)` = the toggle check). Probes `PSTF_CastChants([on[, quiet]])`, `PSTF_ChantFor(res, graphic, type, time,
  gender[, script name[, own voice]])`, `PSTF_ChantCasters()`; log `sound: X casts RES: chant PFCH.. (ms)`, `... stopped: <why>`, `... no chant, <why>`.
- BG2 voice sets for a character a player makes (`data/voicesets`, 9 voices x 25 lines, `voicesets.tsv` = set, slot, file, text): read by the character
  maker (Voice step, `chargen_rules.h` kVoices/kVoiceSlots); `deploy.ps1` copies them, the release zip does not. `python -I tools/voicesets.py import|check`. Left out: BDTP* (Beamdog) voices, battle cry, critical hit; casting =
  `cast_chants`. Lines whose BG2 slot PST uses for something else are moved (`LINES`). PST's CSOUND.2DA has no letter for slots 66..69 and 76..82: whoever
  wires them up must add those. Test: `tests/tools/test_voicesets.py`.
- Container sounds (`[sound] container_sounds`, default 1, restart only; `src/modules/sound/container_sounds.cpp`): no engine code changed.
  `CScreenWorld::StartContainer`/`StopContainer` (win 140364350 / 140367110) look the container type up in CONTAINR.2DA, read once at start, and play
  SOUND/CLOSE on the GUI channel; PST ships none. `python -I tools/container_sounds.py extract|gen|check|list`: BG2:EE's 12 sounds as
  `data/override/PFCS*.WAV`, the table as `data/containers/CONTAINR.2DA` (CRLF, `.gitattributes`), deployed to `pst_forever\assets\containers`,
  an engine override folder (`engine::InstallHiresFolder("pstf_containers", ...)`) added only while the switch is on. 0.2.8-0.3.0 shipped the
  table in `override\` (always on): the DLL deletes that copy at start when pure `IsOurContainerTable` (sound_logic.h) says it is ours (only PFCS/*
  in SOUND/CLOSE); another mod's is left alone and logged. Tests: `tests/tools/test_container_sounds.py`, unit "container sounds". Probe
  `PSTF_ContainerSounds()` -> on, old table taken out at this start, override table is someone else's. Log `sound: container sounds on|container_sounds 0|took out override\CONTAINR.2DA ...`.
  Test: `tests\ingame\container_sounds.lua` (save 000700070, chests and barrels; run line in its header, once with the switch on and once off).
- **Every sound goes through the game's mixer** (user's report 2026-12-26: dialogue, selection and interface sounds ignored the volume sliders). The engine
  scales each sound by its channel's slider (AL_GAIN); a sound the mod starts itself skips that and plays at full volume. Up to 0.6.1 the roll results (every
  dialogue check too), saving throws, spell mantle and combat mode button did (`plat::PlayWav`: Windows' PlaySound, on Linux our own source at gain 1). Now
  `sound::PlayUiSound` (`src/modules/sound/ui_sounds.*`, table `ui_sound_logic.h`) plays them on the GUI channel from `data/override/PF*.WAV` (Ogg, made from
  `sounds/*.wav` by `python -I tools/make_ui_sounds.py`); one at a time, a new one stops the last, as PlaySound did. Never call `plat::PlayWav` or
  start an OpenAL source in game code: `tests/tools/test_ui_sounds.py` (quick list) fails on it and checks each override copy against its recording. Engine fact:
  the mixer hands a finished voice's source to the next sound with whatever was set on it, so a sound with no place (dialogue, a creature's answers, buttons)
  inherited the low-pass and echo send `MuffleSound` left on a placed one: `StartedUnplaced` (engine/sound_space.cpp, rule `StartFor` in space_logic.h) makes
  it dry and logs what the engine set on it (`sound: RES plays with no place: gain, lowest gain, highest, relative|at a point`, first 8 odd ones: evidence for any
  sound that is still too loud). Same carry-over: our zoomed full-volume distance (`SetNear`, screen_distance) stayed on a reused source, so later
  sounds on it were quieter: `RestoreNear` puts the engine's back (unless the engine set it again). A sound at a party member's own feet is never taken
  for behind a wall (`OwnSpot`, 48 px: their answers when selected). Found in game 2026-12-26: the engine makes a new source for each sound (alGenSources, win
  1404943F0) and only its number comes back, so these leftovers can't really happen; the clean-up does no harm. User's words 2026-12-26: the sounds were quieter or muffled; dialogue voices, rolls and menus should be 100 % (their slider) and
  not affected by positioning. So every sound with no place is made flat in `StartedUnplaced` (`Flatten`: relative at the ear, rolloff 0, AL_SOFT_source_spatialize
  off, no filter, no echo send); a placed sound on such a source gets relative 0, its rolloff and AUTO spatialize back (`UnFlatten`). Probes `PSTF_UiSound(name)` -> ms, volume the game gave it, played, failed; `PSTF_ChannelGain(res, channel)` -> ms, volume
  (the yardstick); `PSTF_SoundDry([on])` -> on, unplaced, inherited, made dry, not relative, lowest gain set, highest gain not 1, last gain, zoomed distances put back, made flat, given back, the last placed sound's full-volume distance, fall-off, relative, filters put on a sound with no place while it played (must stay 0) (0 = the A/B).
  Engine fact: OpenAL gives a finished sound's source AND buffer number to the next one, so a list of playing sounds must drop a source whenever any sound starts on it
  (`SoundStarted` in space_logic.h; up to 0.6.2 dialogue and read-aloud voices were taken for a placed sound at 0,0 and muffled with an echo): `tests\ingame\voice_flat.lua`
  (run line in its header). Music and movies start past the mixer (streaming sources), so `SourcePlaysOurs` never takes one for ours: after a stretch with no music
  a track got such numbers and went dull; `tests\ingame\music_flat.lua` (the gap is what matters). `PSTF_SoundDry` 16th/17th value = looks at such music, filters put on it
  (must stay 0); probe `PSTF_MusicSources()` -> music's source:buffer, state, at the ear | our list of placed sounds. Test:
  `tests\ingame\sound_volume.lua` (run line in its header); unit "ui sounds", "sound space: a sound with no place starts dry".
- Music under voices (`[sound] duck`, percent lowered, default 60, 0 = off, live; pure `src/modules/sound/duck_logic.h`, module `duck.cpp`, adapter
  `engine::ListVoices`/`StreamingSources`/`SourceGain` in `engine/sound_play.cpp`; no hook, no new address): a voice on NARRATIO (0) or, while a dialogue
  is on screen, the dialogue channel (7) in the mixer's list lowers the music and background sounds by `duck` % (down 300 ms, held 600 ms after the last line, back up 1.2 s).
  Engine fact: out of dialogues channel 7 also carries other creatures' cries, battle calls and answers and the critical miss sound; party members'
  own are on portrait slot + 8 (`LowersMusic`).
  Background sounds = voices on the SNDCHANN.2DA rows named AMB.. (read at run time) whose CSound still owns them (CVoice +0x08, the area's ambients;
  fire-and-forget voices keep no CSound); music = every OpenAL source 1..1024 that streams (the mixer's sounds have one buffer each). Each source's
  AL_GAIN is scaled; a gain other than the one we wrote = the engine's new volume (slider, music fade); the engine's is put back at the end. The rain
  multiplies its own volume by `sound::AmbientDuck()`. Probe `PSTF_Duck([percent])` -> percent, level, voices, background sounds lowered, music
  sources lowered, background channels, times lowered, first music source's gain now, its engine gain. Log `sound: duck: ..`. Unit `test_duck.cpp`;
  in game `tests\ingame\sound_duck.lua` (run line in its header; `PSTF_Duck(0)` = the toggle check).
- Faster voices (`[voice] speed`, percent, 100 = as recorded = default, up to 200, live from the next line on; pure `src/modules/voice/voice_speed_logic.h`,
  adapter `engine/voice_speed.*`, setting `voice_speed.cpp`): the samples of a voice line are made shorter by WSOLA (pieces overlapped where they look
  alike), so the pitch stays; AL_PITCH would raise 150 % by 7 semitones. Which lines: `SpeedsUp` = the ones that lower the music (NARRATIO, and channel 7
  in a dialogue). How: our detour in Torment's import slot of `alBufferData` (`plat::FindOpenAlImport`; Linux: the program's relocation) keeps a copy of the
  thread's last upload; in the AddSound hook, where the channel is known (`CVoice::GetChannel` on a made-up voice that holds the CSound), the buffer is taken off
  its source, filled with the shorter samples and put back: same source and buffer numbers, so cuts, ducking, `SoundOwned` and the mixer notice nothing.
  `engine::DialogSpeaks` = a dialogue is up or the engine is inside `Display` (it plays the node's voice there). Whatever is timed by a line's length uses the
  played one: `PlaySoundFileAt` returns it, `SpedUpMs` for the examine replay guard, `SameSpot` when the speed moved while a reading was held. About 0.4 ms of
  work per second of speech. No hook goes in at 100. Probe `PSTF_VoiceSpeed([percent])` -> percent, hooks in, lines made shorter, lines whose samples were not seen
  (must stay 0), refused by OpenAL, last line's ms as recorded, as played, ms of work. Log `voice: speed: RES on channel N: A ms spoken in B ms`. Unit
  `test_voice_speed.cpp`, fake game + stand-in OpenAL `tests/linux/test_voice_speed.cpp`; in game `tests\ingame\voice_speed.lua` (run line in its header;
  `PSTF_VoiceSpeed(100)` = the toggle check), passes started at 100 and at 150. A function another module of ours
  hooks (AddSound) is never checked again with `CheckAll`: its bytes are our jump by then, and voice speed never went in.
- Every text the voices can read, and a voice pack from recordings: `python -I tools/voice_lines.py list OUT.tsv [--missing] | check [DIR] | pack DIR OUT` (guide for
  players and modders: `docs/VOICING.md`; test `tests/tools/test_voice_lines.py`: no installed `VT` file may be left over).
- Screen-text voices (`[voice] quests, journal, bestiary, items, spells, biography`; `src/modules/voice/text_voice.h` menu transform, `text_voice_lua.cpp`
  which text is on screen, `engine::PlayNarrationFile`): `VT<strref>.WAV` in override, no dialog.tlk entry; none there = the whole feature is
  off. Texts and audio: `VT<strref>.WAV` in override. Quests/bestiary/items/spells/biographies
  play by themselves when shown, the journal on a click (icon `PFVOICE`, `make_hud_bams.py --only PFVOICE`). Test: `tools\launch.ps1 -Save 000000126
  -Lua tests\ingame\text_voice.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'text_voice: ok|TEST FAIL' -Close -Timeout 240`
  (`voice.quests=0` fails it: the toggle check). Probes `PSTF_TextVoiceHas(strref)`, `PSTF_ItemDescription(res, identified)`, Lua `pstfTv` (ref = what
  plays); log `voice: text quest strref N ... played|stopped (why)`. Engine facts: quest state, journal entries and bestiary variants are strrefs in
  Lua (`quests[i].entries[n].id`, `journalDisplay[row].text`, `bestiary[i].descN` by a script variable); white NOTE text is `^N...^-` in the TLK.
  Biographies: `characters[currentID].biography` = one fixed strref per member (`CPlanescape::GetBiography`, 38787, 39423..39429); test
  `tests\ingame	ext_voice_bio.lua` (save 000000200, env as above, `-Until 'text_voice_bio: ok|TEST FAIL'`; `voice.biography=0` fails it).
- Biography picture (`[menu] bio_picture`, `src/modules/menu/bio_picture.h` pure Lua/menu, install in `menu_title.cpp`, art
  `PFBIOFR.BAM` from `tools/make_narration_bams.py`): while CHARACTER_BIOGRAPHY is on the stack the DLL tick's `pstfBioTick()`
  keeps PSTF_BIOPIC up with `characters[currentID]`'s bestiary picture (`PSTF_SpriteBestiary(id)` = anim +0x1D0C, as the tbc
  cards; else a bestiary entry with the member's name; imageKnown or its global/iglobal variant). Plate (176x260) in the wheel left of the text of
  the game's own 766x593 window (`Infinity_GetMenuArea` gives 0,0 for a centred menu: centre it yourself); another size: left of the window
  (`Infinity_GetMenuArea`), else right, else the screen's left edge; nothing in UI.MENU changes. Log `menu: biography picture
  X (bestiary index N | name ..)`. Unit `test_bio_picture.cpp`; in game `tests\ingame\bio_picture.lua` (run line in its header).
- Read-aloud panel (`[voice] narration`, `narration_journal`, `narration_bestiary`, `narration_delay_ms`; queue + clock pure in
  `src/modules/voice/narration_queue.h`, adapter `narration.cpp`, Lua/menu `narration_lua.cpp`, art `python -I tools/make_narration_bams.py
  [--preview OUT.png]` -> `data/override/PFNQ*.BAM`): new Journal-tab entries (the Lua `updateJournalEntry` wrapped; read only on the world
  screen and not from BGEE.LUA's `onSetGlobal`, which fills the Quests tab and replays at load) and bestiary entries (`pst:GetBestiaryKnown` scan
  every 500 ms: newly known, or its `descN` changed by its script variable) are read `delay_ms` later in the PSTF_NARR panel (drag = Baldur.lua
  'PST Forever'/'Narration X|Y'). Holds (log `voice: narration held by ...`): Pause, dialogue, fight (area battle counter +0xFC4 > 0, a tbc fight
  keeps it up), area change (`VisibleAreaKey` changed < 2 s ago), cinematic/cutscene, menu screens (+ JOURNAL, item/spell description, biography,
  PSTF_ROLL), another voice on NARRATIO, and the mod's examine / screen-text voices (`NarrationYield` before they play). Pause = stop + play again
  from the same offset: the engine's OpenAL source (CSoundImp +0x68, `engine::PlaySoundFileHandle`, `SeekSound` AL_SEC_OFFSET); a paused
  source would be thrown away by the mixer. Load = `updateJournalEntry` called off the world screen (the save's entries replayed): queue reset,
  bestiary baseline again. Engine facts: `Infinity_GetGameTicks` steps back a little when a menu screen closes (-240 after the inventory); a
  finished voice stays in the mixer's list a moment (our own one is not "another voice": `SoundOwned`). Test: `tools\launch.ps1 -Save 000000126
  -Lua tests\ingame\narration.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'narration: ok|TEST FAIL' -Close -Timeout 400`
  (`voice.narration=0` fails it at once: the toggle check; its last step travels to AR0402 by a travel-region click and checks the hold
  and the same offset after). The panel is hidden while a dialogue, a cinematic or a fight holds it (pure `NarrPanelHidden`; a
  turn-based fight, Lua `pstfTbc.on`, also holds the voice through `PSTF_NarrScreen(held, tbcFight, hideInFight)`, and
  `tbc.hide_journal` off keeps the panel up, held, in one); it is back with the same entry when the hold ends. Probes `PSTF_Narration([quiet])` -> cur kind play pos len wait holds audible offset
  cuts paused source; `PSTF_NarrControl('pause'|'skip'|'close'|'reset', why)`; Lua `pstfNqS` (panel state), `pstfNqLines()`, `pstfNqFirst()`.
  Engine fact: from one dialogue node to the next there is often no dialogue for 30 to 160 ms, so whatever hides for a dialogue waits before it comes back
  (`NarrQueue::PanelHidden`, 1 s). Test: `tests\ingame\narration_dialogue.lua` (run line in its header).
- Status-effect visuals (`[statusfx]`, `src/modules/statusfx/`, pure logic `statusfx_logic.h`): STATE bits -> our particle
  effects (panic = one violet skull over the head while it lasts, stunned = stars + lightning, blind = growing glints,
  poisoned = venom dripping from the chest, silenced = white sparks + burst, confused (0x80000000, `confusion`, issue #7) = the IE look:
  three tilted yellow rings swirling over the head (`SwirlPoint`, lines of dashes, particle mode 7) with violet four-pointed stars riding
  them (two crossed streaks, mode 8) — its op 128 makes the spell's pulsing glow end at once; test `tests\ingame\statusfx_confusion.lua`
  (run line in its header; `statusfx.confusion` 0 live = the toggle check); creatures gone from the area are forgotten each scan
  (`Watcher::Keep`, log `statusfx: X confusion rings off (why)`), timings/rates/sizes ported from the NWN models
  vdr_mindhit04/vim_mentstun/vdr_mindhit03/vim_blinddeaf/vim_shwng*01/vim_cntmantle (numbers only; art ours:
  `python -I tools/make_statusfx_art.py [--preview OUT.png]` -> `data/statusfx_atlas.bin` + `data/override/PFVBLANK.BAM`).
  `[statusfx] bg2=1` (default) attaches BG2's own engine VVCs for horror and confusion, both rings on the head:
  `CDHORROR` (`SPMINDAT`) and `SPCONFUS`, with their sounds, `override\PFG2*.VVC/.BAM/.WAV`, HD `.HDS` frames
  (`assets\hires\effects\PFG2*.HDS`) and per-frame light rows (`assets\vfx\vfxmod.tsv`). The module adds/removes
  the VVCs through `CGameSprite::AddVVC`/`RemoveVVC` and snapshots them into the hit-VVC anchor so they draw in
  front; the engine's HD, bloom capture and lighting spell lights then work on them. The `SPFEAREF` face and
  `POISON` are not imported; poison keeps the old effect. `docs/BG2_STATUS_EFFECTS.md`,
  `tools/import_bg2_statusfx.py`, `tests/ingame/statusfx_bg2.lua`, probe `PSTF_StatusFxBg2([quiet])`.
  Timed colour glows (op 8/9/51/52/61) end after `glow_seconds` (engine::ExpireEffectNow), at once for a replaced
  state's spell; a blinding spell's pending op 369 overlay is pointed at PFVBLANK. Magic resistance ("Spell resisted",
  CheckSave resist mark, symbols.h kRvaResistMark) plays the spell mantle + `sounds/spell_resist.wav`. Head height =
  the engine's overhead-text height (`engine::SpriteTextHeight`). Test: `tools\launch.ps1 -Save 000000126 -Lua
  tests\ingame\statusfx.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'statusfx: ok|TEST FAIL' -Close
  -Timeout 240`; look: `tests\ingame\statusfx_look.lua` (`-Until 'statusfx_look: ok|TEST FAIL'`) then
  `python -I tools/statusfx_sheet.py`. Probes: `PSTF_StatusFx()`, `PSTF_StatusFxOn(id)`, `PSTF_StatusFxPlay(id, fx|stop:fx)`,
  `PSTF_StatusFxApply(id, op, p1, p2, s)`, `PSTF_StatusFxEffects(id)` (op:type:parent:res:equipped:param1 list).
  `ApplySpellRES` skips the magic resistance roll: test MR with a real cast. In a fight a creature waiting for its turn
  re-evaluates its effects every tick but its expiry ticks are held, so a cut glow is also made colourless at once
  (`engine::QuietColorEffect`: param1 neutral + colour refresh flag sprite +0x48CC): `tests\ingame\statusfx_tbc.lua`
  (env `PSTF_TEST_TICK=1; PSTF_TBC_AUTOPARTY=1`, `-Until 'statusfx_tbc: ok|TEST FAIL'`, shots `logs\statusfx_tbc_{pulse,quiet}.bmp`).
  Damage hits (`[statusfx] damage`, `damage_light`): `engine::InstallDamageListener` (HP before/after
  CGameEffectDamage::ApplyEffect) -> `DamageFx` (fire burn, magic fire spectral, cold frost, magic cold rime,
  electricity shock, acid corrode, poison toxin, stunning daze; weapons/plain magic none), `HitThrottle` (same type
  within 0.35 s grows the running one), a light flash through `core/flash_lights.h` drawn by the lighting pass. Log
  `statusfx: X takes N damage of type T ...`. Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\statusfx_damage.lua
  -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'statusfx_damage: ok|TEST FAIL' -Close` (shots `logs\dmg_<fx>.bmp`;
  party members resisting a type are skipped). Probes `PSTF_StatusFxHit(id, bits, amount)` (fake hit),
  `PSTF_StatusFxHits()` (events, starts, flashes, lighting frames with a flash, live, last).
  Icewind Dale hit visuals (`[statusfx] damage_iwd=1`, default) are the DMGTYPES rows
  `PFFIREH/PFFIREL`, `PFELECH/PFELECL`, `PFCOLDH/PFCOLDL` and `PFACIDH` (acid has no lingering BAM;
  Icewind's own `ACIDH` means no Melf's Acid Arrow fallback is needed). The hit VVC is started by
  `CGameSprite::StartSpriteEffect` and anchored over its owner; HD `PF*.HDS` frames ship in the base mod
  (`data/hires/effects`; the options windows leave `PF*` out when they look for the HD effects download: `ShippedHdEffect`), and `data/vfxmod.tsv` has their per-frame light rows. Tool
  `tools/import_iwd_damage_hits.py`, doc `docs/IWD_DAMAGE_HITS.md`, test `tests\ingame\statusfx_iwd.lua`
  (and `effects_anchor.lua` for the z-order), probe `PSTF_StatusFxIwd()`.
  Nordom's bolts (`NDMAROE`) are solid: `data/vfxglow.tsv` glow 0 soften 0.
- Flipbook effects (`data/vfx_atlas.bin`, `python -I tools/make_vfx_atlas.py [--preview OUT.png]`: CC0 Unity Labs fire/smoke + CDmir's
  skull, downloaded to `build\vfx_src` and hash-checked; strips = `kStrips` in statusfx_logic.cpp, colour premultiplied). Fire, smoke,
  fear skulls, acid/poison (`Fx::Acid` = the POISONED state, `Corrode` = acid damage: both run down from the chest). Look: `statusfx_look.lua`
  (prefix `pstfLookOnly = 'burn,corrode'`) + `python -I tools/statusfx_sheet.py --crop 420,420`. Size by damage (`DamagePower`: <5, 10, 20+;
  hits within 0.35 s add up): `statusfx_scale.lua` (save 126, shots `logs\scale_<type>_<hp>.bmp`).
  Distortion shaders (`statusfx_shaders.h`: haze, shock, frost, arc; `[statusfx] distortion`), on the engine's own spell BAMs by
  `data/spellwarp.tsv` (`spell_distortion`; finds draws through the lighting module's glow gather, so a row's BAM must be in vfxemit.txt). Test:
  `tools\itest.ps1 -Save 000000990 -Lua tests\ingame\statusfx_spellwarp.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until
  'statusfx_spellwarp: ok|TEST FAIL' -Timeout 300` (shots `logs\swarp_<tick>_{on,off}.bmp`). Probe `PSTF_StatusFxWarp([on])`.
- Effect design rules (user): a hit effect is a moment, all of it gone within 1-2 s (`kShowTime` 1.8 s caps every one-shot and what its
  particles turn into; unit test asserts it); only a state's loop (fear, stun) stays. Realistic, not pixel or cartoon: no
  snowflake/star shapes. Magic fire/cold = the plain hit's colours, timing and shape in other sprites.
- Solid things of ours drawn before the lighting composite (blood, dust) must be multiplied by `engine::SceneTint` (global tint x
  lightmap): the composite divides the night tint out of every pixel, so untinted blood turned neon red at night. Test: save 000000166,
  `tests\ingame\gore_night.lua` (`-Until 'gore_night: ok|TEST FAIL'`, shots `logs\gore_night_{lit,raw,torch}.bmp`). Probe `PSTF_GoreTint([on])`.
- Saving-throw banner (`[tbc] save_banner`, rules `src/modules/tbc/save_banner.h`, art `python -I tools/make_save_bams.py
  [--preview OUT.png]` -> `data/override/PFSVOK.BAM`/`PFSVBAD.BAM`, reference clip youtube.com/shorts/WyovFSwwKvg): every save,
  made or failed, shows "[icon] Save Success: N (Death)" over the creature (UI menus PSTF_SAVE1..6, one each so each fades
  alone with menu `opacity lua`), sound at once, gone at 3 s. The engine's own "Save vs." line is
  patched out (`engine::SilenceSaveFeedback`, symbols.h kRvaSaveFeedbackRead). Saves are taken out of fights too. Test:
  `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\save_banner.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
  -Until 'save_banner: ok|TEST FAIL' -Close` (shots `logs\save_banner_NN.bmp`). Probe `PSTF_SaveBanner([i])`.
  One throw checked with several bonuses (Litany of Curses: -3 five times, +0 once) = one banner, failed if any part got through (`[tbc] save_merge`,
  live; pure `MergeSave`; log `goes with .. the same throw`). Test: `tests\ingame\save_merge.lua` (run line in its header; its first half = off).
  Save stats in tests: `ChangeStat(Myself,SAVEVSSPELL,1,SET)` always saves, 30 never (-10 does not save).
- BG3 combat text (`[tbc] combat_text`, rules `src/modules/tbc/combat_text.h`, reference youtube.com/watch?v=mfZz9N57glw):
  nothing rises; a line sits at the world point where the creature's head was (slots from the top down, neighbours
  share rows), fades at 2.3-2.8 s. Damage = bare number coloured by damage type (white weapons), each glides to a random
  spot round the body (at most a fifth of a number covered, `CtCover`), a weapon hit's numbers of one colour within 0.1 s add up (`kCtMergeMs`; weapon = floater type 3,
  `kFloaterWeaponHit`; dagger 1d6+1 = "7", log `tbc: text over X: N added to the same damage type's weapon number`;
  spells/scripts (type 2) and heals never add up: Magic Missile bolts show each; floater log has the damage effect's parent), heals green, "Miss!" xor "Critical Miss!", "Critical Hit!" red, a status's name on start and
  struck through (left to right) on end, casts show the spell name, "Trip: Missed/Failed/Success"; the save banner takes a slot.
  Engine side: every rising text goes through `CGameArea::AddToFloaterList` (`engine::InstallFloaterHook`; type 5 =
  a creature's own words, left to the engine), damage type from `CGameEffectDamage::ApplyEffect`'s param2. Test:
  `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\combat_text.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'}
  -Until 'combat_text: ok|TEST FAIL' -Close -Timeout 400` (`combat_text=0` fails it at the first line: the toggle check).
  Probe `PSTF_CombatText(i)` -> on, ui x/y, alpha, strike, kind, n, text/colour x4, id, slot, start ms (tells equal lines apart); `()` -> lines, floaters
  seen, taken, added. Log `tbc: floater "..."` (first 80) and `tbc: text over X: ...`. UI text widths: Lua
  `pstfTextWidth(t, pt)` (Infinity_GetContentHeight only wraps between words: one word needs the ' |' calibration).
  Shots of UI need `PSTF_SHOT_DIR` (`PSTF_LightShot` is the world pass only, no menus).
  Heal numbers: engine fact: `CGameEffectHeal::ApplyEffect` (op 17) posts "Heal N" for EA 2 (the party) only, so `engine::InstallHealListener` tells the hit
  points anybody else got and `OnHeal` shows them if the party sees the creature (`HealNumberShows`). Log `tbc: number ".." over X (heal, not the engine's)`.
  Test: `tests\ingame\heal_numbers.lua` (run line in its header; prefix `pstfHealOff = true` = combat_text off, none may show).
- Conditions (`[tbc] conditions`, pure `src/modules/tbc/conditions.h`: STATE bits + running effects -> Paralyzed, Unconscious, ...): combat
  text on start / struck through on end (`StatusWatch`; also bystanders the party sees), hover card and portraits (`ShownStatuses`; the spell
  behind a condition is left out there; `PSTF_Status` stays per spell/item). Engine fact: PST has one bit, STATE_HELPLESS 0x20, for
  sleep (op 39) and holds (109/157/175/185): the effect's opcode tells them apart. Yellow pulse (`[statusfx] paralysis`): the creature's blit drawn again
  into our mask (`gl_world SetSpriteMark`, `engine::RenderingSprite`), glow shader `kPulseFs`. Test: `tools\launch.ps1 -Save 000000126 -Lua
  tests\ingame\conditions.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'conditions: ok|TEST FAIL' -Close` (`tbc.conditions=0` fails it:
  the toggle check). Probes `PSTF_Conditions(id)`, `PSTF_StatusFxPulse([on])` -> on, paralyzed, marks, frames, ids. Log `tbc: X: condition N on|off`.
- Ghouls paralyze (`[gameplay] ghoul_paralysis`, live, on; page Gameplay; pure rules `src/modules/gameplay/ghoul_touch.h`, `gameplay_module.cpp`): a
  landed melee hit of a ghoul (RACE.IDS 27 or bodies 0xF019/1A/1C, not a party member) has a 25 % chance to put op 109 (param2 2) for 5 s with a save
  vs death on its victim, one frame later through `engine::ApplyEffect`, in real time too. Not on undead (GENERAL.IDS 4); immunities are the engine's.
  5 s = one round, 1 lost turn on the round clock (the user's call, 2026-12-30; BG's GHOUL1.ITM has 30 s). Hook `engine::SetMeleeHitListener` (Swing's melee Hit, after the block/trip filter).
  Multiplayer: the ghoul's PC rolls the chance, `NetMsg::GhoulTouch`, the victim's PC the save. Probe `PSTF_GhoulTouch([on[, chance]])` -> on, chance,
  ghoul hits, saves asked, held; log `gameplay: ghoul X hits Y: save vs death ..`. Unit `test_ghoul_touch.cpp`; in game `tests\ingame\scenarios\S189*`
  (turn-based and real time; not run yet, written without the game).
- Weapon actions (`[gameplay] weapon_actions`, live, on, needs `[tbc] maneuvers`; page Gameplay; the user's design; what is tested and what is left is
  in `docs/WEAPON_ACTIONS_PLAN.md`): 13 attacks by the weapon in hand, turn-based only. Pure rules and the table `kActs` in
  `src/modules/tbc/weapon_actions.h` (a new one: a row there, the enum in maneuvers.h, `ActsOf`, texts `move.<id>` + `_desc`, icon, sound), engine side
  `weapon_actions.inl` in tbc_module.cpp. Way: `UseAct` arms (`Stance::act`, never together with Trip) -> `ArmedSwingStarts` -> `HitThac0`/`HitOutcome`
  (`engine::SetHitFilter`, all three Hit calls, melee and shots) -> `SettleAct` inside Swing: notes and sounds only -> `ActsTick` on the next tick:
  `engine::ExtraHit` (the engine's own Hit against one more creature, `RollEvent::extra`: no swing of the round, no attack die), saves through
  `ApplyEffect` (op 54 THAC0, op 0 AC, op 12 damage), wounds (`Bleeding`, at `ActTurnStart`; `core/bleeding.h` makes gore drip more).
  Halved/raised damage: `engine::SetWeaponDamageFilter` changes the number in `CGameEffectDamage::ApplyEffect` (no dice, no spell parent). The others'
  damage is our own roll (`RollBlow`: item dice and bonus, STR, STATS.IDS 50). 2 uses per action per creature; the party's in GLOBAL `PFWA_<SCRIPTNAME>`
  (2 bits each, written after the fight, read back with `Infinity_GetScriptVarInt`); a rest = the clock 6 h or more ahead in one step in the same area.
  Creatures without a weapon (`IsBeast`: no humanoids, no undead but ghouls; the user's rule): table `kBeasts` by body -> `WeaponKind::Claw/Bite/Slam` -> Rend, Chomp,
  Mighty Strike shown as Brutal Slam (`ActLabel(act, kind)`: a name only, never a second action). Uses by max HP: 15 = 1, 35 = 2, 60 = 3, under 15 none (`UsesFor`). In game S192c.
  AI: `ChooseAct` by expected gain (`ActWorth`), asked by `DirectedAi` and the party AI's plain attack. Multiplayer: `NetMsg::WeaponAct`, the target's PC
  applies. Rings: `modules/spellarea/foot_rings.h` (shared with the spell areas). Icons `PFW*.BAM` from `graphics/action_*.png` (`python -I tools/make_move_bams.py`).
  Text over the target as Trip's (`ActResultNow`: "Cleave: Missed|Failed|Success"; with a save, once that is rolled; nothing over the attacker, but Flurry of Blows and Piercing Shot only their name there, `OnlyNamed`: the user's calls). Debuff icons
  of what stays on it: `ActMarks`, `AddActIcons` (the action's own icon; rounds from the engine's effect, told apart by its size, `RunningEffects(id, op, param1)`), `ActMsg::Mark` to the other PCs. Sounds `PFSND*.WAV` = copies of `sounds/*.ogg` (`ActRule::loose` = as it is thrown, hit or miss: Nordom's shot, Ignus' fireball).
  Looks of the hits (the user's wish: after BG3's weapon attacks, blue for THAC0/AC penalties, sparks for the others, our blood for the bleeds, each of the 13 a
  little unique): table `kStrikeLooks` in `strike_fx.h` (pure; parts, colour, sparks per action), one quad per hit with the shader `engine/burst_shader.h`
  (`engine::DrawBursts`), sparks as soft strips, a light on the scene (`core/flash_lights.h`). `ShowStrike` -> `AddFx(Strike + act)`, sent to the other PCs like every Fx.
  A hit whose save holds (the lasting effect did not land) is shown at half size with half the sparks (`SavedStrikeLook`, `kStrikeSavedScale`; the same
  for the blood/fire/fireball, `strength` 0.5; `ShowStrike` is called when the check resolves, by the PC that runs the target
  (`StrikeShowsNow`: that one rolls the save, and its Fx goes to everybody), `PSTF_WeaponActs` last number = such hits).
  Lacerate and Rend are OUR blood only (`g_spray_blood` -> `gore::Particles::Tear`), Flare and Fire Blast OUR fire (`g_show_fire` -> statusfx `Fx::Flare`/`Fx::Blast`,
  variants of `Fx::Burn`, which `HandleHits` leaves out while they burn): `core/hit_fx.h`; false = our burst instead (no blood in the body, module off). User's calls:
  no teeth or claws drawn, no painted cuts; Chomp bites with its sparks (`BiteSparks`), Nordom's shots fly as bolts (`kBoltLooks`, `ShowBolt` as the shot leaves). Picture without the game: `tools/strike_preview` (build line in its header). In game: `tests\ingame\strike_look.lua` (full and saved). Probe `PSTF_StrikeFx(act, id[, from[, saved]])`. Probes `PSTF_WeaponActs([id[, reset]])`,
  `PSTF_ActTargets(attacker, target, act)`, `PSTF_Maneuver('cleave')`, `PSTF_ActSounds()` -> "PFSNDCLV:asked:heard;.." (heard = the mixer started it and it plays; combat.log `SOUND`); combat.log `MOVE`/`AI`. Unit `test_weapon_actions.cpp`,
  `tests/tools/test_weapon_actions.py`; in game S192 (every weapon), S192b (both AIs), S192c (creatures), S192d (Ignus, Morte, Nordom), S192e (a save that holds). `tools\weapon_uses.ps1`: hotbar before a
  fight, uses through save, load, waiting and rest. Out of a fight the BG3 bar shows maneuvers and actions greyed out (`PSTF_MovesNow`, `BarOwner`: the one selected).
  Engine sounds: the wind-up `PFSNDTRP` is loudest as the blow lands, so the action's own sound stops it (`EndsWindup`, `engine::StopCopies`).
- Rogues start fights hidden (`[gameplay] rogue_stealth`, live, on; pure `src/modules/gameplay/rogue_stealth.h`: who, and `FightWatch` = when; `engine/stealth.*`):
  the engine's own `CGameSprite::Hide` once per rogue as a fight starts, its roll kept, "nobody near" and "in the dark" answered for it (user's rule:
  the best conditions, never a forced success). In stealth it takes no attack of opportunity (`LiesInWait`: the swing showed it, seen in game). Turn-based: `TurnFightOpens()` from `OpenFight`; real time: the area's battle counter leaves 0.
  Probes `PSTF_RogueStealth([on])` -> on, fights, tries, hidden; `PSTF_Modal(id)` (3 = stealth). Log `gameplay: a turn-based|real-time fight starts: X ..
  hides|fails to hide|does not hide: <why>`. Engine fact: the stealth roll
  comes every 3 rounds counted in the creature's own AI ticks (`CheckModal`), so in turns it came far too late: `HoldStealthRoll` at each turn start,
  `RollStealth` in the turn where the invisibility has run out (combat.log `HIDE`), and `ActingTick` holds the count for the rest of the turn (else a new
  roll every 15 s of a long turn: S191d). Whoever is hidden (`IsHidden`: the mode or STATE_INVISIBLE) provokes no attack of opportunity: S191e. Banner and sounds for every hide roll: `[tbc] hide_banner`
  (`RollEvent::save_type` = `kHideRoll`, from FeedBack 0x11 / 0xD). Unit `test_rogue_stealth.cpp`; in game S191 (turn-based), S191b (real time).
- Enemies use items (`[gameplay] enemy_items`, live, on; `enemy_items_chance` percent of the table, `enemy_items_recover` percent of the leftovers the
  party can take; page Gameplay with the table drawn from `core/foe_items.h` in both windows, `foe::TableRowAt`; design and table:
  `docs/ENEMY_ITEMS.md`): people only (RACE.IDS list, not undead, animals, fiends, constructs, story bodies). `foe_items_module.cpp` hands out
  through a LOCALS mark `PFSTOCK` (= had its roll, also when it got nothing; written and read back first, no mark = no items), then `CreateItem`
  (EvalAs) when the party comes within 80 ft, sets CItem flag 8 (undroppable, `engine::KeepItem`)
  on what fails the roll. Items are the table in `core/foe_items.h`: healing (Bandages, Blood Fly, Needle, Clot, Blood, Heart), protection,
  mage armor (Crunchity Candy), strength, tricks (Murk), and the Dustmen, githzerai and wererat rolls of their own (wererats: only the
  Thrice-Blind Charm, nobody else has it). No other candies and no Adder's Tear (user's rule).
  `GroupFits`/`GroupAllows` decide the class and faction/race groups; a group that would pass 100% shares the 100 out. `Select` order:
  `PickHeal` (self or an ally worse hurt, within 80 ft), `PickEmbalm` (an undead of its side), `PickOffense` (nearest party for single-target
  items; `PickArea` for Murk, whose Blacksphere area is "all but friends", so only the most party caught matters), then `PickBuff` (self
  protection, mage armor, strength; a caster gives a Strength to a fighter ally). Real time orders `UseItem("RES",Myself)` or,
  for another creature, `UseItem("RES",target)` through `engine::OrderAt`; in a turn-based fight tbc's `FoeItemTick` asks at the start of an
  enemy's turn (the item is the action), and `RealTimeUse` returns while `tbc::FightRunning()`. `data/override/PFEJAR.ITM`, made by
  `tools/make_pfejar.py`, is the vanilla jar with its target changed from the user to another creature (the original `EMBALM` is self-only).
  Probes `PSTF_FoeItems([on[, chance[, recover]]])` -> on, chance, recover, stocked, given, lootable, used, failed; `PSTF_FoeStock(id)` ->
  stage, mark, may carry, held `RES:slot:uses:flags`; `PSTF_GroundItems()` -> ITMs in the ground piles. Log `enemy items:` (a targeted use
  names the target). Unit `test_foe_items.cpp`; in game `tests\ingame\scenarios\S190*`: S190 turn-based self heal, S190b rolls/flags/recovery/
  mark, S190c special rolls, ally heal, embalming and the jar, S190d a wererat's Thrice-Blind Charm and Murk, S190e turn-based ally
  heal, S190f a whole brawl with nothing staged (real time: `-Env @{PSTF_TBC_NOFIGHT='1'}`), S190g who heals or buffs whom, nobody twice.
  Nobody gets an effect it already has: `Item::gives` names the spell, `HasOf` = effects running plus gifts on their way (`State.gifts`), `HealingFor` =
  heals on their way. An order we give up on must be called off (`CallOff`): `SetNoInterrupt` keeps the creature's own script out of it for good.
- Helpless targets: `CGameSprite::Hit` returns a hit at once, with no FeedBack 4 (no roll): `RollEvent::sure`; the die lies still with "Guaranteed
  hit / due to helplessness" (`AttackDie::Sure`), the cursor says 100%. `[tbc] lie_down`: the unconscious use the knock-down pose (`UnconsciousPose`,
  set `g.asleep`). Test: `tests\ingame\helpless.lua` (save 126, env `PSTF_TEST_TICK=1; PSTF_TBC_AUTOPARTY=1`, `-Until 'helpless: ok|TEST FAIL' -Timeout 400`).
  S185 reports `held zombie acted` when a held one's script picks Attack in the tick before `cannot act` ends its turn (action used, 0 swings): depends on who is held.
- Neutrals in fights (census.h): a neutral (EA 31..199) joins only while fighting a combatant (its attack/spell target
  is one, or a combatant targets it: sprite +0x4940 target id, `UpdateTarget`), on the other side; a combatant whose EA
  crosses a cutoff changes sides (`Director::SetSide`, log `tbc: X changes sides`). Test: `tools\launch.ps1 -Save 000000126
  -Lua tests\ingame\tbc_neutral.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_neutral: ok|TEST FAIL' -Close
  -Timeout 600`. Probe `PSTF_Side(id)` -> side (0/1 party/2 hostile), target, action, EA, script name. Hive thug 0x140014's AI
  does not run as a neutral (actions never start): stage with 0x220022. PST EA.IDS has no GOODCUTOFF/EVILCUTOFF (`[ENEMY]` works).
- Confusion (`[tbc] confusion_turns`; `ConfusionRollDue`, `PlayerCommands` in round_rules.h, hook `engine::InstallConfusionDie` on ProcessAI's
  call of SpecialStateProcessing): the engine's own d10 (0 the confusion ends + wanders off, 1-5 RandomTurn, 6 Attack(ANYONE), 7 GroupAttack,
  8 RunningAttack, 9 nothing) once per turn. Engine fact: it rolls when the creature's own AI tick % 75 == id % 75, and those ticks run only in
  its turns. A confused member's turn is not the player's (`PartyTurn()`, never `PartySlot(g.current) >= 0` for "may the player act"); orders from before
  the confusion are cleared at the turn start. Log `tbc: X: confusion roll: ...`. Test: `tools\launch.ps1 -Save 000000126 -Lua
  tests\ingame\tbc_confusion.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_confusion: ok|TEST FAIL' -Close -Timeout 200` (`tbc.confusion_turns=0` fails it:
  the toggle check). Probe `PSTF_Confusion([quiet])` -> rolls, last id, last action, confused turn now, hook in.
- Missed Ice Knives (`[tbc] ice_knife`; pure `MissedKnives` in round_rules.h, `engine::InstallMissedKnives` on the class's AIUpdate vtable slot): 75 world
  ticks on the ground, in a fight until the caster's next `BeginTurn`; it runs in everybody's turn and no turn waits for it. Engine fact: `OnArrival`
  sets the melt time +0x3FC to 45 ticks per caster level, and the cold's THAC0 penalty lasts what is left of it, so we keep that number and only
  zero it to melt. World ticks are half the `Maximum Frame Rate` (30 = 15 a second; this PC has 40, so 5 game seconds take 3.75 s). Test:
  `tools\launch.ps1 -Save 000000990 -Lua tests\ingame\ice_knife.lua -Env @{PSTF_TEST_TICK='1'} -Until 'ice_knife: ok|TEST FAIL' -Close -Timeout 200`
  (`tbc.ice_knife=0` fails it: the toggle check). Probe `PSTF_IceKnives([quiet])` -> on, lying now, missed, melted, shattered, hook, x, y; log
  `tbc: X: Ice Knife N missed|on the ground melted|shattered`.
  Several knives in one turn: `tests\ingame\ice_knife_multi.lua` (same env, `-Until 'ice_knife_multi: ok|TEST FAIL'`). Engine fact: only a
  hotbar cast (ReadySpell) sets the multi-fire spell number; after a scripted cast it is leftover memory, so `spell_suite -Only SPWI207` may
  throw 1 knife instead of 5 (hp -5 for -35): do not commit that row.
- Enemies throw every missile (`[tbc] ai_missiles`, live; pure `missile_volley.h`, `VolleyTick` in tbc_module.cpp, `engine::ThrowMissile`): Ice Knife,
  Force Missiles, Elemental Strike. Engine fact: the cast throws one and adds the others to the caster's count (`kOffSpriteMultiLeft`), which only a click
  of the player's reads; `MultiFireSpell` refuses anyone without a party portrait. Turn-based fights only. Log `tbc: X: missile N at Y, M left`. Probe
  `PSTF_AiMissiles([on])` -> on, casts with more to throw, thrown, lost, last target. Test: `tests\ingame\ai_missiles.lua` (run line in its header; count
  throws, not objects: a knife that hits is gone at once, one that misses stays).
- Swarms (`[tbc] swarm`, `swarm_max`, `swarm_hp`; rules `src/modules/tbc/swarm.h`, grouping `Director::FormSwarm`): weak hostile neighbours of one kind
  in the turn order act at once; everybody keeps the initiative it rolled, anyone between two rats splits them. Kind = shown name, given once as a
  creature joins (combat.log `SWARM  X: swarms | has spells | too many HP beside the party | worth too much XP`, then `N act together: ..`): a test that
  raises HP before the fight starts gets no swarms. Survey of all creatures: `python -I tools/swarm_scan.py kinds [REGEX] | groups`.
  **Per-turn state lives in `struct Turn`** (tbc_module.cpp; `g` derives from it = the turn at hand, the other members wait in `g.mates`): a new field
  that belongs to one creature's turn goes there, never in `State` or a `static`. Code that runs for a given creature (hooks, rolls) opens
  `const ActAs as(id)` first; "is it its turn" = `IsActing(id)`, never `id == g.current`; per tick `WatchCast` + `ActingTick` run once per member, what
  belongs to the fight once in `OnTick`. One attack of opportunity at a time, it holds only its mover (`AooHolds`).
  Probe `PSTF_Swarm([on[, max]])` -> "id,id,.." acting now, on, max, swarms, turns in them, largest. Tests: `tools\itest.ps1 -Save 000000126 -Lua
  tests\ingame\tbc_swarm.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_swarm: ok|TEST FAIL' -Timeout 500` (rules on every tick; ends with
  swarm = 0, the toggle check) and `tbc_swarm_edge.lua` (same, `-Until 'tbc_swarm_edge: ok|TEST FAIL' -Timeout 900`: deaths, stun, attacks of
  opportunity, charm, real time and the Nameless One's death in the middle of one).
- Shared turns (`[tbc] shared_turns`, live, off with AUTOPARTY; `Director::SetShared`): party-side neighbours in the order act at the same time, in the
  swarm's `Turn`/`g.mates`/`ActAs` frame. `g` outside `ActAs` = the one with the player's orders (`g.focus`, `HasFocus()`; local to each PC); `GiveFocus`
  swaps it, `SwitchByPlayer` (card or portrait click = Lua `PSTF_TurnSwitch(id)`, any other selection = `LockSelection`), `MoveFocusOn` when it takes no
  orders any more. Whatever exists once in the game (target cursor, hotbar, End Turn key, camera, selection) must ask `HasFocus()` in per-turn
  code; no switch while a spell waits for its next target (`FocusAims`). Log `tbc: orders go to X (why)`, combat.log `GROUP`. Probes `PSTF_SharedTurns([on])` ->
  "id,id" of the group (the one with the orders first), "id:feet:used:hold;..", on, groups, largest, switches, selected ids; `PSTF_SetInitiative(id, n)`
  (lower first, from the next turn). Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\shared_turns.lua -Env @{PSTF_TEST_TICK='1'} -Until
  'shared_turns: ok|TEST FAIL|test tick error' -Close` (`tbc.shared_turns=0` fails it: the toggle check); two windows `test_turns.ps1 -Only T11`.
- Creature scripts: `python -I tools/bcs.py dump NAME | users NAME | who CRE | grep REGEX | audit` (BCS decompiler,
  which CRE/area actor runs a script, turn-based risk audit; index cache `build/bcs_index.json`, delete it after a mod
  changes scripts). Engine facts: INSTANT.IDS actions run at once; per-creature script timers (`StartTimer`) count down
  only inside the creature's own ProcessAI (CheckTimers every 15 of its AI updates), so held creatures' timers stand
  still; global timers run on world time. An AI turn ends at the first Wait after its action and ClearAI drops the
  rest of its queue: log `tbc: X: turn end drops queue [...] (script state lost)`, combat.log `QUEUE` / `TIMER` lines.
- Action economy classes (G12): every action the scripts/dialogues use has a class in `economy.h` (`ClassOf`: move, idle,
  free, cast, wait, forced, turn; `IsInstantFree` = the instant/cosmetic ones, `[tbc] instant_free`); `python -I
  tools/tbc_coverage.py economy` regenerates `tests/unit/economy_table.h` (unit test fails on an `undecided` action: a mod).
  In game: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_instant.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'}
  -Until 'tbc_instant: ok|TEST FAIL' -Close -Timeout 1000` (X; Attack: the Attack takes the action). `PSTF_TbcCurrent()` 7th
  value = the action id that took the turn's action. Engine fact: queued instants resolve inside ProcessPendingTriggers
  (ResolveInstants), so the economy never sees one as current there. Unit `CHECK_MSG(expr, name)` (mini_test.h).
  Runs and timed cosmetics (S123): `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_run.lua -Env @{PSTF_TEST_TICK='1'}
  -Until 'tbc_run: ok|TEST FAIL' -Close -Timeout 900` (party AI off; `instant_free=0` fails it: the toggle check). Timed
  cosmetics (`IsTimedCosmetic`) ARE current actions for a while: an AI playing one is busy, 2 s at most.
- Coverage plan G2/G7 drivers (`lib.lua`): `S.walkSpawn{x,y|region, from, foe|foeCre, foeAt, count, walker, pre, tick, check,
  done, clearBit}` (a walker in its own turn sets off a NearLocation/region block), `S.varSpawn{set, count, done, realtime}`
  (a variable mid-fight; `realtime = true` + env PSTF_TBC_NOFIGHT=1 = the A/B run), `S.clearBit/S.bitSet`; probe
  `PSTF_SetTrap(region|container id, trapped, detected)` (walkthrough saves' traps are sprung: arm them first; an
  armed word alone may fire a trap that casts nothing: AR0702 in save 178, use 176). More drivers: `S.trapTurn`,
  `S.boxTurn`, `S.doorTurn` (walkSpawn with `act`), walkSpawn `realtime`/`through`/`noHeal`, `S.heldOffUntil` (no held
  check while a load/area change moves everyone). A/B pattern: `SNNb` = the same file with env PSTF_TBC_NOFIGHT=1 and
  `realtime = S.id == 'SNNb'`. Engine facts: scripted UseContainer/OpenDoor/RestParty/walking onto a travel region do not
  run the click paths (no Opened/FailedToOpen, no travel; RestParty rests even with foes near): those need real input.
  New tbc toggles from the coverage runs: `stranded_end` (S53), `neutral_stands` (S58), `nudge_sees` (S142).
- Coverage plan phase 0 (self-test `tools\scenario.ps1 -Id P00`, Hive): probes `PSTF_Regions([r])` (trigger regions trap/info/
  travel with a point inside + doors/boxes: `id:kind:trapped:detected:name:script:x,y;`), `PSTF_RegionEnter(actor, rid)`,
  `PSTF_RoundTicks()`, `PSTF_Clocks()` (world +0x7820, real +0xCE14: PST SetGlobalTimer counts on REAL time),
  `PSTF_AreaRes([id])`, `PSTF_Cutscene()`; engine `src/engine/regions.*` (CGameTrigger, type 65), pure
  `src/modules/tbc/region_rules.h`. `lib.lua`: `S.area/areaVar/globalValue/globalTimer/regions/region/walkInto/openBox/
  spawnAt/afterRounds/dialogPath/setHour/runner` (queue test actions on `S.runner()`: held combatants run nothing). Logs:
  `joins the fight (spawned at tick N)`, `vanished (destroyed/schedule) mid-fight`, `held, queue grew [..]`, combat.log
  `TRAP`/`REGION`/`ROUND`, `cutscene mode on/off`, `fight N hands back` (`[tbc] cutscene_handback`).
- Coverage plan (`docs/TBC_COVERAGE_PLAN.md`, S51 on). Engine features: `python -I tools/tbc_coverage.py summary | list KIND [REGEX] | cover [--list]` (actions with their economy class, triggers, opcodes, spells by origin, item abilities, area projectiles, states, key bindings, options, ini keys; rules `docs/tbc_cover.tsv`). Scripts: `python -I tools/world_scripts.py summary | blocks [--cat C]
  [--owner area|trap|info|door|box|global|cut|cre] [--script S] | areas [AREA] | dlg [--cat C] | cover [--list]` (every
  area/region/door/container/BALDUR/cutscene block, creature spawn/override/..., hour-scheduled actor and dialogue action,
  categorised; walkthrough saves per area). `cover` matches each risk item to a scenario or n/a in `docs/world_cover.tsv`;
  `tests/tools/test_world_cover.py` fails on an uncovered item or a changed inventory (a mod: re-run, extend the cover file).
- Scenario tests in the player's walkthrough saves (`docs/SCENARIO_TEST_PLAN.md`: 50 hard fights/scripts, outcome per
  scenario): `tools\install_walk_saves.ps1` copies `Documents\...\all saves\save` as slot + 700000 (`000700162` = "144
  Spoke To Ravel"); `tools\scenario.ps1 -Id S14 [-Shots]` runs `tests\ingame\scenarios\S14_*.lua` behind `lib.lua`
  (header `-- scenario: save=.. env=.. timeout=..`; invariants held/stuck/endless; log scan; exit 0 ok, 1 ISSUE, 2 FAIL);
  `-Id S00 -Save PREFIX` lists a save's creatures. Probes: `PSTF_Queue(id)`, `PSTF_Timers(id)`, `PSTF_FindActor(name[, n])`,
  `PSTF_Actors([r])`, `PSTF_ActorRefs()`; read a variable with `PSTF_Trigger(who, 0x400F, value, '', 'AR0403MortalKombat')`
  (Lua `S.global`). Unattended fights need env `PSTF_TBC_AUTOPARTY=1`. Spawned CREs lack their area actor's script:
  `ChangeAIScript("SCRIPT",0)` (see `bcs.py who CRE`). `lib.lua` drivers: `S.stepCaster{name, cre, script, last}`
  (LOCALS counter, BCS `LOCALScd_int_0` = LOCALS + `cd_int_0`) and `S.chainCaster{name, casts, turns, done}`; S.find takes
  the shown name; one action per `PSTF_EvalAs` (C:Eval runs only the first); saves that load in a banter dialogue are
  stepped closed (`worldScreen:StepDialog()`). `[tbc] keep_queue`: AI queue kept across turns (combat.log `QUEUE ... keeps`),
  held creatures' `ProcessPendingTriggers` waits for their turn.
  The Nameless One's death in a fight: a `CScreenWorld::StartDeath` hook (`engine::InstallDeathHook`) ends the fight so the
  engine's queued party LeaveAreaLUA (revival point / Mortuary) runs; log `tbc: the Nameless One gets up: ...`, combat.log
  `DEATH`; S46 asserts he gets up >= 300 px away, `S46b` = the real-time A/B.
  `[tbc] start_sees`: a hostile starts or joins a fight only when a party member's vis-map bit covers its tile (walls and
  closed doors block it; our slot-14 combat bit is masked out) or it is engaged with the party/combatants (census.h
  `Engaged`); log `tbc: X is hostile and near but unseen ...` once per creature. Probe `PSTF_Seen(id)` -> vis bits, engaged.
  S182 (AR0901 guards behind closed doors) is its test; `with_ini.ps1 -Set 'tbc.start_sees=0'` makes it ISSUE (toggle check).
  `[tbc] stalemate_rounds` (3): quiet whole rounds end the fight (log `fight N over (stalemate: ...)`, then
  `tbc: no new fight: the stalemate's creatures stand as they stood` until one moved/was hurt). `S.brawl{rounds = N}`. An AI waiting with a SetGlobal/IncrementGlobal/timer still queued is not
  nudged (log `not nudged: its script still sets a variable behind its Wait`): its turn ends, the queue carries over.
  A script pass whose response is bookkeeping only (SetGlobal; Help) moves the nudge by one more pass, three times a turn at most
  (`Economy::ScriptBookkept`, seen in `HookPendingTriggers` while the response is still queued: instant actions never show as the running
  action; combat.log `its script only did bookkeeping`). Without it Encounters' Hive wizards punched on their first turn.
- Attacks without the weapon-speed wait (`[tbc] quick_attacks`, live, turn-based fights only; pure `src/modules/tbc/swing_skip.h`, unit
  `test_swing_skip.cpp`; `QuickAttack` in tbc_module.cpp). Engine fact: a swing goes by the tables RNDBASE1..5.BMP (attacks per round; across = tick of the
  attack round, sprite +0x48B2; down = speed 0..10 rolled per round, +0x4864): 10..14 = a swing begins **and arms the hit** (jump past that cell and it plays
  without a roll), 7 winds up, 9 hits, 6 cosmetic; one attack at speed 6+ begins at tick 34. combat.log `SWING`. Trips keep their slow wind-up.
  Turn lines (`SelectForTurn`): the engine counts each as a click (+0x49AE), over 8 = the annoyed lines, so a turn starts that count again. Test of both:
  `tests\ingame\tbc_quick_attacks.lua` (run line in its header; its first half = the old way). Probes `PSTF_QuickAttacks([on])` -> on, skips, ticks;
  `PSTF_TurnVoice(id[, calm])` -> count, calm (0 = the A/B).
- The player's action over = the turn over (`[tbc] attack_ends_turn`, live, on; pure `AttackOver` (a swing came) and `ActionOver` (spell, item, Block)
  in turn_control.h: nothing in progress for 8 ticks, no walk, not aiming; never after Run or Withdraw, never for the AI), but only when walking off
  would provoke an attack of opportunity (`WouldPunishWalk`, decided once a turn by `AttackEnd`); else the turn stays open. combat.log
  `END .. its attack|spell|item use|block is over`, `FREE`. Probe
  `PSTF_AttackEndsTurn([on])` -> on, turns ended, turns left open. Tests: `tests\ingame\tbc_attack_ends.lua` (run line in its header; its part 2 = the
  toggle check), `tbc_attack_ends_free.lua` (kills the only foe near: the turn stays his), `tbc_action_ends.lua` (Bandages, a spell, Block, option off,
  no foe near). A test that needs the turn after an attack, a spell or an item switches it off.
- An AI runs before its first steps or not at all (user's rule): `MayStillRun` (2 ft) in maneuvers.h, by the engine's path (`DirectedAi`, a script's
  walk up to a foe too), the way round the crowd (`RunsBeforeWalk`, `RunsRoundCrowd`) or a path that came late (`LatePath`). combat.log `AI .. runs from the
  start`. Who ran never attacks: `Economy::GiveBackWalk` says when an attack that only walked gives its action back. An attack ordered at the end of a
  way round goes by the creature's id (`engine::OrderAt`), never by its script name, which a whole pack shares. Tests: `tests\ingame\tbc_run_first.lua`,
  `tbc_run_noattack.lua`, `tbc_same_name.lua` (run lines in their headers).
- No axe cursor and no "NN%" over a foe once the action is used (`AttackCursorShows` in hover.h, `engine::InstallAttackCursorFilter` on
  `CGameSprite::SetCursor`'s vtable slot). Probe `PSTF_AttackCursor([on])` -> on, times left out, cursor shape (12 = axe), chance (-1 = none). Test:
  `tests\ingame\tbc_cursor_action.lua` (run line in its header; it switches the filter off itself: the toggle check).
- Items on an ally in turn-based fights: UseItem walks up first, and an item used on the walk's last tick was gone before the economy saw the
  action, so it was free. `HookUseItem`/`HookUseItemPoint` (engine/combat.cpp) note who really used one, `Economy::SawItem` takes the action (log
  `tbc: X used an item at the end of its walk`). Test: `tests\ingame\tbc_item_use.lua` (run line in its header; prefix `pstfItemUseLook = true` = report
  all faults, for the A/B with an old DLL).
- Used items (`engine::AddItemUseListener` in `engine/combat.*`: told once per item really used, also on the inventory screen, on the user's PC only):
  the item's name over its user (`[tbc] item_names`, live, needs `combat_text`; unidentified = that name; used in the inventory = said when the world is
  back). Engine fact: a cast's line is FeedBack, `UseItem` has none. Probe `PSTF_ItemNames([on])` -> on, shown, waiting. Test:
  `tests\ingame\item_use_name.lua` (run line in its header; its part 4 = the toggle check).
- Status sounds (`[sound] wear_off`, `paralyze`, live, need `tbc.enabled`; pure `StatusSounds` in conditions.h): from `WatchStatuses`' events, the ones the combat
  text shows, also with `combat_text` or `conditions` off; one per look (250 ms), wear-off at most once a second. Each has its own slot (`UiSoundSlot`), so neither cuts
  a save's or a roll's sound. `sounds/*.wav` = the user's .ogg 10 dB down. Log `tbc: paralysis sound`, `tbc: wear-off sound`. Probe `PSTF_StatusSounds([wear_off[, paralyze]])`
  -> both switches, times each played. Test: `tests\ingame\status_sounds.lua` (run line in its header; its last step = the toggle check), in a fight `status_sounds_tbc.lua`.
- An item's own sound = opcode 174 in the ITM, as Bandages and the charms have it, never a hook (user's rule). `[sound] needle_sound` (restart only;
  `needle_sound.cpp`): `data/needle` (NEEDLE.ITM + PFNEEDLE.WAV, `python -I tools/make_needle.py`) -> `assets\needle`, an override folder only while on; another
  mod's `override\NEEDLE.ITM` keeps ours out. Probe `PSTF_NeedleSound()` -> on, another mod's. Tests: `test_needle_sound.py`; `item_use_name.lua`, also under
  `with_ini.ps1 -Set 'sound.needle_sound=0'` (then it must hear nothing).
- Footsteps (`[sound] footsteps`, on, restart only; pure `src/modules/sound/footstep_logic.h`, `footsteps.cpp`, `engine::InstallSteps`): the engine plays
  them by itself (`AIUpdateWalk`, every N ticks of a walk, as often as the feet land but not on the same frame, channels 18/19; N = `GetSndWalkFreq`, unset for PST's bodies = every tick, ours 8 = `kStepTicks`, 6 = `kRunStepTicks` while the run cycle shows), silent only because PST ships no `WAL_nn`.
  `data/footsteps` -> `assets\footsteps`, an engine override folder only while the switch is on. Torment's bodies: `GetSndWalk`'s vtable slot is ours, answers
  `PFS<floor S W D G T A>[C|P]<n>` (`StepName`): IWD's step for the floor, chain or plate mixed in by RESDATA `armor` (1 = chain, 2 and 7 = plate; PST's
  type 1 rings like mail in its hit sounds, "leather" is only hitmat.py's name for it), nothing for what floats (`NoFeet`). BG2/IWD bodies of mods ask for
  `WAL_nn` by the engine's rules; all sounds, including water (`WAL_01`), are IWD's. `python -I tools/footsteps.py extract|check` (needs IWD:EE; loudness
  = the games' 25 % channel, PST's is 100 %). Engine fact: Baldur.lua 'Game Options'/'Footsteps' silences the party only. 'Disable Foot Steps During Combat' (1 unless set, CInfGame +0xB9FC) silences
  everybody while the area's battle counter is above 0: a panel key and part of the recommended setup (0), test `tests\ingame\footsteps_fight.lua` (run line in its header). A new armoured or floating body: a row in
  `ArmorLetter` / `NoFeet`. Probe `PSTF_Footsteps([id])` -> on, cells walked by that creature's kind of body, last sound; log `sound: footsteps: body X: ..`.
  Test: `tests\ingame\footsteps.lua` (run line in its header, with `sound.footsteps=0` = the toggle check).
- Short pictures in turn-based fights (`IsMomentPicture`, `MomentBook` in round_rules.h): a spell's or item's picture (op 369..373, attached kind
  0xFF) or colour glow that lasts less than a round runs on world time, not on its owner's round clock, else it loops until the owner's next turn
  (Bone Charm). What has one: `python -I tools/short_fx.py [REGEX] [--glows]`. Log `combat: X: attached picture, N ticks: world time|round clock`.
- Wait instead of rest (`[menu] wait_instead`, live, on; pure rules and menu `src/modules/menu/wait_menu.h`, `wait.cpp`, adapter `engine/rest.*`):
  `CInfGame::CanRestParty` is watched for a refusal (its strref); a frame later PSTF_WAIT takes the place of the game's message
  (WORLD_BOTTOM_MESSAGE or POPUP_INFO) with the same words and 1 to 4 hours (4500 ticks each, `CTimerWorld::AddCurrentTime`, what the script action
  AdvanceTime calls). Not in a fight (area battle counter > 0), dialogue or cutscene, not for an inn's room, not when the host allows no resting. Engine
  fact: regeneration catches up on the time that passed. Probe `PSTF_Wait([hours])` -> passed, offers, waits; log `menu: rest refused ..`, `menu: wait N
  hour(s): ..`. Unit `test_wait_menu.cpp`; in game `tests\ingame\wait_rest.lua` (run line in its header; its option-off step = the toggle check).
- Attack die (`[tbc] dice_panel`, default 0 since 2026-12-30: its tests and clips need `with_ini.ps1 -Set 'tbc.dice_panel=1'`; pure logic `src/modules/tbc/attack_die.h`, GL `engine::DrawDie` with a colour
  palette): spins while the active creature (swings left, at its target, no path) or an AoO reactor swings, stops on the
  engine's roll (settle <= 240 ms, never later), "[d20] + mod = total" + verdict; light brown, gold crit, red nat 1. Panel
  above the bar's left end right of the BG3 portrait column (`DiePanelRect`). A spin with no roll fades after 2.5 s and that
  creature gets no new spin until it rolls (stuck walkers). Test: `tools\launch.ps1 -Save 000000200 -Lua tests\ingame\attack_die.lua
  -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'attack_die: ok|TEST FAIL' -Close -Timeout 600` (roll -> stop
  <= 300 ms, panel clear of 8 portraits, crit colours). Probes `PSTF_AttackDie()` (phase roll total look settled alpha spins
  rolls draws fails rect), `PSTF_RollProbe(0, ok, roll[, crit])`, `PSTF_DiceRect(sw, sh, bg3, bar_top)`; log `tbc: attack die ...`.
- Initiative dice (`[tbc] initiative_dice` (default 0), `initiative_dice_sounds`; pure `src/modules/tbc/init_dice.h`, d10 `src/modules/rolls/d10.h`,
  GL `engine::DrawD10` (die_draw.cpp: kite faces, still materials `u_mat` bone/ink/ember/metal/gem/smoke, glitter `u_speck`, `u_shadow`
  1 = black silhouette rim, 2 = soft round floor shadow), menu PSTF_INIT (hud.cpp `BuildInitDiceMenu`); reference clip
  `build\ref\initiative\clip.mp4`, frames in that folder): one d10 per combatant (16 at most) thrown from off screen, all from one
  side (`InitThrow::Side`), to spots scattered over the screen (`InitScatterSpots`, clear of the banner and bars), fixed to the screen;
  the throw is simulated whole and its start pose = turn(end)^T * rest, so it lands on the roll, turned its own way. Red for foes, a
  resin look per companion (`InitStyleFor` by script name), the owner's name under each die; the portraits wait (`pstfTbc.ini`).
  Sounds: Kenney's CC0 Casino Audio (`python -I tools/make_dice_sounds.py` downloads it from OpenGameArt to `build\sfx_src\`, SHA-256
  checked) -> `data/override/PFDTHR1..4.WAV` (one die), `PFDMNY1..3.WAV` (a handful), on the GUI channel (`sym::kChannelGui`) at each
  die's landing and hard knocks (`PickSounds`). Off by default. Test: `tools\with_ini.ps1 -Set 'tbc.initiative_dice=1' -Run {
  tools\launch.ps1 -Save 000000200 -Lua tests\ingame\init_dice.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until
  'init_dice: ok|TEST FAIL' -Close }` (the default, off, fails it: the toggle check); a video with sound: `tools\record.ps1 -Out build\rec\init_dice\initiative.mp4 -Width 1920 -Launch @{Save='000000200';
  Lua='tests\ingame\init_dice.lua'; Env=@{..}; Until='init_dice: ok|TEST FAIL'}`. Probe `PSTF_InitDice([quiet])` -> on, dice, throws,
  t, still ms, end ms, dice on their roll, knocks, sounds, draws, fails, portraits hidden; log `tbc: initiative dice: N thrown ...`,
  combat.log `INIT`.
- Real input (G19, `src/engine/input.*`, `src/modules/dev/input_probe.cpp`, pure `input_queue.h`): `PSTF_Input(script)` pushes
  SDL events into the engine's own queue (`SDL_PushEvent`, read by `CChitin::ProcessEvents` like a hand), one per main-loop
  iteration: `move X Y` (UI px) / `world X Y` (area px; a button press re-resolves it if the view moved) / `down|up|click B [2]`
  / `key K [MOD]` / `kdown`/`kup` / `wait MS`; log `input: ...` per event (with the engine pick at a press). Probes
  `PSTF_InputState()`, `PSTF_ScreenToWindow(x,y)`, `PSTF_ObjectPoint(id)` (a point the object's own IsOver takes),
  `PSTF_ClickObject(id[,x,y])` (the object's own OnActionButton, vtable +0x78: what a left click on it runs; injected motion
  never makes the area pick a container, so container/door/region clicks go through it). Engine facts: Escape in the world
  opens the game menu; the map screen runs the world (vanilla too); the container panel and the rest refusal box pause it.
  Test `tests\ingame\input.lua` (save 126, env `PSTF_DLG_TEST=1; PSTF_TBC_NOFIGHT=1`). lib: `S.clickWorld`, `S.clickObject`,
  `S.key`, `S.inputIdle`; `click = true` in boxTurn/doorTurn/walkSpawn (party AI off, the others' turns ended: `o.manual`).
  G19 suite `tools\scenario.ps1 -Id S161`. `tools\itest.ps1 -Lua F [-Save] [-Env] [-Until]` = launch.ps1 quiet + our lines.
- Cast suites (G14/G15): `python -I tools/cast_list.py spells|items|weapons` (Lua tables); scenario header `list=...`
  prepends one, `tools\scenario.ps1 -Id S134|S130|S132 [-Only RES,..] [-Env @{..}]`. One `S134:`/`S130:`/`S132:` line each.
- Options and toggles: `tools\with_option.ps1 -Set 'Game Options/Difficulty Level=5' -Run { .. }` (Baldur.lua, restored after),
  `tools\with_ini.ps1 -AllOff | -Set 'tbc.x=0' -Run { .. }` (deployed ini, restored). `PSTF_Patches()` = every write our DLL
  made into Torment.exe (`tests\ingame\alloff.lua`: with every switch off only the dev sites 144254/22627A).
- Fault injection (G22 S179): env `PSTF_FAULT=site:index[:call]` (site tick|pre|overlay|composite|floor; tick handlers are
  logged `tick: handler N = name`), `tools\scenario.ps1 -Id S179 -Env @{PSTF_FAULT='tick:3:600'}`.
  The injected fault logs `injected fault (PSTF_FAULT)`, not `CRASH (` (launch.ps1 stops at that); a tick handler may
  register an on-fault cleanup (`AddTickHandler(fn, name, on_fault)`: tbc ends its fight). `scenario.ps1` keeps each run's
  logs as `build\scen\<Id>.log` / `<Id>.combat.log`.
- G23 / G22 drivers (2026-11-29): `lib.lua` `S.trackTurns(cur, frame)` (call each tick; `S.turns[id]` = per-turn round,
  ticks, action used, swings; `S.lastTurn`, `S.turnText`), `S.dead(id)` (HP or STATE_DEAD), `S.slotOf(id)` (PlayerN = slot+1:
  dead party members are targeted that way). Engine facts: an early-save Nameless One is a fighter, his mage level counts
  only after `SetNamelessClass(MAGE)`; a scripted Knock unlocks a door only when cast at the door's script name; a
  scripted Speak with Dead at a corpse is never cast (both modes); Hold Undead's op109 has no status icon in real time
  (read `PSTF_StatusFxEffects`). A game load is detected by the world clock going back (`fight N over (game loaded)`).
- Spell cinematics (`[cinematic]`, `src/modules/cinematic/`, adapter `engine/cinematic.*`, symbols.h "spell cinematics"): PST's
  CPsSpell* objects call `CPlanescape::SetGameFreeze` (world frozen, g_PST +0x670, UI hidden byte 1407B832A, input off) and
  `CInfinity::SetZoom`, and flash solid frames (`CGameArea::SetScreenFlash`: area +0xFCC count / +0xFD0 colour; the world is not
  drawn under it). `keep_ui` redirects CBaldurEngine::RenderUI's `jmp uiDrawMenu` and draws the menus with the byte cleared (input
  stays blocked), `no_zoom` skips SetZoom calls returning into the spell code (kVaSpellCodeLo/Hi), `soft_flash` + `flash_strength`
  (%) takes the flash frame over and draws it translucent after the world pass (`InstallWorldPostDraw`, `DrawWorldTint`). Test:
  `tools\launch.ps1 -Save 000000990 -Lua tests\ingame\cinematic.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until
  'cinematic: ok|TEST FAIL' -Close -Timeout 300` (Ax of Torment: freeze + UI + 6 blue flashes; Rune of Torment: zooms skipped).
  Probe `PSTF_Cinematic()` (toggles, frozen, hidden, freezes, ui frames, zooms skipped/passed, flashes, drawn, last colour).
  Painted scenes: Deathbolt, Stygian Ice Storm, Mechanus Cannon, Celestial Host, Abyssal Fury are drawn for a view 640 px wide
  (`CInfinity::MAXZOOM_IN`): never skip their zoom (`kPaintedScenes` in `cinematic_logic.h`). `fit_zoom` = ice storm fitted to the screen, the
  player's zoom back after every spell. `tint_end` = a screen tint with a step of 0 gets one (`RestoreTint` hook; Infernal Orb at night).
  White-outs = the engine's uBrightness/uGamma per draw (vid +0x184/+0x180), which clips the world before our lighting pass: taken over as
  brighter + a veil (`TakeWhiteOut`). What we draw into the world asks `engine::SceneShown(area)` first (0 = a spell made it black).
  Test of all of them, about 5 minutes with the movies CANNON, METEOR, CONFLAG, RUNE, DRAGON: `tools\itest.ps1 -Save 000000990 -Lua
  tests\ingame\cinematic_spells.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'cinematic_spells: ok|TEST FAIL' -Timeout 500`,
  then `python -I tools/big_sheet.py OUT.png [RES[:every[:from-to]] ..]`. Probe `PSTF_Zoom([z])`.
- A movie spell belongs to its caster's turn from the first frame to the last: its object is a cinematic, never a lingering cloud (`LingeringFn`;
  Conflagration was one and left the world dark and frozen until the caster's next turn). Test: `tests\ingame\tbc_conflagration.lua` (run line in its
  header, needs `tbc.turn_based=1`; prefix `pstfConf = {spell = 2802}` = another movie spell).
- Lingering projectiles (`round_rules.h` `SwarmHits`, `ProjectilePace`): a Swarm Curse in a fight bites each victim at its own turn starts and flies
  off on world time when nobody alive has bites left; anything else that lingered and no longer counts as landed flies off on world time too. Log
  `tbc: X's Swarm Curse .. landed on N (..)`, `Swarm Curse .. bites, N to come`. Shroud of Shadows
  (SPWI408, `StaysOnCaster`) is found by its spell when its projectile first updates: a round of ticks per caster round in any turn, never in
  `CasterProjectiles` (it held the turn up to the 300-tick cap). Log `stays on its caster (AIUpdate ...)` gives its AIUpdate for a symbol.
- Floor light of missiles (`[cinematic] floor_light`: 0 vanilla gray, 1 the missile's colour, 2 none = default; table `kFloorLights` in
  `cinematic_logic.h`): the engine draws `GRNDGLOW` under six spells' missiles from `CInfinity::FXLockPrepForLighting` (hooked; intensity
  0 = the engine skips it). Test: `tools\with_ini.ps1 -Set 'hires.effects=1' -Run { tools\launch.ps1 -Hires -Save 000000990 -Lua
  tests\ingame\floor_light.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'floor_light: ok|TEST FAIL' -Close -Timeout 300 }`.
  Probe `PSTF_FloorLight([0|1|2])` -> drawn, tinted, last r, g, b, left out; log `cinematic: floor light of BAM: ...`.
- Live in-between pictures of HD spell effects (`[smooth] effects`, needs `[hires] effects` and `interpolation`; rules and `.HDM` format
  `src/modules/hires/effect_motion.h`, shader `u_t` in `hires_sprites.cpp`): the shader warps the last picture and the new one towards
  each other with a motion map per step. Maps: `D:/hires/venv/Scripts/python.exe -I tools/hires/effects.py motion [--spell ..] [--force]`
  (after `run`; FILM's motion, this PC's GPU, seconds per BAM). Engine fact: some effects step unevenly (Spiritual Hammer 1, 3, 1, 3
  ticks), so each has its own even clock, 2 to 3 ticks behind. Test: `tools\with_ini.ps1 -Set 'hires.effects=1' -Run { tools\launch.ps1 -Save
  000000990 -Lua tests\ingame\hires_motion.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'hires_motion: ok|TEST FAIL'
  -Close -Timeout 300 }` (shots `logs/motion_<RES>_<tick>_{from,half,to}.bmp`). Probe `PSTF_EffectMotion([on[, t]])` (t = hold every
  step there); log `hires: step RES cycle C frame F ...` (first 200 steps: how the engine steps it, why a step has no in-between).
- HUD art (turn strip action icons, hover-card HP bar, movement bar): `python -I tools/make_hud_bams.py [--only NAME,..]
  [--preview OUT.png]` -> `data/override/PFACT{OK,NO,HG}.BAM` (green / red enamel gems in a bronze bezel, 24-frame hourglass that
  drains and turns over; Lua `pstfHourglassFrame()`), `PFHPBAR`/`PFMVBAR` (frame 0 track in an iron frame, frame 1 glass) and
  `PFHPFIL`/`PFMVFIL` (51 frames, one per 2 %: Lua `pstfShareFrame` picks it, the texture is never stretched). Unit test
  `test_hud_art.cpp`. HUD icons follow the PST UI, not flat or cartoon shapes: worn bronze/iron bezels like the bar's round
  metal knobs, enamel or glass with grain and a small ivory glint, a thin dark rim; look at a fight shot (`tbc_hud.lua` with
  `PSTF_SHOT_DIR`) next to the engine's own bar before keeping one.
  Look test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\hud_art.lua -Env @{PSTF_TEST_TICK='1'; PSTF_SHOT_DIR='<dir>';
  PSTF_SHOT_EVERY_MS='300'} -Until 'hud_art: ok|TEST FAIL' -Close` (hover card on an enemy, green gem -> hourglass -> red gem).
- Keyboard camera (`[smooth] key_scroll`, rules `src/modules/smooth/key_scroll.h`, hook `engine/key_scroll.cpp` on
  `CInfinity::AdjustViewPosition`): one speed in all eight directions, sub-pixel rest kept. Engine facts: vertical is 0.75
  of across, diagonals 0.75/0.5, and the rest dropped per frame makes left/up faster than right/down (measured right 477,
  left 644, up 495, down 330 px/s). Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\key_scroll.lua -Env
  @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'key_scroll: ok|TEST FAIL' -Close` (needs the WASD keymap). Probe
  `PSTF_KeyScroll([reset[, on]])` -> on, key direction, frames, ms, dx, dy, view x, y; log `key scroll: direction N at P px/s`.
  Held keys: the engine keeps one direction state (area+0x234) and drops a press that does not fit it (opposite keys,
  three keys, left held + roll up->down: let go of up = left only); `CScreenWorld` vtable OnKeyDown/OnKeyUp slots track
  the four keymap scroll keys (actions 189..192, game+0xBB80/+0xC350) and the newer of two opposite keys wins (`KeyHeld`);
  log `key scroll: held keys give direction N, the engine had M`. Test `tests\ingame\key_scroll_seq.lua` (same env,
  `-Until 'key_scroll_seq: ok|TEST FAIL'`; its second half = the engine's drop with our rule off, the toggle check).
- Screen shakes and menu fades at tick rate (`[smooth] screen_effects`), mouse at the screen edge by the key-scroll rule
  (`[smooth] edge_scroll`): anything the engine steps once per DRAW ends too early with draw-only iterations, so a new one is
  held on them (`engine::InterpTickFrame()`). Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\smooth_pan.lua -Env
  @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'smooth_pan: ok|TEST FAIL' -Close`. Probe `PSTF_ScreenFx([on])` -> on, shakes,
  last one's ticks/draws/steps, menu fades, ticks/draws/steps; logs `smooth: screen shake over`, `smooth: menu fade over`.
- HD areas (`[hires] areas`, `src/engine/hires_tiles.*`, `src/modules/hires/`, `docs/HIRES_PLAN.md`): x4 TIS (header tile dimension 256)
  + 2048 px PVRZ pages in `<game>\pst_forever\assets\hires`, which BGGetPrivateProfileSection("OVERRIDES") hands to the engine as an
  override folder (nothing in Baldur.lua); CVidTile::RenderTexture draws them with the 64 px world quad and 256-texel UVs. Art pipeline
  in `D:\hires` (ComfyUI + venv + SeedVR2 7B/3B INT8 models; start: `D:\hires\venv\Scripts\python.exe D:\hires\ComfyUI\main.py --port 8188`):
  `D:\hires\venv\Scripts\python.exe -I tools/hires/batch.py [--only AR0205] [--status]` (extract, upscale in ~1024 px pieces,
  doors, build, verify, install; resumable, log `D:\hires\work\batch.log`); single steps `tools/hires/area_x1.py`, `upscale.py`,
  `build_area.py`, `verify_area.py`. Test: `tools\launch.ps1 -Save 000700024 -Lua tests\ingame\hires_area.lua -Env @{PSTF_TEST_TICK='1';
  PSTF_TBC_NOFIGHT='1'} -Until 'hires_area: ok|TEST FAIL' -Close` (AR0205; vanilla look: `with_ini.ps1 -Set 'hires.areas=0'`). Probe
  `PSTF_HiresState()` (hd, black = untextured tiles left to the engine, fallback must stay 0, scale).
- **HD art farm** (`tools/hires/farm.py`, run it with `D:\hires\venv\Scripts\python.exe -I`): upscales creatures, effects and area
  animations on all three PCs and builds the game files; resumable. `--detach` (runs on without the session, restarts itself),
  `--status`, `--stop`, `--kinds sprites,effects,anims,sample`, `--only REGEX`; log `D:\hires\work\farm.log` (percent, hours left,
  `FAILED`, `built`). A code change in `sprites.py`/`effects.py`/`area_anims.py` counts for a running farm only after `--stop` and a new
  start; build-side changes need `<kind>.py build --force`. Every upscale is SeedVR2 7B, one latent per frame
  (`sprites.infer_each`): never feed an animation as a plain video, four frames share a latent and fast limbs smear.
  Creature colours, HD against the original in every palette the game uses (CRE colour bytes, weapon colours; ~1 min):
  `palette_audit.py [--who REGEX] [--only BAM] [--fixed] [--frames N] [--dir HDS_DIR] [--sheet OUT.png [--sort part]] [--sheet-of BAM:FRAME:ROW-ROW]`
  (same python; run it after a sprite `build`; test `tests/tools/test_hires_palette.py`; results 2026-12-22 in HIRES_PLAN phase 3).
  Check what is done: `audit.py sprites|effects|anims|areas [--top N] [--sheet OUT.png]` (worst spots against the x1 art).
  Before a new recipe goes into a batch: `farm.py --kinds sample`, then `sample.py sheets DIR` (one direction of all 98 creatures).
- HD creature sprites (`[hires] sprites`; `src/modules/hires/hires_sprites.cpp`, format
  `sprite_file.h`): a creature blit whose BAM has `<game>\pst_forever\assets\hires\sprites\<BAM>.HDS` goes into our buffer
  (`gl_world SetSpriteReplace`) and the x4 frame is drawn in its place; colours (tint, night, glow, fade) and wall clipping come
  from the engine's own pixels low-passed, the file adds detail and outline. Frames are read ahead on a thread
  (`frame_reader.*`; `PSTF_HiresSprites()` -> `ahead=`, `mb=`, `load_ms_max=`), `[hires] cache_mb` of them stay on the GPU (LRU). Speed in a crowd (frames/s
  against the engine's sprites, longest load): `tests\ingame\hires_crowd.lua`, save 000000200, `-Until 'hires_crowd: ok|TEST FAIL'`. Art: `farm.py --kinds
  sprites`, then `tools/hires/sprites.py build|status [--who "Nameless One"] [--only REGEX]` (directions in a
  row, floor-brown background: black gives a dotted rim, key colours tint the body).
  Clean-up is part of `build` (`matte()`): the outline is cut along the upscale's own edge (blurred x1 mask says where it may lie,
  the difference from the floor brown where it does), leftover brown at the edge takes the nearest body colour. Never cut with the
  x1 mask: it stamps the pixel staircase on the edges. A change there needs `build --force`, no new upscale. The lighting's
  coverage and sprite buffers use the HD outline too (`EngineSpriteDraw::hd`). Recipe, tests and what is open: HIRES_PLAN phase 3.
  Self-lit creatures (lighting emit 8: Ignus, fire elementals) get their HD picture too: `WantsSpriteBody` (`gl_world.h`)
  lets the body through when the emit has bit 8 as well as bit 1, and the whole-body emissive cover is redrawn from the
  HD frame (`redraw`'s `hd`), so the unlit pixels (the scene's HD draw) and the cover are the same picture.
  Test: `tests\ingame\hires_ignus.lua`, run line in its header (needs lighting's self-lit frames: `PSTF_LightFire`).
  Baked floor shadows (palette entry 1) are cut before the upscale; creatures with it elsewhere: `data/bamshadow.tsv` (written by
  `python -I tools/sprite_depth/sprite_depth.py shadows`, read by `load_bam` and the lighting module). Its end is
  `data/bamshadow_mods.tsv` copied as is: other mods' creatures (Planescape Torment Encounters' BG2/IWD ports, whose shadow
  that mod moves off entry 1 so it shows without our lighting). Update it from that mod's `lib/bamshadow.tsv`, then re-run `shadows`. Probe `PSTF_LightBamShadow()`
  -> rows, draws put right; test `tests\ingame\hires_shadow.lua` (same env, `-Until 'hires_shadow: ok|TEST FAIL'`).
  Each weapon has its own BAM set (`*NOFB` = unarmed). Test: `tools\with_ini.ps1 -Set 'hires.sprites=1' -Run { tools\launch.ps1 -Save
  000000126 -Lua tests\ingame\hires_sprites.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'hires_sprites: ok|TEST FAIL'
  -Close }`, then `python -I tools/hires/sprite_shots.py OUT.png` (old | new).
  Creatures recoloured per CRE (townies, thugs, zombies: key-colour ramps in BAM palette blocks 4..7, PAL32.BMP rows from CRE bytes
  0x2C..): upscaled once in a guide palette, .HDS version 2 carries each texel's palette block, the shader takes the colour from the
  engine's x1 pixels of that block. Test `tests\ingame\hires_recolor.lua` (same env, `-Until 'hires_recolor: ok|TEST FAIL'`), sheet
  `python -I tools/hires/recolor_shots.py OUT.png [--box L,T,R,B] [--zoom K]`; colour check without the game:
  `D:\hires\venv\Scripts\python.exe -I tools/hires/recolor_sim.py BAM FRAME OUT.png` (hue leak, exit 1 over the limit). Weapons in party hands are the same case
  (palette block 7, item opcode 7 place 21 = PAL32 row): `tests\ingame\hires_weapon_colour.lua` (run line in its header), sheet
  `python -I tools/hires/weapon_shots.py OUT.png`. Probe `PSTF_HiresSprites([on])`; `PSTF_LightShot(path, 1)`
  = full-size shot. Probe `PSTF_ScratchQuad()` -> `base=14601AEC0 s0=x,y s1=x,y`: the scratch-surface region an HD
  sprite replacement re-draws after a batch flush (`engine::ScratchQuad`); `base=0` = the engine's scratch reference
  did not match, so no re-draw is made and the sprite samples the first object of the batch. `hires_sprites.lua`
  asserts the base is the engine's own quad (0.1.9 crashed writing that region to address 0 â€” see "Compiler hazard").
  Creatures with a weapon BAM of their own (Encounters' skeletons and yuan-ti, one blit of two cells): `WantLayers` joins both HD
  frames into one picture on the GPU (`JoinedFrame`, order from `engine::LayerOrder`, cached under both keys) and the rest treats it as
  one creature; no HD picture of both = the engine's own draw. BG2's 6x6 placeholder weapons (`MYU?[ACS]A4`) have no .HDS on purpose.
  Test (needs that mod and its HD creatures): `tests\ingame\hires_weapons.lua`, run line in its header. Probe `PSTF_HiresLayers([on])` ->
  on, pictures joined, draws, draws left to the engine (0 = the old way, the toggle check).
  Their upscale gets them twice as big and softened (`infer_soft`): fed as they are, the model inks an outline round every pixel. Loot piles' ground icons (the items an ARE type-4 container holds: ITM +0x44 "Ground icon", `CItem::GetGroundIcon`; PST:EE's five WMT* BAMs in `tools/hires/ground_bams.txt`, written by `python -I tools/hires/sprites.py list`) go through the same pipeline and the same replacement path (a pile's icons are FX-surface cells like a creature composite). Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\hires_ground.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'hires_ground: ok|TEST FAIL' -Close` (drops one item of every icon, checks the counts and the toggle; shots `logs\hground_<hd|sd>.bmp`), `tests\tools\test_hires_ground.py`. Probe `PSTF_HiresDrawn([PREFIX])` -> `WMTREZR=12,...`: replacement draws per .HDS resref since the start.
- HD preloading (`[hires] cache_mb` 6144, `preload_area`, `preload_effects`; rules `src/modules/hires/preload_logic.h`, threads
  `preloader.*`, upload `PumpPreload` in hires_sprites.cpp at most 2 ms per drawn frame): the cache size is the ini's, capped at the
  card's memory - 1.5 GB (NVX/ATI meminfo; log `hires: frame cache N MB (... video memory M MB ...)`). Area: once a second every creature
  on the map -> its animation id -> RESDATA.INI codes (`DWLKHLMB` -> `HLM`; NOD+NOF for the Nameless One with a dagger) -> every .HDS of
  those codes (urgent queue) + `lighting::PreloadDepth` (.DEP; depth cache grows to 1024 files / 512 MB). Effects: every effect, area
  animation and .HDM from the first world frame, stopped at 85 % of the cache (`dropped`). Threads run in Windows background mode (low
  disk priority). Probe `PSTF_HiresPreload()` -> cache, vram, used, preloaded MB/frames, hits, wasted, asked/done/failed/dropped, full,
  fx_s, area, fx, kinds. Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\hires_preload.lua -Env @{PSTF_TEST_TICK='1';
  PSTF_TBC_AUTOPARTY='1'} -Until 'hires_preload: ok|TEST FAIL' -Close -Timeout 500` (no HD frame loaded on the game thread in a fight +
  Magic Missile; both preloads off fails it). Engine resources: `GameRes` reads one BIF entry at a time (BIF entry tables cached): reading
  gui.bif/Spells.bif whole held the first fight up for a second.
- HD memory on smaller PCs (`[hires] cache_mb` 0 = Auto, rule `ChooseCacheMb` in preload_logic.h, probe `core/sysmem.*`: free RAM,
  process commit, DXGI adapter matched to GL_RENDERER with its budget, integrated = < 1 GB own memory): measured with every HD pack,
  the game's RAM is ~2.7 GB + 1.1 x the cache (NVIDIA's GL keeps a copy per texture), and a 6 GB cache under a 7 GB commit limit
  closed the game in the effects preload (exit 0xC0000409, no dump, no CRASH block; Nexus 2026-12-18, 16 GB laptop with integrated
  graphics). `tools\launch.ps1 -MemLimitMB N` (`tools\memcap.ps1`, a Job Object commit limit) + env `PSTF_MEM_FAKE='free=9500,
  total=16000,gpu=0,shared=1'` (what the auto size sees) = that PC: `tools\launch.ps1 -Save 000000126 -MemLimitMB 7000 -Lua
  tests\ingame\hires_memory.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'; PSTF_MEM_FAKE='free=9500,total=16000,gpu=0,shared=1'}
  -Until 'hires_memory: ok|TEST FAIL' -Close` (`hires.cache_mb=6100` crashes it: the toggle check; 6144 is the old default the upgrade
  turns into 0). `PSTF_HiresPreload()` adds auto, shared, ram_free, private, peak, why; log `hires: frame cache N MB (auto, set by ..)`.
- HD area animations (`[hires] animations`, files `assets\hires\anims`): drawn through the effect hook, one tint per picture (shader
  `u_flat`). Art: `farm.py --kinds anims`, `tools/hires/area_anims.py list|build|motion|sheet OUT.png BAM`. Test: `tools\launch.ps1 -Save
  000700019 -Lua tests\ingame\hires_anims.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until 'hires_anims: ok|TEST FAIL' -Close`
  (shots `logs\anim_<AREA>_{hd,sd}.bmp`; more saves in its header). Recipe and engine facts: HIRES_PLAN phase 4.
- HD spell effects (`[hires] effects`): `<game>\pst_forever\assets\hires\effects\<BAM>.HDS`, same
  file format and module as the sprites. Art: `farm.py --kinds effects`, then `D:\hires\venv\Scripts\python.exe -I tools/hires/effects.py
  build|motion|status [--spell magic_missile,..] [--only REGEX]`, `sheet OUT.png BAM [--frames ..]`, `list` (writes `effect_bams.txt`: run it after a mod added effects). Test: `tools\with_ini.ps1 -Set
  'hires.effects=1' -Run { tools\launch.ps1 -Save 000000990 -Lua tests\ingame\hires_effects.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'}
  -Until 'hires_effects: ok|TEST FAIL' -Close -Timeout 400 }`, then `python -I tools/hires/effect_shots.py OUT.png [--only RES] [--when day]
  [--ticks ..] [--box L,T,R,B]` (old | new). Probe `PSTF_HiresEffects([on[, n[, flat[, texfix]]]])` (n = log colour/alpha/HD entry/rect of the next n engine effect draws;
  flat = shader debug 2 no wall test, 3 no gain, 4 the engine's picture; texfix 0 = the old re-draw; result adds `texfix= logged= empty=`).
  Engine fact: a batch flush leaves the draw state's texture field (14601ADC0 bits 21-29) at the flushed surface, so a re-draw after our
  pre-flush must put the caller's field back (`gl_world PutTexField`), or a torch next to a highlighted container samples the highlight.
  Test: `tools\launch.ps1 -Save 000700012 -Lua tests\ingame\hires_hover.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_NOFIGHT='1'} -Until
  'hires_hover: ok|TEST FAIL' -Close` (mouse on the 2nd Shelf in AR0202; texfix 0 must give empty draws: the toggle check).
  Recipe, engine facts, what is open: HIRES_PLAN phase 5.
- Spell glow against the original on the same paused frame: `tools\launch.ps1 -Save 000000990 -Lua tests\ingame\fx_glow.lua -Env @{PSTF_DLG_TEST='1';
  PSTF_TBC_NOFIGHT='1'} -Until 'fx_glow: ok|TEST FAIL' -Close` (prefix keys in its header: spells, looks = `PSTF_LightSet` values, other saves), then
  `python -I tools/hires/glow_check.py [--sheet OUT.png]` (burnt-out px per look, exit 1 = the mod's picture is blown out). User's rule: effects stay
  close to the original, soft edges, no white blobs. `PSTF_LightSet('fx_edge', 0)` = the old hard rim round halos (A/B).
- HD portraits (`[hires] portraits`, files in `<game>\pst_forever\assets\hires\portraits`, an engine override folder): paperdolls `IVP*.MOS`,
  sheet portraits `STP*.MOS`, bottom bar faces `WMP*.BAM` as bigger MOS/BAM V2 with the same names; the engine stretches them, no draw
  hook. Faces also carry ten extra cycles with in-between frames (FILM, 4 steps per engine frame), shown by `[smooth] portraits`
  (`engine/portraits.*`, rules `smooth/portrait_anim.h`; HD files only). Art: `D:\hires\venv\Scripts\python.exe -I
  tools/hires/portraits.py run --server URL,URL,..` then `tween`, `build`; `sheet OUT.png [--only REGEX]` = old | new. Download: `pack_release.py --only portraits`. Test:
  `tools\launch.ps1 -Save 000000990 -Lua tests\ingame\hires_portraits.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1';
  PSTF_SHOT_DIR='<dir>'; PSTF_SHOT_EVERY_MS='700'} -Until 'hires_portraits: ok|TEST FAIL' -Close`; `python -m pytest
  tests/tools/test_hires_portraits.py -q`. Probe `PSTF_FaceTween([on])` -> installed, on, draws, smooth, between, steps, ms per step.
- ComfyUI for the upscalers: every script that makes a `upscale.Comfy` asks for its server while it runs (`KeepAlive` writes
  `comfy.want` into that PC's folder: `D:\hires` here, `\\HOST\helper` on the helpers 192.168.1.17 / .168), and `tools/hires/comfy_host.ps1`
  on that PC starts ComfyUI, restarts it when it crashes or hangs (180 s) and stops its own after 20 idle minutes. Here the scripts
  start the watcher themselves; a helper needs `\\HOST\helper\install_comfy_host.cmd` double-clicked on it once (Startup folder).
  Flags per PC: `comfy.args`; logs `comfy_host.log`, `comfyui*.log` (`.prev` = the run before). After a change to `comfy_host.ps1`
  copy it to both helper folders and restart the watcher there.
- HD areas, continued:
  All 123 areas are built (2026-12-02). More GPUs: one more `batch.py --server http://HOST:8188 [--largest-first] [--piece 640]` per
  machine (640 = 8 GB card; whole areas are claimed with `work\AREA\claim.txt`; a lost server is waited for). Stitch lines:
  `tools/hires/seam_check.py [--only ..] --crops DIR` (flags are mostly real edges in the art: compare with the x1). Download:
  `pack_release.py --only areas`. Doors: `tests\ingame\hires_door.lua`
  (save 000700064, same env, shots `logs\hires_door_{1,2,3}.bmp`); `hires_area.lua` runs with any save (shot `logs\hires_area.bmp`).
- Main menu title (`[menu] title`, `src/modules/menu/`): `python -I tools/make_menu_title.py [--preview OUT.png]` -> `data/menu/STARTBG.MOS` +
  `MOS9500.PVRZ` (only the changed rectangle; the rest points at the game's own pages), deployed to `assets\menu`, an engine override folder.
  Letters: `graphics/forever_title.png`. Tests: `python -m pytest tests/tools/test_menu_title.py -q`, look: `tests\ingame\menu_title.lua`
  (run line in its header; `Infinity_PushMenu('BACKGROUND_START')` shows the menu picture over the world).
- Object numbers (`src/engine/object_ids.*`, pure `object_ids_logic.h`, always on, no ini key: a crash fix; unit `test_object_ids.cpp`): engine fact: an object's id is
  place << 16 | a signed 16 bit counter that never wraps, so after 32767 objects in one session every lookup failed (crash Torment.exe+1A172B, `SortLists`), and the
  array's free places were lost but the last. The one hook on `CGameObjectArray::Add`; others listen with `SetObjectAddedListener`. Log `engine: all 32767 object numbers
  used ..` with who made them (RVAs). Probe `PSTF_ObjectIds([on[, number[, top]]])` -> counter, top, made, rounds, reused, makers. Tests (run lines in their headers):
  `tests\ingame\object_ids.lua` (prefixes for the crash itself), `object_ids_look.lua` (who makes how many).
- Portal sparks (`[smooth] screen_effects`): `CGameTrigger::Render` counts draws, so it is held between ticks. `PSTF_ScreenFx` 10th/11th value = portal draws, held. Test
  `tests\ingame\portal_sparks.lua` (run line in its header).
- A wound's damage makes no hit sound (`EffectSpec::quiet`, `engine::InstallQuietDamage` on `ApplyEffect`'s one call; the creature's own cry of pain stays). Probes
  `PSTF_BleedSound([on[, id]])` -> on, left out (0 = the A/B, id = wound it now), `PSTF_SoundStarts()` -> "RES:times;.." of every sound started. Test
  `tests\ingame\bleed_sound.lua` (run line in its header).
- Creatures the engine does not draw (sprite +0x3910, action `SetRenderable`; big spells hide the whole street): every overlay of
  ours asks `engine::HiddenSprite(info, "feature")` first (log `sprites: X is not drawn by the engine ...`), a new one must too.
  Test: `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\renderable.lua -Env @{PSTF_TEST_TICK='1'} -Until 'renderable: ok|TEST FAIL'
  -Close`. Probe `PSTF_Renderable(id[, quiet])` -> shown, skips so far, cinematic camera. `cinematic.lua` ends with Celestial Host.
- Saves: `PSTF_SaveTest(id, bits[, bonus])` (harmless effect with a save: 1 spell, 2 breath, 4 death, 8 wands, 16 polymorph),
  `PSTF_SaveRolls(id)` (the nine roll bytes); log `tbc: X: save vs Death: roll 14 (arg 3) +0 = 14, saved`.
- Hover chance to hit (`[tbc] hover_engine_hits`): `engine::HitNeeds` runs `CGameSprite::Hit` dry with a forced d20 (nothing
  applied); every real swing is checked against it, combat.log `HITCHK` = they disagree. Test: `tools\launch.ps1 -Save 000000126
  -Lua tests\ingame\tbc_hit.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_hit: ok|TEST FAIL' -Close -Timeout 400`
  (`hover_engine_hits=0` fails it: the toggle check). Probe `PSTF_HitNeeds(attacker, target)` -> natural roll needed, %,
  THAC0 - AC %, swings checked, wrong.
- Map screen (`CScreenWorld::ZoomToMap`: the map IS the area drawn zoomed out; its view rect is in area px, e.g. AR0208
  -1736,-683 8964x5043). Sound listener guard (`[sound] listen_guard`, rules `src/modules/sound/listen_logic.h`, hook
  `engine/sound.cpp` on `CGameArea::SetListenPosition`): the engine scans the visibility map with no bound and read past it on
  the map (Nexus crash 2026-12-10, Torment.exe+1A05DF). HD page read-ahead (`[hires] preload_pages`, `modules/hires/page_preload.*`):
  an area's `A<area>NN.PVRZ` read on a thread when it shows. Engine fact: `dimmServiceFromFile` opens loose files with
  `CFile::Open(path, 0x8000)` = share mode 0 (exclusive): any handle of ours on a file the engine may load makes its load fail
  (crash in the tile draw); `engine::InstallFileTurns` hooks it to hold `EngineFileMutex()`, which our reader holds per file.
  The reader also inflates each page and holds it (at most 256 MB) until `CResPVR::Demand` asks: its `CUtil::Uncompress` call
  (win 14047DB7F) is redirected (`engine::InstallPageInflate`) and copies a held page matched by its own zlib bytes
  (`PageKey`: length, start, middle, Adler-32); engine inflates show in hitch lines as `(engine PVRZ page inflate)` (the
  engine's own work: not counted as ours) and each one logs `hires: pages: the engine inflates NAME itself (why)`. Inflating
  runs on 2-4 worker threads with the game's own zlib (`engine::EngineUncompress`, pure: 6-7 ms a page, our ZlibInflate 13-17);
  waiting for a page mid-inflate was slower than the engine's own inflate, so it never waits. Engine fact:
  CResPVR keeps 128 textures (LRU, `qword_1407C2850`), a page out of it is inflated and uploaded again. The reader leaves
  background mode while it holds the file mutex (the engine waited 264 ms on it). A new area drops the old one's held pages. Stutter around a travel
  (hitch lines in the log, held pages before/after): `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\area_travel_perf.lua -Env
  @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'area_travel_perf: ok|TEST FAIL' -Close` (Hive -> AR0402). The reader starts when the engine loads the area's TIS
  (`engine::AddFileLoadListener`, up to 4, in the dimmServiceFromFile hook; 100-300 ms before the first frame on a save load,
  20-80 ms on travel); lighting reads its area maps on a thread from the same signal (log `lighting: AREA: maps read ahead`).
  Env `PSTF_FILE_LOG=1` logs every file the engine loads (`file: the engine loads NAME type 0xT`; loose and BIF).
  Warm list: the game's own PVRZ pages (UI art of the start screen, world bar, menu screens, fight HUD, map; not area pages)
  the engine loaded are written to `pst_forever\cache\pvrz_warm.txt` (every 5 s when new, newest session first, 400 at most;
  pure `MergeWarmList`), else the shipped `data/pvrz_warm.txt` (deploy/package -> `pst_forever\assets`); at the start they are
  read (GameRes: override, BIFs, then our override folders) and inflated ahead, 128 MB at most, kept across areas. Statusfx
  uploads its 26 MB flipbook atlas in 256-row slices over 13 frames (log `statusfx: flipbooks uploaded over N frames`).
  Survey of first opens (inventory, record, spells, journal, options window, first spell): `tools\launch.ps1 -Save 000000126 -Lua
  tests\ingame\hitch_survey.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'hitch_survey: ok|TEST FAIL' -Close
  -Timeout 300`. PSTF_Perf flags a hitch only from the 8th frame after a reset: reset, then act later. Engine fact: right after
  the area's first frame the next GL call waits ~50 ms for the driver with HD art on (34 ms without): left. Benchmark of an area's
  first seconds (load, first walk, first map open, back): `tools\launch.ps1 -Save 000000126|000700027|000700012 -Lua
  tests\ingame\load_bench.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'load_bench: ok|TEST FAIL' -Close`. An HD frame
  the engine waits for logs `hires: RES frame N read on the game thread (ms): ..., preload asked for it|never asked for it`; a
  preload piece over 10 ms logs `hires: preload upload of RES piece N ... took`. The area preload asks for the party's kinds first.
  Test: `tools\launch.ps1 -Save 000700027 -Lua tests\ingame\map_listen.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until
  'map_listen: ok|TEST FAIL' -Close` (`sound.listen_guard=0` / `hires.preload_pages=0` fail it: the toggle checks). Probes
  `PSTF_ListenGuard([on[, unexplored]])` (calls, guarded, cells past the end, view, rect, map size; unexplored = every cell reads
  unexplored), `PSTF_HiresPages()` (area, pages read, MB, ms, engine file loads, loads that waited for the reader, longest wait,
  decoded ahead, not, served, engine's own inflates, MB held, longest engine inflate ms).
  Crash when the engine asked for an area's last page with others still queued (2026-12-22, Torment.exe+5F098E on our inflating threads,
  `MoveLaterPagesUp`): `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\page_miss.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1';
  PSTF_PAGE_SLOW_MS='1000'} -Until 'page_miss: ok|TEST FAIL' -Close` (env `PSTF_PAGE_SLOW_MS` = each inflating thread waits that long per page, a
  slow PC; `PSTF_HiresPages` 18th value = how often that case came up, the test fails at 0).
  A tick handler may add another (`AddTickHandler` mid-tick): `FrameTick` loops by index.
  The crash itself, as a player gets it: `tools\itest.ps1 -Save 000700026 -Lua tests\ingame\map_crash.lua -Env @{PSTF_DLG_TEST='1';
  PSTF_TBC_NOFIGHT='1'} -Until 'map_crash: ok|TEST FAIL' -Timeout 240` (Hive -> TravelTrigger1 -> fresh AR0208 -> map; prefix
  `pstfGuardOff = true` = the crash at Torment.exe+1A05DF, every time). Probe `PSTF_VisGuardPage(1|0)`: the visible area's
  visibility map moved to the end of a page before a no-access page (page heap for one buffer; put it back before travel).
  AR0200's `to0208` region has no click point; `TravelTrigger1` on the same door travels.
- In-game options window (`[menu] ingame_options`, `src/modules/options/`): a "Planescape: Torment Forever" button on ESC_MENU (the Android
  Import spot) and a row in START_OPTIONS' `OptionsButtons` open PSTF_OPTIONS, a full-screen menu laid out by the pure
  `options_view.*` (View::Build: layout for any UI size, mouse, what to draw; pages/cards from the catalog via `BuildPages`;
  `test_options_panel.cpp` fits every page at UI 1024x768..2560x1440 and clicks gems/sliders/reset). Art = the game's own UI
  cut by `python -I tools/make_options_ui.py [--preview OUT.png]` (OPTPOP4 stone box, NORMBUTT, CHECKBUT, SLDRSTAR, CGSCRL1,
  sliderbg; `tools/ui_art.py mos|bam NAME OUT.png` reads MOS V2 / BAM V1+V2 / PVRZ; the title icon = `src/config_tool/app.ico`;
  header/footer plaque and preview/description bezel cut from Beamdog's modder UI renders, `PlanescapeTormentUI.zip` 05.png,
  unzipped into `build\ref\beamdog_ui\` (git-ignored, 500 MB). The bezel is hollow (stone under it). UI art
  keeps its alpha: `media::LoadImageFile(.., keep_alpha)` (previews are made opaque; the atlas once was: black boxes round every
  piece); the atlas is refused with no see-through texel, log `options: art loaded (N see-through texels)`; see-through texels
  carry their neighbours' colour (`bleed`) so filtered edges have no dark fringe)
  -> `data/ui/options_ui.png` (deployed to `assets\ui`) + `ui_atlas.h`; drawn as 9-slices by `engine::UiDrawSprite`
  (`engine/ui_draw.*`, our GL from the chrome item's `frame lua`, like the 3D die; edges/middle mirror-tiled). Text = engine
  labels in slot groups (`SlotCount`) placed from `PSTF_OptFrame` records; mouse buttons + wheel from an SDL event watch
  (`engine::WatchMouse`, SDL_AddEventWatch in the manifest), position `engine::MouseUi`. Previews = `config_media` (mp4 on a
  Media Foundation thread, jpg via WIC: `core/media_reader.*`). Engine facts: Infinity_SetArea on a `list` moves its frame
  but not its rows (move a menu with Infinity_SetOffset instead); mosaics and BAMs scale to the item area (UI art is HD).
  Each change is saved at once (`SaveConfigValue`); a key registered with `RegisterLive` (only when its hook/menu is in place)
  applies at once, the rest show `*`. Test (real injected clicks, a slider drag, Escape): `tools\launch.ps1 -Save 000000126 -Lua
  tests\ingame\options_panel.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'options_panel: ok|TEST FAIL' -Close`
  (`menu.ingame_options=0` fails it); other sizes: wrap it in `tools\with_option.ps1 -Set 'Window/Full Screen=0','Window/w=1024',
  'Window/h=768'` (or `Graphics/Scale UI=0`). Probes `PSTF_OptWin()` -> open page selected shapes texts frames uploads
  preview_ready art ui_draw_stats, `PSTF_OptHit(id)` (`nav:<page>`, `card:<ini id>`, `tog:<ini id>`, `sld:N`, `done`),
  `PSTF_OptState()`, `PSTF_OptGet/Set/Step`, `PSTF_OptPending()`, `PSTF_OptRows([live])` (id:num:lo:hi:live;...); log `options: ID =
  V, applied now|saved; ...`, `options: art ...`. Restart only (14): `tbc.enabled`,
  `tbc.hud`, `tbc.bg3_layout`, `tbc.maneuvers`, `hires.areas`, `hires.portraits`, `party.enabled`, `mp.*`, `sound.surround`,
  `sound.container_sounds`, `sound.needle_sound`, `sound.footsteps`, `sound.max_voices`, `menu.title`, `menu.ingame_options` (and `party.formation8`/`player_series` when off at the start). Audit (each live key flipped / to its far end
  for 40 ticks in a fight, each restart key saved; all put back): `tools\launch.ps1 -Save 000000126 -Lua tests\ingame\options_audit.lua
  -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'options_audit: ok|TEST FAIL' -Close -Timeout 900`; the other direction
  (all off at the start, every switch on in the running game, each part must work, then off again; ~30 s): `tests\ingame\live_on.lua`,
  run line in its header. A feature's own test also runs that way: `with_ini.ps1 -Set 'KEY=0'` and a first line `PSTF_OptSet('KEY', 1)`.
- Engine functions we only call are `PSTF_FN` in the manifest (another mod's jump in them is logged and called through), patch
  sites `PSTF_SYM` (exact bytes). What we wrote into the exe vs EEex: run `tests\ingame\patches_dump.lua`, then
  `python -I tools/eeex_audit.py compat --patches "<game>/pst_forever/logs/pst_forever.log"`.
- Enemy items page `docs/enemy-items.html`: the chances of `core/foe_items.h` and who gets what by the CRE files' level and class (from
  `cre_full.csv` of the pst-encounters repo); icons from the game's inventory BAMs by `tools/make_item_icons.py`; `test_website.py`
  works every percentage and at-least-one out again from `foe_items.h`, and `website_check.py` checks the links and unused icons.
- HD making-of page `docs/hd.html`: pictures by `D:\hires\venv\Scripts\python.exe -I tools/website_hd.py [--only ..]` from the work files.
- Website (`docs/*.html` + `docs/assets`, GitHub Pages by `.github/workflows/pages.yml`, plain hand-written HTML). One page per feature; `features.html` and
  `deaths.html` only send old links on to them. The header is the same on every page. Media
  `python -P tools/website_media.py [--only cuts,stills,gifs,wipes,clips,icons,areas]`, raw sprite strips `tools/website_sprites.py`, effect
  cards `tools/website_effects.py`, area captures `tools\website_captures.ps1`. Checks (links, unused files, posters, dice odds):
  `python -m pytest tests/tools/test_website.py -q`; look at a page: serve `docs/` on 8123, `python -P tools/website_qa.py --url .. --tag NAME`
  (shots in `build\rec\website`). Look over every new clip for Discord/NVIDIA popups: one showed a friend's name.
- Multiplayer, an alpha test (`[mp]`, off by default, its own options page `mp`; keep it off until the user says otherwise; `docs/MULTIPLAYER_PLAN.md`): two windows on this PC with `tools\mp\mp_lib.ps1` (`New-MpSecond` once,
  then `Start-Mp`, `Join-Mp`, `Start-MpWorld`, `Send-Mp who lua`, `Get-MpValue who expr`, `Save-MpShot`, `Stop-Mp`; it puts ini, Baldur.lua and
  mpsave back). Tests: `tools\mp\test_m1.ps1` (start screen), `tools\mp\test_play.ps1 [-Only M3,M6]` (join, travel, save, inventory, chat),
  `tools\mp\test_start.ps1` (slow start, env `PSTF_START_SLOW_MS`). Env `PSTF_CMD_DIR=DIR`: the game runs `DIR\cmd.lua` as it appears (log
  `dev: cmd N: ok|error`); probe `PSTF_Shot(path)` = a picture with the menus. `PSTF_WorldText()` 6th value = the last world text's words. UI from PassCoop:
  `tools\mp\build_mp_menu.ps1`. Bodies a player can pick: `python -I tools/mp/bodies.py list|codes|users|sheet`. Engine fact: the connection and lobby
  screens need one async update per frame (log `smooth: multiplayer screen: ...`).
  World HUD changes to PassCoop's menu text (`src/modules/mp/mp_hud.h`): the Players button on the options screen's top right, the chat bar's drag tab
  (Baldur.lua 'PST Forever'/'Chat Right|Top'), pausing given to each guest once. Test: `tools\mp\test_play.ps1 -Only M7`; mode switch by a guest: `test_turns.ps1 -Only T5`.
  Shared turns, rolls and effects (`src/modules/net/net_bus.*`, `tbc/tbc_net.inl`, `tbc/turn_sync.h`, `rolls/roll_sync.*`; how it works:
  docs/MULTIPLAYER_PLAN.md "What the PCs tell each other"): a creature is simulated only on its owner's PC. New code that changes or reads a
  creature's effects, orders or rolls asks `net::Mine(id)` first; anything a player sees that starts on one PC needs a message; a rule the host decides
  goes through `net::SetRule/Rule`. Test in two windows (75 s per two or three steps): `tools\mp\test_turns.ps1 [-Only T1..T11]` (steps in its header;
  `-Ini @{'tbc.turn_based'='0'}` fails T2: the toggle check). Probes `PSTF_Net([id])`, `PSTF_TbcNet([quiet])`. Engine fact: a packet's
  sender is its place in the list (0, 1), not the player number (1, 2).
  Spells on the other PCs (`src/engine/far_spells.*`, `src/modules/net/spell_sync.*`; the audit table in docs/MULTIPLAYER_PLAN.md): copies that change
  nothing. Engine fact: sprite +0x5122 (casting time) is written on the owner's PC only and drives the `A010SPIN` wheel: any engine field a copy reads must be
  sent or cleared. Tests (~1 min each): `tools\mp\test_spells.ps1 [-Only "2101,2201"] [-Phases on|off|both]`, `test_spell_turns.ps1 [-Off] [-Garbage N]` (hotbar casts in a
  turn-based fight; -Off = the endless wheel), `test_shared_state.ps1` (colours, conditions, containers). Probes `PSTF_FarSpells([on])`, `PSTF_CastTime(id[, n])`,
  `PSTF_Colors(id)`, `PSTF_FarTrace(1|0)` (engine messages and objects by vtable), `PSTF_Actors([r])` 2nd value = "id,x,y;..", quiet `PSTF_Objects(src, 1)`, `PSTF_Attached(id, 1)`.
  The story with guests (`src/engine/story_travel.*`, pure `src/modules/mp/story_rules.h`; audit table S1..S16 in docs/MULTIPLAYER_PLAN.md):
  `tools\mp\test_story.ps1 [-Only S1,S2] [-Off]` (~70 s a step; M8 = every module on, two fights and two journeys; -Off = the engine's own way, S1,
  S2, S6, S7, S9D fail: the toggle check). Probe `PSTF_StoryFix([on])` -> "on in sent arrived taken given waiting last"; log `mp: story: ...` (also each input mode change: 1016E = cutscene). Facts:
  special exits (`CPlanescape::PlanescapeLeaveAreaName`) swap the destination and write variables on the host's PC only; of several `C:Eval` in one tick
  only the first runs; a talk or exit click does nothing with nobody selected (`Infinity_OnPortraitLClick(i)`, `game:SelectAll()` first in a test);
  "Show More" in a talk = `onDialogButtonClick()`. Two games on one PC and a shared HD file: `tools\mp\test_shared_file.ps1 [-Off] [-Runs N]`.
  Glowing weapons (`src/engine/weapon_glow.*`): op 9 on a weapon lights only the weapon on the owner's PC, but the colour list it sends
  (`CMessageColorUpdate`) painted the whole body on the others (Annah pale blue); we mark the entry. Probe `PSTF_WeaponGlow([on])` -> on, lit; two-window
  A/B `tools\mp\test_weapon_glow.ps1`.
- Character maker (`[mp] character_maker`, `src/modules/chargen/`: rules, creature file and panel are pure headers; races `data/chargen/races.tsv`):
  tests `tests\ingame\chargen.lua` and `chargen_races.lua`: `tools\with_ini.ps1 -Set 'mp.enabled=1','party.enabled=0' -Run { tools\launch.ps1 -Save
  000000126 -Lua tests\ingame\chargen.lua -Env @{PSTF_DLG_TEST='1'; PSTF_TBC_NOFIGHT='1'} -Until 'chargen: ok|TEST FAIL' -Close -Timeout 100 }`
  (`mp.character_maker=0` fails it: the toggle check), save and load `tools\mp\test_chargen_save.ps1`, two windows `tools\mp\test_looks.ps1` (the same look and voice on both PCs after every change) and `tools\mp\test_play.ps1 -Only C1 [-Hero]` (a guest makes one; with -Hero it also customizes it).
  Probes `PSTF_CgCreate(race, class, face, name, 6 bought[, 1 = other players])` -> reason, chat line (Lua `pstfCgMake` also sends it),
  `PSTF_CgState([id])` -> last, id, made, name text, large portrait, file the bar face is drawn from, `PSTF_CgSheet`; log `chargen: ...`. The eight Diablo
  heroes (a set per weapon, leather only, no armour items; they start with nothing unless `[dev] starting_gear=1`, which the tests set; `kHeroes` in `chargen_body.h`; art version-controlled in `data/chargen/heroes`, built from `D:\d2r-classes\bam`, never in a release zip): `tools\mp\test_heroes.ps1 [-Only
  warlock,druid] [-Tests hero,hero_class,hero_play,hero_fight]` = `hero.lua` (seven steps by real clicks, sheet, sets), `hero_class.lua` (thief, mage and priest: items, a memorised cast, Level Up, the mage's chant in a man's or woman's voice;
  classes 1 fighter, 2 thief, 3 mage, 4 priest), `hero_play.lua` (swings, cast), `hero_fight.lua`
  (hit, death, own cries), `hero_customize.lua` (level 3's experience, Customize), a start each. Probes `PSTF_CgItems([id])` -> "slot:ITM;..", set, sets changed, cries, last cry;
  `PSTF_CgVoice(1..9)` plays a sample. Customize (the record screen's Biography button, for our characters only: `AddCustomize` in `chargen_menu.h`
  finds it in the sheet picture's menu by "biograph", else as the button that opens CHARACTER_BIOGRAPHY, and puts a copy of it beside it;
  log `chargen: ... Customize in place of Biography` or `NOT added (why)`): screen `PSTF_CG_CUSTOM`, appearance (a hero the screen offers) and
  voice set only. Opcode 53 for the body, the portraits, sex and voice slots written in the base stats (`engine::SetPortraits`, `SetGender`,
  `SetVoiceRef`; the bar's face is loaded only in the sprite's constructor, so `ReloadFace` looks it up again: else the host kept the old face while a guest, whose game remakes the creature at travel, had the new one; `ReloadVoice`: "selected" lines are kept loaded, "order given" ones fetched each time, so without it he answered in two voices). Multiplayer: host and guests can both make characters and
  customize any made one, the Nameless One stays the host's; only the host's game makes a creature or a change, so a guest asks for it in a
  hidden message (`NetMsg::Chargen`, never the chat: `[PFCQ:..]` = Ask, `[PFCV:..]`; Lua `PSTF_CgSend(line)`) and the host's game makes it and announces it
  (`[PFCG:..]`, `[PFCU:..]`). Refused during a fight (`PSTF_CgFight()`, reason `in_fight`). The looks have no class names on any screen (user's rule);
  each brings its voice (`Hero::voice`). Probes `PSTF_CgOurs(id)` -> ours, hero id, voice; `PSTF_CgCustomize(id, race or "", voice or 0)` and
  `PSTF_CgCustomAsk(..)` -> reason, chat line; `PSTF_CgAsk(as PSTF_CgCreate)` -> reason, chat line; log
  `chargen: X (id N) customized: look .. -> .., voice .. -> ..`. No "None" voice set (only without voice files). A new character starts with the
  experience of level 3 (`kStartLevel`, XPLEVEL.2DA, log `chargen: new characters get the experience of level 3: ...`) and is made AT level 3,
  BG2-style (asked for 2026-12-24): the CRE has level 3, its hit points (full die + average rolls), THAC0 and saves (`FactsOf`, AD&D numbers), a
  fighter's 5 weapon points, a thief's 40 thieving points (THIEFSKL.2DA: 0 at level 1, 20 per level; test `test_chargen_ui.py`; `kThiefAt`, picked on the Skills step's next screen `thief`), a mage's known spells (4 + 2,
  screens `known`) and every caster's memorised ones (2 + 1, a priest's wisdom adds: screens `memorise`, `SlotsOf`), one screen per spell level with icon grids like Icewind Dale's, from `kWizardSpells` /
  `kPriestSpells` (the ones the game has: `PSTF_CgSpells()` -> "RES,level,name,desc,icon;.."). A priest knows every first and second level priest
  spell. No Level Up waits. `PSTF_CgCreate` takes them as args 19..21 (lists with commas; left out = `FillThief`/`FillSpells`); the chat line
  carries them in an eighth field. Abilities are rolled as in BG2 / IWD (`RollAbilities`: at least 75 in all, a class's main one at least 9; Reroll,
  Store, Recall; a fighter with exactly 18 strength has 18/xx, CRE 0x239): probe `PSTF_CgRoll(class)` -> six scores, xx; `PSTF_CgCreate` arg 22 = xx.
  Spell screens: `tests\ingame\chargen_spells.lua` (run as chargen.lua). Class descriptions are only the game's own lines (user's rule: no texts of ours
  where the game has one). Alignment order: good, neutral, evil, and lawful, neutral, chaotic in each (`kAlignmentKeys`). The Appearance step is the Customize screen (`pstfCu.creating`: look and voice on one screen). Engine facts: animation F2xx is read from `F2xx.INI`, a missing one (or its BAMs) crashes the game; PST's cry of
  pain is that INI's `hitsound`, the voice set's slots 18/19 are never asked for; worn armour is slot 8 in the running game, 1 in a CRE file; a creature file
  is read once per session; `CreateCreature` sends other players only the file's name; an `-Until` with a bare `CRASH` matches "crashlog".
  Their size and shading against the game's own people: `python -I tools/sprite_sizes.py list|shade|sheet OUT.png [DIR]|heads OUT.png [--heroes FOLDER]`,
  test `tests/tools/test_sprite_sizes.py`; size = `K` in `D:\d2r-classes\tools\sprite.py` (render), shading = `grade`/`sharp` in `pack.py` (pack only). How it is all made, new weapon types, armour, heroes: `docs/HERO_ART.md`; a script changed in `D:\d2r-classes\tools` is copied to `tools/d2r` and committed.
  Their portraits: `D:\d2r-classes\tools\closeup.py` (Blender; poses the rig per state: a well, b poisoned, c hurt, d held, e stone, f asleep; one picture:
  `-- CLASS b08,d`; needs `rigs.py` once) then `faces.py CLASS` (tone, backgrounds, files; env `FACES_OUT`), all of it in `dolls.sh`. The fire behind all
  eight = `graphics/hero_fire.png`, `hero_fire_loop.png` in the long idle (`tools/make_hero_fire.py`). The dead faces (cycle 9) are cut from the user's
  `graphics/hero_death.png`. Test `tests/tools/test_hero_portraits.py`.
  A script that starts the game twice needs a new powershell for each start (the first game stays listed as running).
- Character maker screens (`src/modules/chargen/chargen_screens.h`, laid out as Icewind Dale's character generation; art `python -P tools/make_chargen_ui.py
  [--preview DIR]` -> `data/chargen/ui`, size check `tests/tools/test_chargen_ui.py`): descriptions are the game's own dialog.tlk lines by number (`pstfCgRefs`):
  Torment's where it has one (abilities, alignments: shown without their first paragraph, the alignment's name again, `pstfCgAboutAlign`), else Icewind Dale's; where the game's line tells Icewind Dale's rules or Torment's hero, our own text in every language takes its place (the user's call, 2026-12-24: `cg.intro`, `cg.about_alignment`, `cg.about_con` and `cg.about_<class>`; the weapon skills show the game's own line, 68886, unchanged, each class with a CLASS FEATURES list of Torment's own class rules, nothing of this mod's level 3 start). Opened from the options screen (the main menu has no button since 2026-12-24, the user's call; `pstfCgOpen(true)`, which the
  tests still use, makes a character that waits, `PSTF_CgWait`, log `chargen: made at the main menu ..`, and joins 2 s after a game runs without dialogue or cutscene). Tests `tests\ingame\chargen_screens.lua` (real clicks, then Continue) and
  `chargen_newgame.lua` (New Life, Morte's dialogue), run lines in their headers. Env `PSTF_START_LUA=FILE` runs a Lua file at the start screen instead of
  the autoload pressing Continue. Engine fact: at the main menu text tokens (`<PRO_HESHE>`) are empty: `Infinity_SetToken`.
- Combat log: `<game>\pst_forever\logs\combat.log` (wall clock, world tick, round, ticks into the turn, event):
  read it first after a fight. The game before it: `combat_prev.log`.
- Every walk in a turn-based fight is judged (pure `src/modules/tbc/walk_log.h`, unit `test_order_watch.cpp`): combat.log `WAY` = smooth, `STUTTER` = stood
  3 ticks or more on the way (with the reason), many short stops, turned round, or left its way by over 3 ft; a party member's also goes to
  `odd_orders.log`. Probe `PSTF_WalkLog([reset])` -> walks, not smooth, stops, longest stop in ticks, turned round, left the way, last text. The line and the
  walk share one planner (`PreviewWay`, `SmartLegs`); where the engine's path leaves the line shown by over 1 ft, `FollowShown` puts the line into it
  (`LayWay`, `engine::LayPath`: a new list in place of the engine's, so no stop at the corners). Multiplayer walks it leg by leg (the other PCs were sent the
  engine's path). Engine facts: a path's index points at the entry AFTER the one being walked to (`PathPoints` starts with that one); the same cell
  twice in a row ends the walk. `PSTF_SmartPath` 5th/6th value = ways laid, ways walked leg by leg. Test: `tests\ingame\tbc_walks.lua` (run line in its header;
  prefix `pstfWalksOff = true` = the engine's own way, must fail).
- "He walked a strange way / attacked somebody else" reports: read `logs\odd_orders.log` first (kept over game starts; one block per odd order:
  date, area, the last 100 combat.log lines, the line shown, where everybody stood with script names). Each left click of the player's on his turn
  (turn-based fights only; pure `src/modules/tbc/order_watch.h`, `OnMouseButton`/`WatchOrder` in tbc_module.cpp) is kept with the movement line shown for
  it: combat.log `CLICK` (whom, line in feet and points), `WALKED` (feet, most feet off the line, the way), `ODD` (another target, another
  order, nothing happened, the engine's path leaves the line, walked away from it, walked farther, never attacked; 3 ft off = odd). Hotbar keys and
  party AI are not watched. Probe `PSTF_OrderWatch()` -> clicks, odd, last odd text, watching. Unit `test_order_watch.cpp`; in game
  `tests\ingame\order_watch.lua` (run line in its header). `engine::WatchMouse` takes up to four listeners.
