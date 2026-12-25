# HD areas, sprites and effects (`hires` module): plan

Source we learn from: [BG2 HD Visual Project](https://github.com/Gaurox/BG2-HD-Visual-Project) by Gaurox,
cloned to `resources/BG2-HD-Visual-Project` (git-ignored). It upscales all of BG2EE: maps x4, creature
sprites x2, area animations x4 at 30 fps, spell effects x4, plus videos, icons and UI. Its renderer is a fork
of [InfinityEngine-Enhancer](https://github.com/TheForgotten69/InfinityEngine-Enhancer) (IEE), loaded by EEex.

Licence: the project's code and IEE are MIT, so unlike EEex we may port code. Keep the copyright and
permission notice in each ported file (next to our SPDX line) and credit both in the README. The HD assets
themselves are derived game art: we produce our own for PST, nothing of theirs ships.

Most of its docs are in French and written for agents. Entry points: `AGENTS.md`, `docs/DECISIONS.md`
(every recipe that won and why), `engine/InfinityEngine-Enhancer/source-patchee/docs/` (engine side),
`pipeline/README.md` (maps), `sprite/README.md`, `effects/README.md`, `animations/README.md`.

## 1. What carries over to PST:EE

Same engine family, same x64 renderer. Every boundary IEE hooks exists in our dumps:

| BG2HD hook | PST:EE 3.2.2 (win) | Used for |
|---|---|---|
| `CVidTile::RenderTexture` | 1404AED20 | area tiles: keep the 64x64 screen quad, widen the UV span to the HD tile |
| `CResPVR::Demand` | 14047DA20 | PVRZ page loads (timing, rain pages) |
| `CResTileSet::Parse/SetTile` | 14047F7B0 / 1404801D0 | tile size from the TIS header (+0x14) |
| `CGameStatic::RenderBam` | 1402146F0 | area animations |
| `CProjectileBAM::Render`, `CVEFVidCell::Render` | 140291180, 1402B6CD0 | spell effect owners |
| `CInfinity::FXRender` | 140303E50 | final effect draw, where HD frames are swapped in |
| `CInfinity::FXRenderClippingPolys` | 1403040E0 | wall occlusion of HD animations/effects |
| `CGameAnimationType*::Render` | 140398450 ... 14039B620 | creature sprite owners |
| `DrawBeginScaled_GL` / `DrawEndScaled_GL` | 1404B4340 / 1404B4E20 | world FBO under zoom |

Names are ported (85-90 % right): confirm each on both sides before hooking (CLAUDE.md).

Why it pays off here: at 2560x1440 PST:EE already draws the world zoomed about 2.15x (VISUALS_PLAN.md §6),
so every area and sprite pixel is magnified today. x4 maps and x2 sprites show real detail at that size.

PST is easier than BG2 in places:
- 123 WEDs / 125 TIS / 1,679 PVRZ pages, against BG2's 400 map variants.
- PST world sprites are, as far as we know, one BAM per sequence without the weapon/shield/helmet overlay
  layers that made BG2's "Character" family the hardest part (Q3M exists mostly for those). Verify in phase 0.
- We already have the GemRB-side tools (`D:\gemrb\tools\upscale`: BAM/TIS readers, OpenModelDB 4x models
  UltraSharp, Nomos8kDAT, FatalPixels) and the lighting/depth data keyed to area pixels.

## 2. The recipe: SeedVR2 for everything

Every upscale in this project is SeedVR2 7B INT8 through ComfyUI, x4, LAB colour correction, one euler step, fixed seed
(`tools/hires/upscale.py prompt`): areas, portraits, creatures, spell effects, area animations. No ESRGAN models, no 3B, no
Topaz; what we tried of those lost (tables in phase 3 and 5). FILM is used too, for motion between pictures, never for upscaling.

**Animations: one latent per frame** (`sprites.infer_each`, settled 2026-12-03). Fed as a plain video, SeedVR2 puts four frames into
one latent. Whatever moves fast is then smeared: a sample of all 98 creatures showed wings and arms in rags in every attack and most
walks, and only the first frame of a clip was clean. Now every frame is encoded alone, the latents are put in a row (`LatentConcat`, t), the model sees
them all at once, and every frame is decoded alone (`LatentCut`). No ghosts, details stay put from step to step, and it takes about
as long as the video did. Holding every frame for four (`infer` with held frames) looks the same and costs twice as much or more; only the faces on
the bottom bar were made that way.

**Colours** (2026-12-03): LAB matches a whole picture, so a small strong colour came out washed out (the crystals in AR0604, the pool in
AR1202, blue portals). `upscale.true_colours` adds back what differs once old and new are blurred over 2 x1 pixels. Areas, effects and area
animations have it (areas made earlier: `batch.py --recolour`, CPU only); creatures get their colours from the engine's own pixels.

**Checking**: `tools/hires/audit.py sprites|effects|anims|areas [--sheet OUT.png]` shrinks every finished picture back to x1 and lists the
worst spots. It compares the raw upscale of effects and animations, before `true_colours`.

What BG2HD chose, for comparison:

| Asset | Their winning recipe | For us |
|---|---|---|
| Maps | SeedVR2 7B INT8, LAB colour, x4; tiles cut with overlap on 64 px boundaries, never edge to edge; rebuilt into TIS v2 with 256 px tiles in 2048/4096 PVRZ pages | same; try 3B against 7B on our 16 GB 4060 Ti |
| Day/night, doors, secondary WED layers | separate runs, same cut and scale as the primary | same |
| Water | its own pipeline (masks, periodic context for seamless loops, 30 fps cycles) | later phase; PST has few water areas |
| Area animations | x4 per frame RGB and alpha apart (never a contact sheet), Topaz Apollo 15->30 fps, alpha contour repair (Potrace / spline + feather), frame size always the native one | same; TimedTimeline playback ported |
| Creature sprites | ReboutCX x4 then BOX down to x2; Q3M (palette index + fraction) keeps runtime recolouring; display = nearest RGB inside + alpha AA on the silhouette, 4 taps | different, see phase 3: SeedVR2 7B as video, kept at x4, colours taken from the engine's own draw (no Q3M) |
| Spell effects | SeedVR2 3B/LAB x4, Apollo 30 fps, gauss 1.2 / feather 12 on premultiplied RGB; nearest min/mag; LRU 64 slots on the GPU | same; our glow/emissive capture must see HD frames |
| Videos | SeedVR2 3B, LAB, tiles 512 / overlap 128; optional Apollo to 30 fps | PST movies are 640x480: ->1920x1440 |
| Fire / pale `Blended` flames | ReboutCX (SeedVR invents detail); saturated dark flames: SeedVR | Ignus, braziers, fire pits |

Things they tried and dropped (save us the time): global Topaz on maps, x2 maps, xBR as final sprite raster,
padded HD frames (the engine silently falls back to vanilla when sizes do not match), `CResPVR::Demand` on a
worker thread (resource, cache and GL ownership are coupled), zlib level 0 PVRZ.

Per-asset rules from their log (`docs/DECISIONS.md`, Animations), to pick from when an asset needs one:
- Dark 1 px outline smeared by SeedVR on a rigid object: CONTOUR-NET (`pipeline/scripts/contour_net.py`: Potrace
  at x1, the outline replaced by a blur of the inside).
- Jagged edge that a radial fade does not fix: spline fit 1 + feather 8.
- Halo or hole where an animation meets the map: Lower Edge Cover; skip it where the x4 map already has the
  water under the animation.
- Opaque rectangle visible on the x4 map: fill alpha holes, then mask to the zone that really moves.
- Pale `Blended` flames: ReboutCX (SeedVR invents beads and filaments); saturated dark flames and textured
  portals: SeedVR. When unsure, run both on one asset and compare.
- Flames with doubled poses (7.5 real poses/s): interpolation gives crossfades; accept or keep native.
- Effects under ~2 px at x1: keep native.
- An HD frame must match the native frame size exactly, or the engine silently draws vanilla.

## 2a. How we review (their workflow, which is what made it work)

Production is automated; a person accepts every asset in game. Maps came out right almost every time (400/400
accepted, fixes mostly for water, seams, doors). Animations and effects needed a choice per asset: 184 of 246
animations kept, some as native, and effects only moved once one recipe was fixed and each was checked.
For us:
- One tracking table (`data/hires/inventory.tsv`, phase 0) with separate columns for produced, reviewed,
  installed and released, never inferred from each other.
- `tools/hires/sheet.py`: vanilla/HD crops side by side per area or per asset, plus in-game shots through
  `tools\launch.ps1` at the same view.
- A log line whenever the engine falls back to vanilla for an HD asset (size mismatch, missing page, unknown
  scale), naming the resref and the reason. BG2HD has no such line and lost time to silent fallbacks.
- Recipes are versioned with their settings; a changed recipe makes a new run, old accepted runs stay.

## 2c. Several PCs

GPU work can run on several machines (this PC 4060 Ti 16 GB, a 4070 Super 12 GB, a 3070 8 GB). Outputs differ
slightly between GPUs, drivers and precision (BG2HD measured 1-2 RGB levels from batching alone), so:
- One asset per machine: a whole area with all its pieces and day/night/door variants, a whole animation, a
  whole sprite family. Never split one asset across PCs (seams).
- Same model files (by hash), ComfyUI/PyTorch/CUDA versions, precision and seed everywhere; each run records
  machine, GPU, driver and versions.
- CPU steps (TIS/PVRZ rebuild, catalogs, packaging) only on the main PC.
- A redo re-runs the whole asset; accepted runs never change.
- `tools/hires/farm.py` on the main PC feeds all three ComfyUI servers (two clips in each queue) and builds the game files. It
  resumes where it stopped, gives a lost PC's clip to the others and restarts itself. `--detach`, `--status`, `--stop`; log
  `D:\hires\work\farm.log`. The helpers only need ComfyUI and `comfy_host.ps1`. About 2 million x1 pixels a minute together.

An earlier, bigger design, not built because the above is enough while all PCs are in one network:

A shared job folder, workers pull. Git carries code and recipes only; Claude only sets up and debugs.
- Coordinator (main PC): SMB share `D:\hires-farm` (`jobs/`, `claimed/<pc>/`, `done/`, `failed/`, `runs/`).
  `tools/hires/queue.py plan` writes one job file per asset (asset, recipe + settings, pipeline git commit,
  `min_vram`); `status`; `collect` runs the CPU rebuild and fills the review table.
- Worker (every PC, main included): `tools/hires/worker.py` loops: claim a job by an atomic rename into
  `claimed/<pc>/`, `git pull`, refuse the job if the commit does not match, run, write
  `runs/<asset>/<run-id>/` with a machine/version record, move the job to `done/` or `failed/` with the log.
  Heartbeat file each minute; a stale claim returns to `jobs/`. Takes only jobs within its VRAM.
- The farm is a Python GUI, `tools/hires/farm.py` (tkinter: stdlib, nothing to install, as the old GemRB
  `tools/upscale/gui.py`). Every button calls the same functions as a CLI (`farm.py worker --headless`,
  `farm.py queue status|plan|requeue|collect`, `farm.py setup`), so Claude and the tests drive it without the
  window. Logic lives in pure modules (`queue.py`, `worker.py`, `setup.py`) with tests in `tests/tools/`.
  - Setup (first start on a PC): share path, Python env + ComfyUI, models downloaded with progress and checked
    against `tools/hires/models.json` hashes, a short GPU benchmark that sets the PC's VRAM/speed tags.
  - Worker tab: start / stop / stop after this job, GPU and VRAM in use, current job with progress and ETA, log
    tail, optional "only when idle" or hours, so a PC someone uses stays usable.
  - Queue tab (main PC): jobs with asset, kind, recipe, state, PC, time; plan by areas or asset types; requeue,
    cancel, collect; the workers with heartbeat, GPU, jobs done, speed.
  - Review tab: vanilla/HD side by side with a slider and in-game shots; accept / reject / needs fix + note,
    written to the tracking table, so others can help review.
- Setup per PC: run `python tools/hires/farm.py` from the repo. Fallback: open Claude in the repo and type
  `/hires-worker` (skill in `.claude/skills/`), which runs `farm.py setup` and reads the worker log when
  something fails.
- The SMB share covers PCs on the home network. Helpers outside it would need a small job server or cloud
  storage instead of the share; the queue module keeps storage behind one interface for that.
- Not chosen: jobs or outputs through git (claim conflicts, GB outputs), Claude sessions as the batch loop
  (hours of tokens for a script's job), the main PC pushing work over SSH/remote sessions (setup on every PC,
  breaks when a PC sleeps).

## 2b. InfinityEngine-Enhancer itself

Upstream is cloned to `resources/InfinityEngine-Enhancer` (git-ignored, MIT, BGEE 2.6.6/2.7.3 only). It is the
small original: about 13k lines for HD tiles, a procedural water shader (`fpSEAM.glsl`) and a GL shader probe.
The BG2HD fork under `resources/BG2-HD-Visual-Project/engine/InfinityEngine-Enhancer/source-patchee` is about
50k lines and adds everything else (sprites, animations, effects, occlusion, UI, FXAA/SSAA, page preloading).
Upstream's best part is its design doc, `docs/superpowers/specs/2026-06-10-graphics-enhancement-roadmap-design.md`:
an idea ledger with what was tried, dropped and rejected, and why.

Our lighting module already does what that doc lists as future work (normal-map lighting, sprite lighting,
emissives, height-based depth). What we can still take:

| Item | Where | PST:EE address | Value |
|---|---|---|---|
| HD tile path (TIS +0x14 scale, PVR-table GCD fallback, per-area cache) | `game/tile_upscale.cpp`, `tis_runtime.cpp`, `features/tile_render.cpp` + their unit tests | `CVidTile::RenderTexture` 1404AED20 | port as is; the core of phase 1 |
| Runtime GPU sprite upscale at texture upload (xBR/ScaleFX/EASU kernel), palette agnostic so tints, flashes and recolours keep working | roadmap §4.6 (designed, never built) | `CVidBitmap::TexImage` 1404AF000, invalidate on `DrawDeleteTexture` 140498050 | every sprite looks better with no art; fallback for anything without offline HD frames |
| Sprite display shader: nearest RGB inside, 4-tap alpha AA only on the silhouette (Dshaders-derived, MIT) | `assets/shader-suite/creature-hd-common.glsl`, `templates/fpSprite.glsl` | engine program slot 5 `fpSprite` | crisp sprites without jagged edges at our 2.15x zoom; try it on x1 sprites too |
| Tile mipmaps, anisotropic filtering, LOD bias | fork `EnableTileMipmaps`, `MaxAnisotropy`, `LODBias` | tile texture setup | needed once x4 tiles are drawn smaller than their texels |
| Soft fog of war: draw the fog pass into an R8 FBO, blur it (radius by zoom), composite with blue-noise dither | roadmap phase 4 | bracket `CInfinity::RenderFog` 1403072A0 | smooth fog edges instead of the stepped tile fog |
| Procedural water: world-space wave field masked by WED liquid cells, DuDv + foam textures | `assets/override/fpSEAM.glsl`, `water_textures.cpp` | `fpSEAM` slot 8 | for the few PST water areas; phase 6 |
| Premultiplied-alpha halo fix | roadmap §4.8 | sprite upload + blend | only as one change: premultiply at upload, blend `ONE, ONE_MINUS_SRC_ALPHA`, matching shader. Any part alone looks worse |
| Area animation timeline (30 fps, pause aware) and HD occlusion bridge | `core/area_animation_timeline.cpp`, `native_occlusion_bridge.cpp` | `CGameStatic::RenderBam`, `FXRenderClippingPolys` | phase 4 |
| World-only FXAA | fork `post_process.cpp` (full frame there) | inside our world pass | cheap AA under our lighting composite, UI left out |

Engine facts to keep:
- Never detour `CVisibilityMap::BltFogOWar3d` (PST win 1402B97C0): it crashes on any change (stack canary,
  confirmed by IEE). Bracket `CInfinity::RenderFog` instead.
- Hook `CVidTile::RenderTexture`, not either `CVidCell::RenderTexture`.
- GL texture ids are recycled: key caches on texture generation, invalidate on `DrawDeleteTexture` and VRAM pool swaps.
- Engine shaders are game resources (GLSL type 0x405), so a replacement can ship as a file; on a compile error
  resubmit the original source.
- Our own composite passes should blend in linear light (sRGB decode, blend, encode); worth an audit of the
  lighting composite.
- Their effect cache ran out of slots and broke character sprites until it became an LRU of 64; size ours with a probe.

Rejected there, with reasons (don't redo): per-tile uniforms (batching), AO from atlas neighbours (atlas layout
is not world layout), luminance-guessed emissives (false positives on night maps; we use the GemRB emitter
data instead), TAA, parallax layers, bicubic sampling on HD tiles, frame interpolation inside the DLL (it is a
content job: interpolated BAM frames).

## 3. Phases

Order of the first steps: phase 0 inventory; models on this PC (ComfyUI, SeedVR2 3B and 7B, ReboutCX or our
4x models) with a benchmark on one map piece; phase 1 (one area in game, the gate); then the farm around the
proven recipe and one overnight run on ~10 areas on two PCs (a night variant, doors, one water area); review;
then all PCs and all areas. Phase 1b runs alongside, it needs no models.

Each phase ends with a test at the cheapest layer, an ini toggle (`[hires]`), log lines and probes, per
CLAUDE.md. With every `[hires]` key off the game is vanilla.

### Phase 0: inventory and engine facts (no art yet)
- `tools/hires_inventory.py`: every TIS/WED (size, layers, day/night, doors), area animation BAM (per ARE,
  blend flags, palette mode), creature animation id -> BAMs, effect BAMs (VVC/PRO/SPL/ITM), MOS/UI, movies.
  Output `data/hires/inventory.tsv`; the same table tracks production, QA and install state per asset.
- Confirm in the Linux code: tile path (`CVidTile::RenderTexture`, TIS +0x14, the 12-byte PVR table), how
  PST creature palettes are realised (recolour or fixed), whether PST sprites have overlay cells, where
  `CGameStatic::RenderBam` reads frame size. Add the confirmed names to `manual_names.tsv`.
- Disk/VRAM budget per area at x4 (pages x 16) from the inventory.

### Phase 1: one HD area end to end (the proof)
- Pick a small daytime area (Mortuary room or a Hive interior: test save 126 lands in the Hive).
- Pipeline `tools/hires/`: extract TIS -> PNG master (x1), cut with overlap, SeedVR2 (ComfyUI, as their
  `run_seedvr_comfyui.py`), stitch, rebuild a TIS v2 with 256 px tiles + PVRZ pages, write to
  `<game>\pst_forever\assets\hires\` (not override: the toggle must turn it off).
- Engine: port IEE's `tile_upscale` + `tile_render` (scale from TIS header, PVR-table GCD fallback, per-area
  cache cleared on `LoadArea`, unknown sizes fall back to vanilla). Symbol manifest entries with bytes.
- Test `tests\ingame\hires_area.lua`: tiles report scale 4, shot pixels differ from `[hires] areas=0`,
  0 px offset of the walk grid (search map, travel regions, a creature at a known point), lighting round trip
  still 0 px (`lighting.lua`). Probe `PSTF_HiresState()`.
- Measure: load time, PVRZ demand hitches (their main open problem), VRAM.

### Phase 2: all areas
- Batch the 123 WEDs with secondary layers, doors and night variants; QA sheet per area
  (`tools/hires/sheet.py`: vanilla / x4 crops). Water and lava overlays stay vanilla until phase 6.
- Regenerate our lighting normal/height/AO from the x4 masters (sharper normals than the GemRB 1x data).
- Release: a separate `pst_forever-hd.zip` like the lighting zip (estimate after phase 1).

### Phase 1b: quick wins with no new art
- Sprite display shader (nearest RGB + silhouette alpha AA) on today's x1 sprites, `[hires] sprite_filter`.
- Runtime GPU upscale kernel at `CVidBitmap::TexImage`, `[hires] sprite_kernel` (off, xbr, easu). A/B shots on
  the party at 1440p; test that hover pick, selection circles and our sprite depth still line up.
- Soft fog of war around `CInfinity::RenderFog`, `[hires] soft_fog`.

### Phase 3: creature sprites x4
Recipe (`farm.py --kinds sprites`, code in `tools/hires/sprites.py`; new frame recipe 2026-12-03, see section 2):
1. One clip per BAM, one creature per frame, directions in a row: the whole cycle of one direction, then the next.
   Every frame of a clip in the same cell (feet at one point, as small as the clip allows, sides multiples of 16) on floor brown (92, 78, 64).
   At most 800,000 x1 pixels a clip (fine on 8 GB); longer cycles are cut with up to 8 frames of overlap.
2. SeedVR2 7B INT8, x4, same settings as the maps, one latent per frame.
3. Clean-up (`matte()` in `build`): cut along the upscale's own outline, never the x1 mask, and replace leftover brown.
4. `.HDS` per BAM (BC3 + zlib) in `assets\hires\sprites`. Ini `[hires] sprites`.

Look before a batch: `farm.py --kinds sample` upscales one direction of two animations of all 98 creatures (about 20 minutes),
`sample.py sheets DIR` / `check` show them. That is how the smearing was found.

Baked shadows never reach the upscaler (all 100 creatures checked 2026-12-02, every BAM by numbers, one frame each by eye):
- The floor shadow is palette entry 1. Exceptions are in `data/bamshadow.tsv` (other mods' creatures at its end, from
  `data/bamshadow_mods.tsv`; `sprite_depth.py shadows` writes it, `load_bam`
  applies it, the lighting module hides the same entries in game): plain abishai and Ebb Creakknees (a black entry near the
  end), the modron's walk (a second entry), and creatures with no shadow, whose entry 1 is body (Transcendent One, Shadow Mark
  III, Iron Golem, the head of AR0510).
- `sprites.py body()` also drops shadow seen between legs, tails and weapons (`S.body_mask` fills those gaps), and since 2026-12-03
  single specks of it in the open space under an arm (abishai, trelon).

Tried on the Nameless One's walk and dropped (with the old video feed, but nothing in it depends on that):

| Variant | Why not |
|---|---|
| 4x-SGI (ESRGAN), alone or before SeedVR2 | face stays a blur; SeedVR2 on top turns the skin to cracked stone |
| Stills on one sheet, black | sharpest face, but 104 s against 37 s as video, and tattoo and belt skull change from step to step |
| 9 directions side by side in each video frame | slower (59 s against 44 s) and less steady |
| Looping the cycle 5 times, keeping the middle | no steadier, skin gets mottled |
| Black background | dotted rim |
| Green, magenta, cyan background | smooth outline, but the body takes the tint |
| Body colours stretched outwards as background | face and skin fall apart |

Engine (`hires_sprites.cpp`, `gl_world SetSpriteReplace`): the creature's blit goes into our buffer, the x4 frame is drawn in its
place with the engine's low-passed colours, so recolours, tints, glows and fades need no palette data.

Creatures with a palette per CRE (townies, thugs, zombies, Dustmen, tieflings, ..., about 30 sprites; done 2026-12-02 for the
lower-class townie woman's stand, fidget and walk and the female zombie's stand and walk):
- Their BAMs hold key colours (red, cyan, yellow, blue ramps) in the last blocks of 32 palette entries; the engine writes the
  PAL32.BMP rows named by CRE bytes 0x2C.. over them. Blocks 4 hair, 5 cloth, 6 skin, 7 second cloth on most of them.
- `sprites.py` upscales them once, in a natural guide palette (`GUIDE`: red hair, blue and green cloth, skin) whose hues are
  far apart. `segment()` tells for every HD texel which block it belongs to (x1 blocks nearby + hue), stored in the .HDS
  (version 2) with the x1 blocks.
- The shader (`kFsRegions`) takes each texel's colour from the engine's own x1 pixels of the same block and a similar shade,
  and only the brightness detail from the HD art. One file serves every palette; tints and glows still work. A screen pixel on a
  border is coloured once per block (that block's own brightness) and mixed by coverage: one block per texel gave dotted borders.
- `even_borders()`: SeedVR2 copies the x1 staircase into the dark line between skin and cloth (dots), and its edge is up to two
  texels off the block border (bright dashes under a hem). Near a border each texel is averaged along it, inside its block, and
  the line is drawn back evenly (`CONTOUR`). Changing it needs `build --force` only, no new upscale.
- Dropped: the version 1 shader on these (guide colours show along every edge: hue leak 36..67 against 4..17, measured by
  `tools/hires/recolor_sim.py`), and GemRB's way (live minus original palette added per nearest-neighbour index: staircase edges).

Palette audit (`tools/hires/palette_audit.py`, 2026-12-22, the x2 files installed then): all 38 recoloured creatures in every
palette a CRE or weapon gives them, 494 BAMs. No BAM is wrong overall (at most 8 % of a body is visibly off), no stale or missing
file. What it found:
- `segment()` files hair as skin in a few frames of the Prostitute (hair seen behind her arm), Merchant, Godsman, Thokola and
  Githzerai: up to 23 x1 px, plain to see where hair and skin differ much (Siabha's green hair). A fix needs `build --force` only.
- Dak'kon's and Annah's weapons come out lighter or darker than the original in some frames (right hue; 1 to 2 px wide blades).
- The original's own: `DMS1HUMB` (upper-class man's fidget) is a grey picture with no key colours; the recolouring paints a few
  specks on it.
- Engine: colorN = V in F0xx.INI puts CRE colour byte N-1 on slot (V >> 4) & 7; the used slots are packed in order, 32 entries
  each, and end at entry 255 (Unmarshal lin 48F300, DefineRanges lin 68CD50).

Open:
- Art: all 1,152 BAMs are in `farm.py` (`farm.py --status`), the party first.
- Check in game: partly behind a wall, at night, fading / invisible, with a spell effect on him; first-use load hitches
  (22 ms worst, measured with the upscaler running).
- `lighting_shadows.lua` with HD sprites on (`lighting_sprites.lua` passes). Selection circles, hover pick (`IsOver`) and text
  heights stay engine-side: test they are unchanged.

### Loot piles' ground icons x4 (done 2026-12-13)
The items a loot pile holds (an ARE container of type 4) draw with each item's **Ground icon** field (ITM +0x44,
iesdp itm_v1; `CItem::GetGroundIcon` lin 2714B0, up to three per pile in `CGameContainer::RefreshRenderPile` lin
1C6CC0, drawn as FX-surface cells by `CGameContainer::Render` lin 1CADC0). PST:EE points them at five BAMs,
`tools/hires/ground_bams.txt` (`sprites.py list` scans every ITM; the empty-field fallback GSACK01 is not in the
game's files and never draws): WMTCOIN, WMTJEWL, WMTPOT, WMTREZR, WMTSCRL.

They go through the same pipeline and the same replacement path as the creatures (`bams()` merges the list, so
`farm.py --kinds sprites` picks them up; a pile's blit is a normal-blend FX blit like a creature composite, and
`gl_world`'s body replacement takes the first cell whose resref has a .HDS). Probe `PSTF_HiresDrawn([PREFIX])`
counts the replacement draws per resref. Test: `tests\ingame\hires_ground.lua` (drops one item of every icon next
to the party, checks the counts and the `sprites` toggle; shots `logs\hground_<hd|sd>.bmp`),
`tests\tools\test_hires_ground.py`.

### Phase 4: area animations x4 (done 2026-12-03)
Recipe (`farm.py --kinds anims`, code in `tools/hires/area_anims.py`): 107 BAMs placed 400 times in 96 areas (candles, portals,
furnace, gears, the Pillar of Skulls).
- They are painted to fit the map, so the model sees every frame in its place on the x1 map, with the animations next to it, 24 px
  of map all round. What is cut out then fits the x4 map. A BAM used in many places is made where it stands first.
- Outline = the x1 mask without its staircase. Where the next piece of the same portal goes on there is no edge: each piece ends at
  the border, one texel over it on one side (the glowing ones are see-through, any overlap is a bright line).
- The `POSSHAD` floor shadow stays vanilla (soft and dark).

Engine: `CGameStatic::RenderBam` draws them like a spell effect (one cell on the FX surface, one `FXBltFrom`), so the files are in
the effect hook's list (`assets\hires\anims`, `[hires] animations`). Facts: position = point minus the frame's centre, the height word
moves nothing; all 107 use the normal blend; the opacity is the colour's mean where the draw flag is 0x41; pieces of one portal
start at random frames, so they are never in step (vanilla too).
Shader (`u_flat`): one tint for the whole picture, the engine's light over the art's, summed in the vertex shader over x1 pixels spread
across it. Per pixel, as for effects, the engine's staircase came through as stripes.
In-between maps: `area_anims.py motion` (FILM), the same `.HDM` and `[smooth] effects`.

### Phase 5: spell effects x4
Recipe (`farm.py --kinds effects`, code in `tools/hires/effects.py`; the list is `effect_bams.txt`, 237 BAMs, `effects.py list`):
1. SeedVR2 7B (3B was no better), one cycle per clip on black, cell sides multiples of 16 and at least 64.
2. One latent per frame (section 2). Before that a burst ghosted (old sparks stayed, new ones were missing) and its clips were done
   again frame by frame; neither is needed any more.
   BAMs with a frame over 90,000 x1 pixels (screen-filling light) are stored at x2: a x4 frame takes 100 ms to load.
3. `GRNDGLOW` is stippled light: blurred, not upscaled (`SMOOTH`).
4. Dim glows the old art cuts off at a level (ragged disc round a fireball) fade out towards the outline (`soft_rim`; thin lines that leave the thick part stay whole: an arrow shaft, ribs, claws);
   brightness there is the strongest channel, not luma, or pure red flames go dark.
   Fade the alpha, never the colour: opacity comes from brightness, so a dimmed colour leaves a dark ring (S056ICBM).
5. Bright edges end in light (`glow_edge`): the art fades over its last 5 px into its own blurred light, which goes on up to 8 px
   past the outline (file margin 8; the shader takes fades and tints for it from the engine's pixels nearby). BAMs that are no
   light source get none (`vfxemit.txt`); `SOLID` and the glow 0 rows of `data/vfxglow.tsv` keep a crisp outline. A change here
   needs `build --force`, no new upscale.
   Check both blends: the normal one (default) and `fx_soften` 1, the screen blend by day. Both add colour * opacity, and the opacity
   is the brightness of the light that is there (colour * outline). The screen blend once added the whole colour: halos twice as
   bright, a white blob round Spiritual Hammer. It still piles up where bursts overlap (Magic Missile), so it is off by default.
   Under the dim end of a glow the floor stays lit (`FaintFx`, `SolidFx` in lighting_logic), or the halo ends in a line of unlit floor.
   In-between pictures run behind the engine, so its x1 picture is another frame: there (`lag` in the shader) the gain stops at 1 and
   "solid cell or light" is asked of the engine's picture alone, or a growing halo gets a hard rim. `fx_glow.lua` pauses, so it cannot
   show this: look at the running shots of `hires_effects.lua`.
   Against the original on the same paused frame: `tests/ingame/fx_glow.lua`, then `tools/hires/glow_check.py --sheet OUT.png`.

Engine facts and drawing (`SetEffectReplace`, shader branch `u_fx`):
- Every spell effect is a one-cell FX-surface blit. Its alpha is the mean of the pixel's palette colour channels (1 for additive
  cells), so SRC_ALPHA into an empty buffer multiplies the light twice: reds went brown. The engine's quad goes into our buffer
  with the screen blend, which keeps colour and alpha as they are.
- Colour = HD times (engine low-pass / x1 art low-pass) per channel, so tint, gamma and wall clipping carry over. The blend of
  the blit (normal, screen, 0x208) is kept; effect mask and emissive copies are the HD image too.
- In-between pictures are made live (`[smooth] effects`, `effect_motion.h`): per step a motion map at x1 size from FILM's flow network,
  and the shader warps both pictures with it. Leaving out every second picture and guessing it (share of the light that is off): warp
  0.02 to 0.22 for fire, ice and hammer, 0.37 for the sparse sparks (`S002FWKS`, `A003INTR`); FILM's own in-between pictures are no better
  (0.38, 0.42), a cross-fade is worse (up to 0.87, shows doubles). Maps for the three spells: 20 MB next to 53 MB of pictures.
- `GRNDGLOW` is the light a projectile throws on the floor (`CInfinity::FXLockPrepForLighting`): an additive ellipse at its
  ground point, tinted with the projectile's light colour plus half of what the floor's tint is short of white (darker = stronger).
- Left to the engine: effects in one blit with a creature, upside-down blits (flag 0x20), multiply blits.

Left out: cursors, counters, HUD markers, and BAMs nothing names that still have their green key colour painted in.
Open: behind-a-wall check in game.

### Phase 6: water, UI, portraits, icons, movies

Portraits are done (2026-12-02), `tools/hires/portraits.py`, 38 files, 28 MB:

| What | Original | HD | Recipe (SeedVR2 7B INT8) |
|---|---|---|---|
| Character sheet, `STP*.MOS` | 150x150 | 600x600 | one still at x4; Annah, Dak'kon and Grace half and half with a denoised take (dither came out as speckle) |
| Paperdoll, `IVP*.MOS` | 581x790 / 701x956 | same size | EE blew the 1999 figure up x4.1 (Nameless One x5) over a new sharp background: shrunk back and upscaled x4, only the figure taken from it |
| Bottom bar face, `WMP*.BAM` | 65x51, 58 frames used | 195x153 | one clip per mood, every frame held for four |

- The figure mask comes from `IVP*.BMP`, the 1999 paperdoll on one flat colour, laid over EE's picture by correlation.
- Shrinking by EE's whole factor cost Nordom his eyes and gave the Nameless One short hair: 3 and 4.6 there (`SHRINK`).
- UI textures have no mipmaps: the faces are x3, not x4, or they would shimmer at 1080p. The paperdolls fill at most about 585 px on
  a 4K screen, so more pixels than EE's would not show.
- In-between frames (FILM, `tween`): x4 per engine frame, also from the idle picture into the animation and back. Ten extra
  cycles of the same BAM; only our draw hook points at them. The engine's own ten cycles are unchanged.
- Page numbers MOS9600 on, two per file. The game's end at MOS1072.

Left:
- Map screens (AR*.MOS, 600 to 800 px: shrink our x4 masters, no upscale needed), item and spell icons (536 BAMs), movies (33, 12.5
  minutes, mostly 960x480 at 15 fps: SeedVR2 7B, FILM to 30 fps). Each its own toggle.
- Nothing to do: water and lava (no PST area has an overlay layer, only AR0201 has animated tiles), panels and fonts (EE's are sharp).

## 4. Risks

- Size: x4 areas are 16x the pixels. Measure in phase 1 before promising all 123 areas.
- PVRZ stutter on first view: BG2HD still has it after many attempts (their phases B0..B2f, default off).
  Start with what they found works (2048/4096 pages) and measure ours with a probe before building any
  preloader.
- Model weights (SeedVR2, FILM) are local tools; their output may be shipped, the weights never.
- Our renderer hooks (lighting, gl_world redraw, scratch-surface regions, emissive capture) touch the same
  draw paths: each phase re-runs the lighting suites.
- EEex-PSTEE coexistence (EEEX_PLAN.md phase 3): IEE itself runs under EEex, so its hooks show where EEex
  and a renderer can share these functions.
