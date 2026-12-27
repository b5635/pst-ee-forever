# YouTube Shorts

All YouTube Shorts are cut to **1080x1920, 60 fps** (4:5 gameplay centered over a blurred, darkened copy of the same frame, gold Georgia titles above, loudness normalized to `-14 LUFS`) using `tools/showcase/make_short.py`'s `build()` pipeline.

## Links & Outro (Going Forward)

Every Short must mention **both GitHub and Nexus Mods** in its outro card (and include both links in the YouTube description). Lighting and HD art are downloads from Nexus Mods only, so a Short about them is never GitHub only:

- **Outro text:** e.g. `"Available on GitHub & Nexus Mods"` / `"Links in description"`
- **GitHub:** `https://github.com/b5635/pst-ee-forever`
- **Nexus Mods:** `https://www.nexusmods.com/planescapetormentenhancededition/mods/27`

## Fights play naturally

Owner's rule, 2026-12-27. It holds for every Short from now on, here and in pst-encounters.

- Never change anyone's hit points, level, stats, armour class, saves or dice, for the party or for the enemies. That rules out
  `PSTF_SetHp`, the HP keepers in `bg3_lib.lua` (set `H.partyFloor` and `H.foeFloor` to nil), and scripts that heal or kill.
- Between fights you may refresh spells and abilities, give items and put them in the quick slots. Never during a fight.
- Start from a real save. Jumping the party to the next room to skip the walk is fine.
- Let the party play itself with `PSTF_TBC_AUTOPARTY='2'` (`[tbc] auto_party=1`). It fights with a plan: see [PARTY_AI.md](PARTY_AI.md).
  `'1'` only attacks the nearest enemy and is there for the tests.
- The enemies are hostile first. The party never jumps on a group that stands about peacefully (owner, 2026-12-27).
- No Swarm Curse and no Fly Charm (`CFLYCHRM`): the flies hide the fight (owner, 2026-12-27).
- No cut may show anyone running in place. `in_place.py` in the pst-encounters showcase folder finds it from the combat log; look at the frames too.
- If the party loses or the take is dull, record it again. If it keeps losing, make the AI smarter.

## Music & In-Game Audio

