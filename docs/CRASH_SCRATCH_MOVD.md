# Crash report: `pst_forever.dll+0x95343`, write to address 0

Two user reports (2026-12-07), both `C0000005` write access violations at the same instruction.
Confirmed findings are marked **CONFIRMED**, inferences **HYPOTHESIS**, and what we ruled out.
Fix: commit `55bbd9f` on `main`.

## 1. Both reports are the same crash in the same binary — CONFIRMED

Both log `pst_forever Dec  5 2026 01:56:01`, the build stamp of the shipped DLL (2 060 288 bytes,
SHA-256 `18E2C66F…`, deployed 2026-12-05 01:57), and both report the same module offset:

| report | last lines before the crash | fault |
|---|---|---|
| user 1 | `hires: sprite AR0202F1: 21 frames, x4` / `motion …` / `step … cycle 0 frame 8` | `pst_forever.dll+0x95343`, write, address `0` |
| user 2 | `dev: autoload: Continue pressed (frame 30)` / `hires: drawing an x4 tileset (TIS header tile dimension 256), first tile at page texel 1060,1060` / `hires: sprite DSTDNODB: 60 frames, x4` | same offset, same exception, ~224 ms after Continue |
| this machine | (no user input: `hires_sprites.lua` on save 000000126) | same offset, dump `dump.3.2.2.0.0012.dmp` |

`cdb` on the dump: `rax = 0`, `rbx = 1404B51E0`, faulting bytes
`66 0F 7E 34 25 00 00 00 00` = `movd DWORD PTR [0], xmm6`. A third creature (`CSTDMRTB`) and our own
run crash the same way, so the faulting path is shared, not asset-specific.

## 2. The faulting instruction and where our code reaches it — CONFIRMED

The shipped DLL has no matching `.map` (CI builds with VS 2022, whose layout differs from our VS 2019
`build/Release`), so `tools/crash.py` misnames our frames there. `tools/dll_off.py --dll <deployed DLL>`
names it instead by matching instruction sequences against a local VS 2022 build
(`build/vs2022/Release/pst_forever.{dll,map}`): the function starts at RVA `0x946C0` (our detour stub's
`ret` at `0x946BD`), and the crash RVA is inside **`engine::RenderTextureDetour`** (`src/engine/gl_world.cpp`).

Disassembly of the deployed crash block, in order:

```
call r10                      ; engine RenderTexture (the cell draw)
cmp byte ptr [rsp+0x40],0     ; `replace`: an HD file took this cell
mov rsi,rax
movabs rbx,0x1404B51E0        ; engine batch flush
call rbx                      ; DrawFlush: uploads the batch and RESETS the scratch region
je ...
movd DWORD PTR [0], xmm6      ; 0x95343  <-- the fault
movd DWORD PTR [0], xmm6      ; 0x95360
movd DWORD PTR [0], xmm6      ; 0x9537A
movd DWORD PTR [0], xmm6      ; 0x95383
lea rdx,[rbp+0x50]; lea rcx,[rbp]; xor r8d,r8d
call [rip+...]                ; g_rep_end: "turn this feature off" pattern follows
```

That is exactly `WriteScratch(rep_after)` in the `if (replace)` block right after `EngineFlushBatch()`:
putting the scratch-surface region back after the flush, so a re-drawn cell decodes into the same
two surfaces instead of another object's (the engine fact in CLAUDE.md, symbol `kRvaScratchLea`).
The four stores are the four slots of that region: base+8, base+12, base+56, base+60.

## 3. Why the address became 0 — CONFIRMED, and it is a compiler hazard, not a logic bug

MSVC 2022 at `/O2` vectorises the four stores to a *constant* 64-bit address into `MOVD`
(`66 0F 7E`). `MOVD` with an absolute memory operand has **no 64-bit displacement form**: there is
`disp32` only, and the 64-bit target `0x14601AEC8` does not fit, so the compiler emits `disp32 = 0`
and the store lands at address 0. The `/Fa` listing still prints the semantic address
(`build/tmp/gw.asm` lines 21891/21903/21911/21912: `movd DWORD PTR ds:5469482696, xmm6`,
`= …700`, `…744`, `…748` = base+8/+12/+56/+60), so only the bytes are honest — reading the listing
would have sent us looking for a wrong constant.

