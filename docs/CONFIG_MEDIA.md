# Options window previews

`pst_forever_config.exe` shows a preview on a card when a file with the card's media name sits in
`<game>\pst_forever\config_media\`. No file, no preview: the card just shows text. The names are the `media` field of each
feature in `src/core/options_catalog.cpp`.

| Kind | Files | What the window does |
|---|---|---|
| clip | `NAME.mp4` | silent H.264, 1280x720, 30 fps, loops while the card is on screen (Media Foundation; falls back to `NAME.jpg` if the PC has no H.264 decoder) |
| still | `NAME.jpg` | one picture, 1280x720 |
| compare | `NAME_before.jpg` + `NAME_after.jpg` | 1280x720 each, same scene with the feature off, then on. It sweeps by itself; hover or drag to scrub |

Source of truth: `data/config_media/` (checked in, keep each clip under ~3 MB). Deploy and the mod zip copy it to the game.

## Making them

1. `tools\record_config_media.ps1 [-Only NAME,..] [-List]` records the game footage and shots: clips to `build\rec\cfg\NAME.mp4`
   (full screen at 2560x1440, no sound, `tools\record.ps1`), shots to `build\cfgshots\`. Each row names a save, a test Lua (with
   an optional prefix line), the env, the line that ends the run and ini keys set for it (`tools\with_ini.ps1`).
   A `frames` row (`gibs`, `petrify`, `elemental_deaths`, `damage`, `damage_iwd`, `statusfx_bg2`) records no screen: its script saves the game's own picture every tick and
   the pictures are joined to the clip, so it works while other windows lie over the game. They need about 3 GB free on the game's drive.
   `statusfx_bg2` was made at the window's 1024x784, so its crop box is in those pixels rather than the full-screen 2560x1440 ones.
2. `python -I tools/make_config_media.py [--only NAME,..]` cuts them into `data/config_media`: a time span and a crop box per clip,
   a crop box per before/after pair, always at the game's own pixel size or smaller (no upscaled GIFs). Its tables also use older
   recordings in `build/rec` (`short/`, `light/`, `narration/`, `init_dice/`).
   Each clip also gets `NAME_card.mp4` (480x270) for the small card picture; the full 1280x720 one only plays in the details
   view. `--cards` remakes just those from the `NAME.mp4` files.

How fast the window plays them: `pst_forever_config.exe --page combat --bench OUT.txt [--size W,H] [--bench-ms MS]` runs it
maximized for a few seconds and writes clips playing, frames shown per clip, decode ms/s, paint ms and how busy the window's
thread was. The combat page maximized at 2560x1440 (9 clips) went from 100 % busy at ~4 pictures a second to about half busy
at the full 30: card-size clips, each frame scaled once to its exact size (`core/resample.h`), only the clips redrawn
(`PaintVideosNow`), and the cards wait while a details view is open.

Helpers for the recordings:
- `tests/ingame/cfg_hold.lua`: the camera stays on one spot (`pstfHold = {x, y, ticks}`), for area animations.
- `tests/ingame/cfg_ab.lua`: two full-size shots a world tick apart with one lighting switch flipped in between by
  `PSTF_LightSet` (`pstfAB = {name, set, at = {ticks}, cast = {caster, spell}}`): a fair before/after for switches whose effect is
  small, since nothing else in the picture has time to move.
- `tests/ingame/hires_effects.lua` (with `tbc.combat_text=0`, `tbc.save_banner=0` so no text covers the effect) for HD effects:
  pick a tick where both shots show the same animation frame.
- `tests/ingame/cfg_air.lua`: fog and haze off and on, or (`volumetric = true`) the flat fog against the volumetric one. `fire = 'IGNUS'` puts
  him on the spot with the party round him, for the light in the fog.
- HD portraits are built from the game files and the HD MOS files directly (`tools/hires/portraits.py`), no game run.
- The menu title: `python -I tools/make_menu_title.py --preview build/cfgshots/menu_title.png`.

Look at a card or the details view without clicking: `pst_forever_config.exe --shot X.bmp --page combat [--open tbc.maneuvers]
[--adv]` (`--adv` opens every page's Advanced part).

## Not made

- Atmosphere: a same-frame A/B in the Outlands (save 700164) and the Hive changes about 0.1 levels on average at the default
  strength, nothing a player can see, so the card has no preview.
- Soft screen flashes: the flashes last a frame or two and don't show in a 30 fps clip.