1. **No in-game music while recording:** Set `SetPrivateProfileString('Program Options','Volume Music','0')` in `Documents\Planescape Torment - Enhanced Edition\Baldur.lua` before launching, re-apply `0` between clips (the engine writes `Baldur.lua` on exit), and restore the original value in a `finally` block. All `tools\showcase\record_*.ps1` scripts handle this automatically.
2. **Background music:** Randomly pick a track from `build\music\` for each Short (e.g. via Python `random.choice`), unless a specific track or theme is requested. A theme such as "Lysan's Lair" means a random one of the files whose names start with it (`make_spells.py` does this and prints its pick; `--music FILE` repeats a cut with the same track).

## Recording & Cutting Workflow

1. **Record raw clips** into `build\rec\<name>\` with `tools\showcase\record_<name>.ps1`:
   - Waits ~13–15 s after launch so Discord/NVIDIA overlay toasts clear before action begins.
   - Logs `title <mark>` notes via `H.note('title ...')` so `make_<name>.py` can anchor segments to `<clip>.events.txt` without hardcoding timestamps.
   - Parks the mouse cursor off the creatures and away from the screen edges (an edge scrolls the camera, a creature
     under it opens a hover card).
   - Disables `dice_panel` in `pst_forever.ini` during recording and restores it afterwards.
   - Show the mod as played: turn-based fights on (no `PSTF_TBC_NOFIGHT`), our combat text and save banner on, the
     game's text options untouched. Keep the turn order and hotbar in at least some of the framing.
   - Vary the areas: not the Hive every time. The walkthrough saves (`tools\install_walk_saves.ps1`) cover the whole game.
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
| Fog + haze before/after, and Rain in Sigil (two Shorts; places in `air_places.json`, `-Dry` = two pictures per place, music named by the user) | `tools\showcase\record_air.ps1` (`air_clip.lua`) | `tools\showcase\make_atmo.py --only fog\|rain` |
| Journal + bestiary read aloud (Dhall's journal entry, a door shows a new creature; music `bg2 lofi trap 2`) | `tools\showcase\record_narration.ps1` (`narr_clip.lua`) | `tools\showcase\make_narration.py` |
| Swarms (`[tbc] swarm`: a rat pack, the Starved Dogs; music Gorion's Battle). Takes each clip again until the initiative deals a group of 4 | `tools\showcase\record_swarm.ps1` (`swarm_clip.lua`, `-Dry` = shots only) | `tools\showcase\make_swarm.py` |
| HD art vs original (areas, creatures) | `tools\showcase\record_hires.ps1` (each save twice, `PSTF_HIRES=0` for the original) | `tools\showcase\make_hires.py` (wipe + before/after per area; random Friendly Arm Inn lofi from `D:\ambientmusic2`) |
| Spell chants (`[sound] cast_chants`: a Starved Dog Mage and Vrischika chant, Dak'kon keeps his own line; music BG2's Sewer Battle from 0:50, game sound loud) | `tools\showcase\record_chants.ps1` (`chant_clip.lua`, `-Dry` = shots only) | `tools\showcase\make_chants.py` |
| Mausoleum fights and Hive casters, two Shorts for Planescape Torment Encounters (real fights, the party plays itself; music Lysan's Lair 12 and NWN's Battle City 1; the Hive one is played by the Nameless One and Morte alone, save 000700032, so the fights are close) | `D:\pst-encounters\research\tools\showcase\record_natural.ps1` (`natural_clip.lua`, fights in `natural_clips.json`, `-Dry` = shots only) | `make_natural.py mausoleum\|hive` in the same folder |

## Staging spells in any save (`spells_lib.lua`)

`SP.stage(CRE, dx, dy, zoom)` spawns a still enemy next to the Nameless One and zooms in, which starts a turn-based fight.
`SP.cast(title, spell, ms)` ends the other turns until it is the caster's, then casts at the enemy.
`SP.compare(name, spell, ms)` does it twice: engine art, then HD + in-between pictures. Things that cost time:

- Some saves have the Nameless One as a fighter or thief: set `SetNamelessClass(MAGE)` and the levels, then wait before
  anything takes over his action queue, or the engine drops the casts without a word. Some areas (Ravel's Maze) are in a
  fight from the start, and a held creature runs nothing: `stage` does the levels again in his turn. A cast that never
  happens fails the run.
- Priest spells need Fall-from-Grace in the party.
- The target needs line of sight. If a cast never happens, move the spawn offset.
- A compare's hold must be longer than the whole spell (Ax of Torment 9 s), or the toggle flips while the first cast is
  still on screen. Only compare spells that fly the same way every time: Fire and Ice comes in from a random side.
- Ax of Torment can kill the target: cast it last.
- Set the camera once per cast, never every few ticks: spells pan it themselves and the two fight (the picture tugs).
  Check a clip with `python -I tools/showcase/camera_check.py CLIP.mp4`.
- Look at frames of each cast before naming a segment: Fiery Rain drops columns of light long after its first flame, which
  are easy to take for the next spell.
- If `record.ps1` says `no audio sync`, record that clip again: its `.events.txt` is the old run's.

## Multiplayer / character maker video (16:9, not a Short)

`tools\showcase\mp_director.ps1` (run it in the background), command files sent with `bash tools/showcase/mp_cmd.sh`, scenes in
`mp_scene_creator.ps1` and `mp_scene_split.ps1` (the side-by-side play), cut by `python -I tools/showcase/make_mpvid.py` ->
`build\rec\mpvid\multiplayer.mp4` (1920x1080 60 fps, about 2:30, no captions, one end card with the music credit).
Needs `New-MpSecond` and a deploy.

- **Only the game on screen may be heard.** The loopback records the speakers, so two games = double sound. Both windows sit
  at the same place; `Show-Game host|client` puts one on top and mutes the other in the Windows mixer (`tools\app_mute.cs`).
  To switch player: mute the one being left, then show the next. Windows remembers a mute per program: `Stop-Games` unmutes.
- Game music volume 0 while recording (the cut lays its own track over the game's sound).
- Portraits on the left (`tbc.bg3_layout=1`) in all footage, unless asked otherwise.
- HD art off for this video: the new characters have no HD art yet.
- The window is 1920x1080 at 320,180 on a 2560x1440 screen; ffmpeg grabs just that rectangle (`draw_mouse=0`: the engine
  draws its own cursor).
- In director command files don't use `$root`: PowerShell ignores case, so it overwrites the director's `$Root`.
- Film in the Lower Ward (save 000700088), not the Hive.
- Show proof of play side by side (both windows 1280x960, one take 2560x960), with the guest playing the character they made.
  No roll clip and no staged chat.
- For side by side: mouse scroll speed 0 and `smooth.edge_scroll=0` (one mouse over two windows scrolls the other away),
  `voice.narration=0` (bestiary popup over the picture).