**VS 2019 (v142) does not fold it**: its build keeps `movabs` loads/stores of the same addresses, which is
why `tools/check.ps1` — VS 2019 — never saw the bug, and why a locally built DLL never crashed. CI and
release zips build with VS 2022, so the shipped artifact carried it. `python -I tools/dll_off.py --scan`
on the deployed DLL finds exactly 5 address-0 operands: one deliberate (`c7 04 25 00 00 00` =
`mov DWORD PTR [0], 1`, `pstf::InjectedFault`, the `PSTF_FAULT` probe) plus these four `MOVD`s. Nothing
else in `.text` folds a fixed engine address, so this one site was the whole class.

## 4. Ruled out — CONFIRMED

- **Not a defective sprite.** `AR0202F1`, `DSTDNODB`, `CSTDMRTB` all reach the same instruction; the crash
  happens before any pixel of the HD file is used, in the bookkeeping after the flush. No asset is skipped,
  and no HD file was touched by the fix.
- **Not the last logged asset.** The `hires: sprite …` / `step … frame N` lines are the *most recent* log
  lines, not the cause: the faulting block runs in the draw path for any replaced cell, which is why an
  unrelated save reproduces it.
- **Not interpolation.** User 1 had smooth interpolation on, user 2 also, and this machine reproduced it
  with the same ini — but the faulting code is in `RenderTextureDetour`, not in the draw-iteration path.
  Interpolation only changes how often that path runs (more draws/s ⇒ a crash sooner after loading).
  Turning it off does not change the instruction, and the fix does not touch `[smooth]`.
- **Not lighting-only.** `[lighting] enabled=1` is what installs `InstallGlowGather`, but the same
  `replace` path also runs for HD sprites and HD effects with the lighting module disabled — the guard
  below covers both.

## 5. The fix — smallest reliable change (commit `55bbd9f`)

An address that lives in a register is never folded, so the base is taken from the engine itself at
install time, and every use is guarded:

- `src/engine/symbols.h`: `constexpr uint64_t LeaTarget(uint64_t site, uint32_t disp)` — decodes the
  target of the verified engine `lea reg,[rip+disp32]` (`kRvaScratchLea`, bytes
  `48 8D 05 DE 42 B6 05`) instead of folding a constant.
- `src/engine/gl_world.cpp`: `uint64_t g_scratch = 0`, set in `InstallGlowGather()` from
  `CheckSymbol(kRvaScratchLea)` + the live displacement; `ReadScratch()`/`WriteScratch()` use it and
  return early when it is 0. `g_scratch_ok` gates the re-draws exactly as before — semantics unchanged.
- On a symbol mismatch the module logs `lighting: scratch surface reference changed: no
  emissive/coverage/mask re-draws` and turns the re-draws off instead of crashing (repo rule: a manifest
  mismatch disables the module). On success: `lighting: scratch quad at 14601AEC0`.
- Fixed codegen, verified in the VS 2022 build: `mov rdx, [rip+0x153081]` → `test rdx,rdx`/`je` →
  `movd [rdx+8], xmm6`, `[rdx+0xc]`, `[rdx+0x38]`, `[rdx+0x3c]` — the intended addresses, register-based.
- Vanilla behaviour: the block only runs when `replace` is set, i.e. when an HD sprite/effect file took the
  cell. With HD (and lighting) off nothing changes; with HD on the behaviour is unchanged except that it
  no longer writes to 0. No exception is suppressed, no asset skipped.

## 6. Regression coverage — four layers

