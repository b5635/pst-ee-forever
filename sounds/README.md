# Baldur's Gate II: Enhanced Edition — damage impact sounds

Extracted 2026-12-24 from `E:\Baldur's Gate II - Enhanced Edition` (`data/SFXSound.bif`,
located via `chitin.key`). These are the sounds the engine plays when a creature **takes
damage**, chosen by damage type. Files renamed from the game's resource names; the original
name is in the table below.

## How it works

`DMGTYPES.2DA` (in `data/patch13.bif`, copied here) has a `SOUND` column the engine reads
(also `ANIMATION1`/`ANIMATION2` for the matching visual effect). When damage of a type
lands, the engine plays that sound:

| File                  | Game resource | Damage type            | Notes |
|-----------------------|---------------|------------------------|-------|
| `hit_fire.ogg`        | `FIRE`        | Fire, magic fire       | visual: FIREH |
| `hit_piercing_?.ogg`  | `HIT_01?`     | Piercing               | `?` = the target's armor-class letter (A–E here) |
| `hit_slashing_?.ogg`  | `HIT_02?`     | Slashing               | armor letters A–D |
| `hit_crushing_?.ogg`  | `HIT_03?`     | Crushing               | armor letters A–D; STUNNING uses `HIT_03A` |
| `hit_missile_?.ogg`   | `HIT_04?`     | Missile (bows, slings) | armor letters A–D |
| `hit_electricity.ogg` | `HIT_05`      | Electricity            | no armor letter |
| `hit_cold.ogg`        | `EFF_M46`     | Cold, magic cold       | visual: COLDH |
| `hit_magic.ogg`       | `HIT_07`      | Magic                  | |
| **no file**           | **none (`*`)**| **Acid, Poison**       | **no damage sound in this game's data** |

The `_alt` files are the game's `...1` suffix variants (e.g. `HIT_01A1`): alternates the
engine can pick in some situations. (The GemRB reference implementation never plays them —
every call passes `suffix = false` — so exactly when the engine uses them is unverified.)

Included but **not referenced** by `DMGTYPES.2DA`:

- `unused_hit06.ogg` (`HIT_06`) — a **second, different cold sound** (verified: not the same
  recording as `EFF_M46`, 1.90 s vs 2.04 s). The table points cold at `EFF_M46` instead, but
  GemRB's engine reference still maps cold damage to `HIT_06` (inherited from upstream), so
  this is the legacy cold-hit slot from the older scheme. If a cold sound sounds familiar,
  it may be this one.
- `unused_hit09.ogg` (`HIT_09`) — unused, purpose unknown.

## Format

The Enhanced Edition re-encoded the original 22 kHz WAV sounds to **Ogg Vorbis, 22050 Hz**
(mono except `hit_fire.ogg`, which is stereo). Each file is 0.4–2 s. They play in any
Ogg-capable player (VLC, foobar2000, `ffplay`).

Note: `tools/package.ps1` only copies `sounds\*.wav` into the mod's release zip, so these
`.ogg` files stay out of the package.

`needle_thread.ogg` isn't from Baldur's Gate II. It's the sound of the Needle and Thread (`[sound] needle_sound`) and ships as
`pst_forever\assets\needle\PFNEEDLE.WAV` next to the item that plays it, both made by `tools/make_needle.py`.

`cleave.ogg`, `concussive_blow.ogg`, `fireball.ogg`, `maim.ogg`, `mighty_strike.ogg`, `pullback.ogg`, `shoot.ogg` and `sunder.ogg` are the weapon
actions' (`[gameplay] weapon_actions`). They ship as they are, copied to `data/override/PFSND*.WAV` (the engine reads Ogg behind a .WAV name);
`fireball.ogg` plays as Ignus throws Flare or Fire Blast, the others when the blow lands. `tests/tools/test_weapon_actions.py` has the list and checks that both agree.

`buff_wear_off.ogg` and `paralyze.ogg` aren't from Baldur's Gate II either (`[sound] wear_off`, `paralyze`). The `.wav` next to each is
the same recording 10 dB quieter, so it fits the mod's other sounds; that one ships.

`turn_based_enter.wav` and `turn_based_exit.wav` (the combat mode button's sound for each way) were raised 4 dB on 2026-12-30: as taken
from Baldur's Gate 3 they peaked at -5.7/-5.8 dBFS and sat 2 to 5 LU below the game's own menu toggle sounds (`INT_01`, `INT_02`), so in the
game they sounded quiet. They now peak at -1.7/-1.8 dBFS and measure -21.3/-18.7 LUFS. Made with:

  ffmpeg -i sounds/turn_based_enter.wav -af volume=4dB -c:a pcm_s16le sounds/turn_based_enter.wav.new

then `python -I tools/make_ui_sounds.py`.

## Turn Undead

`turn_undead.ogg` is `ACT_06` from `E:\Baldur's Gate II - Enhanced Edition` — the one sound the
engine's turn undead code plays (the button, a successful modal turn and opcode 334's effect all ask
for `ACT_06`; `CGameSprite::FeedBack` uses ACT_07/ACT_09 for hiding and traps, not here). PST:EE
ships no `ACT_06.WAV`, which is why the ability is silent. IWD:EE at
`E:\Icewind Dale Enhanced Edition` has the same recording at a lower bitrate.

It is installed as `data/override/ACT_06.WAV` (Ogg Vorbis behind a .WAV name, like the mod's other
override sounds) and ships in both the Windows and Linux packages. `tests/tools/test_turn_undead_sound.py`
checks that the override is the recording. The `SPTURNI2.VVC` visual effect also has an `AFT_M11`
WAVC, but the modal turn undead does not use that VVC, so it is not included.

The picture on a turned creature, `data/override/SHAIR.BAM`, comes from the same game (opcode 141 asks for it; PST:EE ships none).

## Extracted with

`D:\pst-ee-forever\build\tmp\bg2_extract_sounds.py` — reads `chitin.key` (EE KEY format),
finds each resource in its BIF (BIFF V1: 16-byte file entries, locator bits 0-13 = the key's
resource index), writes the bytes with the names above. The key type code says "WAV" (0x004)
but the content is Ogg.