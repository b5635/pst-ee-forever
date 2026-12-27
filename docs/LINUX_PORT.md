# The native Linux version

`libpst_forever.so` puts pst_forever into the native Linux version of Planescape: Torment: Enhanced Edition (GOG 3.2.2,
`Torment`, SHA-256 `e615763e…5846e`). It is built from the same sources as the Windows DLL and has the same modules. Any
other `Torment` runs without the mod.

Different from Windows:

- The preview clips in the options windows are Motion JPEG (`.mjpg`), because there is no video decoder to count on.
- The release is `pst_forever-linux-vX.Y.Z.7z` (`tools/linux/package.sh`), and the updater looks for it instead of the zip. GNU tar
  can't read 7z, so the options window unpacks it with its own decoder (`src/config_tool/linux/unpack_7z.cpp`, the LZMA SDK in
  `third_party/lzma`) and sets the Unix permissions 7-Zip stored (the start script and the options window stay executable).
  A `.tar.gz` given to `--install-zip` still goes to tar. Up to v0.6.2 the release was a `.tar.gz`, and those versions' updaters
  look for that name.

- Surround sound (`[sound] surround`) uses the system's OpenAL Soft, which the game links anyway, so the package brings no
  `soft_oal.dll`. The mod only picks the speaker setup and turns the listener to the map.
  Closing the sound device before the game exits is only done on Windows; Linux runs the libraries' clean-up with their threads alive.
  Distance, walls and echo (`screen_distance`, `wall_muffle`, `room_echo`) work the same; `CSound::Play(x,y,z)` has
  `CSoundImp::Play` inlined, so both are hooked.

The voices come from the PST Revoiced mod, as on Windows. The library plays them when the game's `dialog.tlk` has a sound
for an examine text.

## Build, install, start

```bash
sudo apt install g++ cmake libcairo2-dev libpango1.0-dev libx11-dev    # the last three: the options window
cmake -S . -B build-linux && cmake --build build-linux -j
python3 -I tools/linux/make_clips.py           # preview clips for the options windows, needs ffmpeg
tools/linux/deploy.sh "/path/to/game"          # the folder with Torment; --remove GAME_DIR takes it out again
"/path/to/game/pst_forever.sh"                 # ./Torment is still the game without the mod
"/path/to/game/pst_forever_config"             # the options window
```

The ini and the logs are in `pst_forever/` next to `Torment`. Lighting and HD art are the same downloads as for Windows and
go into the same folders.

`tools/linux/package.sh vX.Y.Z` makes the release file. The release workflow does that for every tag.

## How it fits together

| Part | Windows | Linux |
|---|---|---|
| Getting in | `version.dll` | `LD_PRELOAD`, set by `pst_forever.sh`; our `__libc_start_main` runs before the game's `main` (`src/linux/entry.cpp`) |
| System calls | `src/platform/platform_win.cpp` | `src/platform/platform_linux.cpp` (one header, `platform.h`; paths and folders in `files.h`) |
| Addresses | `src/engine/symbols.h` | `src/engine/symbols_linux.h`, generated; `symbols.h` includes it when `PSTF_LINUX_GAME` is set |
| Big party patches | `src/engine/party_sites.h` | `src/engine/party_sites_linux.h`, from `tools/party_sites_linux.py` |
| Crash log | `src/core/crashlog.cpp` | `src/linux/crashlog_linux.cpp` |
| What gets installed | `src/core/modules.cpp` | the same file |
| Options window | GDI+ and Win32 | the same `ui.cpp` on small stand-ins drawn with cairo and X11 (`src/config_tool/linux`) |

`PSTF_GAME_SRC` in `CMakeLists.txt` lists the sources both libraries are built from. The engine functions take their arguments
the way g++ passes them, so `__fastcall` and `__cdecl` are empty on Linux (`src/platform/abi.h`).

`PSTF_LINUX_GAME` is a macro of its own because the unit tests that run on Linux check the Windows table.

## The address table

The Linux binary has its symbol names, so `tools/linux_symbols.tsv` names functions and the script finds the addresses:

```bash
python -I tools/linux_symbols.py            # writes src/engine/symbols_linux.h
python -I tools/linux_symbols.py --check    # exit 1 if a row does not hold or the header is behind
```

It looks for the binary in the Windows game's `linux` folder, in `/opt/pstee-linux` and in `PSTF_LINUX_TORMENT`. Each row
can say what its bytes must do (call this function, read that variable, use this offset). The library compares the bytes
again in memory before it writes a hook. If one is different, that module stays off.

## A new hook or offset

Add it to `symbols.h` as always and give it a row in `linux_symbols.tsv`. Find the place with `python -P tools/re.py code NAME`
and `asm NAME --lin`. These differ between the two games:

- GCC inlines a function in one place and calls it in another, and writes one call of the source two or three times. The
  outline of a container is one call on Windows and three here. Each needs a row; `test_linux_symbols.py` finds the ones that are missing.
- A struct over 8 bytes passed by value is a pointer on Windows and lies in registers or on the stack on Linux. A `CString`
  passed by value is freed by the function on Windows and by its caller on Linux.
- Vtables have one more slot at the start, so slots after the destructor are 8 bytes further on.
- `DrawFlush` with nothing queued takes its "last state" from memory in front of the queue. The next plain fill is then drawn with
  a wrong shader (white squares). Windows checks for that itself; we ask `EngineFlushBatch` (`gl_world.cpp`), which looks first.
- Mesa reads the front buffer back black (`plat::kGlShownBuffer`).

Two faults of the Linux game itself crashed multiplayer and `src/engine/engine_fixes.cpp` repairs them, with `[mp]` off too (the first
one also crashed a single player's game after Bandages used on the inventory screen, `tests/ingame/tbc_inventory.lua`):
`CMessageColorReset::Run` was compiled into a loop with no end (the joining player crashed), and
`CBaldurMessage::OnUpdateCharacterSlotReply` copies 4 bytes into 2 (the host's game closed when the party changed area).

## Tests

- `build-linux/pstf_tests`: the unit tests. `build-linux/pstf_linux_tests` (`tests/linux`): the real modules in a fake game,
  which is a block of memory with the table's bytes in it. Neither needs game files.
- `tests/tools/test_linux_*.py`: the address table against the real binary, the start script, `LD_PRELOAD` in other programs, the
  options window under Xvfb, and the same files in the package as on Windows. `tools/linux/pytest_wsl.sh BUILD_DIR` runs them in WSL.
- `python3 tests/linux/ingame.py GAME_DIR HOME_DIR [--jobs 2] [--only REGEX]`: the in-game tests (`tests/ingame/*.lua`) in the
  Linux game, a few side by side. Each game has its own folder, so your saves and settings stay as they are. `--slow K` gives
  every test K times its time.
- `$env:PSTF_MP_LINUX = '1'` before a `tools\mp\test_*.ps1`: the multiplayer tests with two Linux games in WSL.
  `'soft'` draws them on the CPU, with lighting and HD art off.
- `tests/linux/game_voice.sh GAME_DIR HOME_DIR [0]`: real clicks in the real game. `0` turns `[voice] cut` off and must fail.
- `tools/linux/launch.sh GAME_DIR --home DIR --save PREFIX [--lua FILE] [--until REGEX] [--close]`: `launch.ps1` for Linux.

The first two run in the `linux` job of `.github/workflows/ci.yml`. The runner has no game, so what needs one is skipped there.

Tested in Ubuntu 24.04 under WSL so far. No other distribution or a PC running Linux has been tried. The multiplayer tests
have all passed there with two games. `tbc_rules` and `tbc_spots` fail and nobody has looked into why yet. Some tests have not
been run on Linux: saving and loading a big party after its last change, HD preloading, the smooth camera and the character maker on its own.
Under WSL with an NVIDIA card the game often ends with a segmentation fault in `libnvwgf2umx.so` (the driver) when you quit.
It does that without the library too (3 of 3 times, 2 of 3 with it), so a `CRASH` block with that name at the end of the log is not ours.