- **Unit** (`tests/unit/test_lighting.cpp`, "the scratch region our re-draws write back is the engine's own
  quad"): `LeaTarget(kImageBase + kRvaScratchLea, disp)` must equal `kVaScratch`, and the four slots must be
  `0x14601AEC8`, `0x14601AECC`, `0x14601AEF8`, `0x14601AEFC` — taken from the `/Fa` listing's decimals
  (5469482696/…700/…744/…748). Note base+48+8 is `…EF8`, not `…F08`; the first draft got this wrong.
- **Static** (`pstf_verify`, via `check.ps1`): the `lea` symbol still matches the on-disk `Torment.exe`.
- **Codegen** (`tests/tools/test_dll_codegen.py`): scans *every* built DLL — `build/Release` (VS 2019) and
  `build/vs2022/Release` (VS 2022) — for instructions whose memory operand is absolute address 0; only
  `InjectedFault` (`c70425000000`) may. This is the guard `check.ps1` alone cannot provide.
- **In-game** (`tests/ingame/hires_sprites.lua`): new probe `PSTF_ScratchQuad()` (`src/modules/hires/hires_sprites.cpp`,
  registered before the HD-off early return, so it works with HD off) returns `base=… s0=x,y s1=x,y`; the
  test asserts `base=14601AEC0` and appends it to the `ok` note. Listed in CLAUDE.md.

## 7. Verification — CONFIRMED

- `tools/check.ps1`: `unit: 352 cases, 0 failures`, `verify: 317 symbols, 0 failures`, `check: ok`.
- `python -m pytest tests/tools -q`: 70 passed (incl. the new codegen scan).
- `python -I tools/dll_off.py --scan`: deployed DLL **5** address-0 operands (bug present); VS 2019 build
  **1** (`InjectedFault` at RVA `0xA1DB`); VS 2022 build **1** (`InjectedFault` at RVA `0xA6AB`).
- In-game against the **VS 2022** binary — the toolchain that reproduces the bug — with the shipped ini
  (HD areas/portraits/sprites/effects/animations = 1, interpolation = 1, lighting on), save 000000126/990:
  - `hires_sprites.lua`: `ok on=1 files=1152 draws=34459 … last=DSTDHLMB base=14601AEC0 s0=0,0 s1=0,0`,
    `launch: done`, no crash. (`s0/s1` read 0 because the flush resets the region outside a draw; the
    derived base is what matters.)
  - `lighting_fx.lua`: `ok` — the glow/emissive re-draw sites, ~17k engine `RenderTexture` calls, no crash.
  - `hires_area.lua`: `ok folder=1 tiles=1 calls=290290 hd=216195 fallback=0 scale=4` — the x4 tileset path
    from user 2's log.
  - `hires_effects.lua`: `ok … draws=8962 again=17918 failed=0 mismatch=0` — 17 918 post-flush re-draws of
    HD effect cells, the `replace` block executed ~18k times with no fault.
- Game folder now holds the repo default build again: `build/Release/pst_forever.dll`,
  SHA-256 `3F6EA8D2…44E79` (2 069 504 bytes).

## 8. Ship state and what is still open

- Committed on `main`; **not** packaged. The fix only reaches players when a DLL is rebuilt, and CI builds
  with VS 2022 — so a rebuild of the 0.1.9 artifact would have carried the bug, and the release zip must be
  rebuilt from `55bbd9f`. Recommended next step (not done, packaging was not requested): add a
  `CHANGELOG.md` section (`test_changelog.py` requires it), tag, and let the runner build.
- **HYPOTHESIS:** the same hazard may exist in code paths CI compiles but our local VS 2019 build does not
  exercise at runtime. `--scan` says there is no other address-0 operand today; the scan test keeps that
  assertion true per build, but it only covers address-0 — a folded address that happens to fit in 32 bits
  would be wrong-but-not-faulting. Any new constant-address store should take its base from the manifest.
- **HYPOTHESIS:** user 1's `motion`/`step` lines suggest their crash came during a motion step of an HD
  creature; same code path, so it needs no separate explanation and no mod-specific fix (PST-UB-Reloaded /
  Revoiced are not implicated — the crash is our DLL's own draw path).
- Per-feature isolation runs (HD creatures / effects / areas / interpolation / lighting separately) were
  not needed: the shared path is proven, and the four suites above run with everything on, as a player's game.
