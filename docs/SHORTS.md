# YouTube Shorts

All YouTube Shorts are cut to **1080x1920, 60 fps** (4:5 gameplay centered over a blurred, darkened copy of the same frame, gold Georgia titles above, loudness normalized to `-14 LUFS`) using `tools/showcase/make_short.py`'s `build()` pipeline.

## Links & Outro (Going Forward)

Every Short must mention **both GitHub and Nexus Mods** in its outro card (and include both links in the YouTube description):

- **Outro text:** e.g. `"Available on GitHub & Nexus Mods"` / `"Links in description"`
- **GitHub:** `https://github.com/b5635/pst-ee-forever`
- **Nexus Mods:** `https://www.nexusmods.com/planescapetormentenhancededition/mods/27`

## Music & In-Game Audio

1. **No in-game music while recording:** Set `SetPrivateProfileString('Program Options','Volume Music','0')` in `Documents\Planescape Torment - Enhanced Edition\Baldur.lua` before launching, re-apply `0` between clips (the engine writes `Baldur.lua` on exit), and restore the original value in a `finally` block. All `tools\showcase\record_*.ps1` scripts handle this automatically.
2. **Background music:** Randomly pick a track from `build\music\` for each Short (e.g. via Python `random.choice`), unless a specific track or theme is requested.

## Recording & Cutting Workflow

1. **Record raw clips** into `build\rec\<name>\` with `tools\showcase\record_<name>.ps1`:
   - Waits ~13–15 s after launch so Discord/NVIDIA overlay toasts clear before action begins.
   - Logs `title <mark>` notes via `H.note('title ...')` so `make_<name>.py` can anchor segments to `<clip>.events.txt` without hardcoding timestamps.
   - Parks the mouse cursor at screen center so edge-scrolling does not drift the camera.
   - Disables `dice_panel` in `pst_forever.ini` during recording and restores it afterwards.
2. **Preview & cut** with `python -I tools/showcase/make_<name>.py [--preview]`:
   - `--preview` renders at half resolution (`ultrafast`) to check framing, text, and timing quickly before the full `slow` CRF 17 render.

## Existing Shorts

| Short | Record script | Cut script |
|---|---|---|
| Main 1-minute showcase | `tools\showcase\record_short.ps1` | `tools\showcase\make_short.py` |
| BG3 combat showcase | `tools\showcase\record_bg3.ps1` | `tools\showcase\make_bg3.py` |
| Lighting / Layers / Shadows | `tools\showcase\record_light.ps1` | `tools\showcase\make_light.py` |
| Fully Revoiced | `tools\showcase\record_revoiced.ps1` | `tools\showcase\make_revoiced.py` |
| Spell Effects + Interpolation | `tools\showcase\record_spells.ps1` | `tools\showcase\make_spells.py` |
