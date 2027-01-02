# Baldur's Gate II status effects

`[statusfx] bg2=1` (on by default, under **Baldur's Gate II status effects** on the FX page) attaches Baldur's
Gate II's own visual effects to creatures: the engine's VVCs `PFG2HORR` and `PFG2CONF`. The engine draws their
BAMs and plays their sounds; the lighting and HD-spell-effect modules see them like any other effect. Turning
it off restores PST Forever's own fear and confusion particles. The `fear` and `confusion` sub-switches still
gate the matching ring, and poison is not part of this option: it always keeps PST Forever's own venom effect.
The other states this module draws (stun, blindness, silence and paralysis) have no BG2 animation and keep the
PST Forever effects. `[statusfx] size` scales the module's own particles; the BG2 rings use their native size.

The game data is read by `tools/import_bg2_statusfx.py` (`--game` defaults to the GOG BG2:EE folder):

| effect | BG2 source | frames | timing |
|---|---|---|---|
| horror | `CDHORROR` / `SPMINDAT.BAM`: the ring over the head | 30 | loop, 15 fps |
| confusion | `SPCONFUS` / `SPCONFUS.BAM`: the ring of birds | 20 | loop, 15 fps |

BG2's `SPFEAREF` (the face on the ground) and `POISON`/`SHAcid` (the green cloud) are deliberately not
imported. The option uses the two overhead rings only.

The script writes into the mod:

- `override\PFG2HORR.VVC/.BAM` and `override\PFG2CONF.VVC/.BAM`. The VVCs keep BG2's animation and display
  flags; their BAM, graphic and sound references are renamed to `PF` names, and the vertical offset is raised
  from BG2's 32 to 64 so the ring sits on top of the head in PST's sprites (the old statusfx particles' head
  point). The BAMs are rewritten as uncompressed BAM V1 with the same frames, cycles and palette.
- `override\PFG2HORR.WAV` / `PFG2HORL.WAV` (`EFF_M15` / `AFT_P13`) and `override\PFG2CONF.WAV` /
  `PFG2CONL.WAV` (`EFF_M16` / `AFT_M12`). Both the start and the looping layer are copied and referenced by the
  VVC; the module plays no separate sound.
- `assets\hires\effects\PFG2HORR.HDS` / `PFG2CONF.HDS`, every frame at 4x with straight alpha and a small
  margin. With `[hires] effects` on the engine draws these instead of the original BAM; without it, or with
  `PSTF_HIRES=0`, it draws the original BAM. They ship in the base mod's HD effect folder and are not a
  separate download. The upscale is 4x Lanczos, not the SeedVR2 output of BG2-HD-Visual-Project.
- `assets\vfx\vfxmod.tsv`, one light row per frame, in the same format as the generated `vfxauto.tsv`. The
  lighting module loads it after `vfxauto.tsv` and uses it when a BAM/cycle/frame is not there. It respects
  `[lighting] fx_lights`; the additive engine draw is also captured for `[lighting] bloom` like any other
  additive spell effect. With lighting off, the VVC still draws normally.

The rings are engine VVC children of the creature, not a statusfx particle. The module snapshots the
creature's VVC children and lets the existing anchor pass move its new ring in front of the head; it removes
the ring when the STATE bit (or the matching sub-switch) ends. `size` does not scale an engine VVC, and the
rings have no motion map (`.HDM`) for `[smooth] effects`.

The option's preview is `data/config_media/statusfx_bg2.mp4`; `tests\ingame\statusfx_bg2.lua` is the in-game
check (the engine VVC counts, the live `statusfx.bg2` A/B, the HD frames and the lighting glow/light counts).
`tests\ingame\statusfx_confusion.lua` covers the real Confusion spell and the confusion sub-switch.
`PSTF_StatusFxBg2([quiet])` reports `bg2`, `assets`, `hires`, `vvc`, `bam`, and the current ring counts `H`/`C`.

## What else BG2 has, and what PST Forever does not

BG2's status art is mostly a small set of VVCs that a spell attaches with opcode 215. Checked against the
BG2:EE 2.6 `SPELLS.BIF` and `SPELANIM.BIF`:

| BG2 status | BG2 resource | In PST Forever now |
|---|---|---|
| Horror / fear (ring) | `CDHORROR` (`SPMINDAT`) | ported, this option |
| Horror opening face | `SPFEAREF` | not imported; the option only uses the loop ring |
| Confusion / Chaos | `SPCONFUS` (some variants use `SPFLESHS`) | ported, this option |
| Poison / Dolorous Decay / Dark Taint | `POISON` (`SHAcid`) | not part of this option; PST Forever's own venom stays |
| Charm Person, Charm Animal, Domination, Dire Charm | `SPNWCHRM` | no charm visual; gap |
| Feeblemind | `SPMINDAT` | no feeblemind visual; gap |
| Hold Monster | `SPMINDAT` (same mind ring as the horror loop) | not used; Hold Person, Paralyze and the engine's HELPLESS state have no VVC of their own and keep PST Forever's paralysis glow |
| Iron Skins / Stoneskin | `SPSTONES` (210 frames) | not drawn by statusfx |
| Magic Resistance | `MAGRES2` (`SPARMOUR.BAM`); `MAGRES` and `MAGRES4` are also used by other spells | the "Spell resisted" mantle is PST Forever's; BG2 has no equivalent reaction visual |
| Aura of Fear / Aura of Flaming Death | `SPMINDAT` / `SPAURAFB`, `SPAURAFD`, `SPAURAFF` | not in PST Forever |
| Prayer variants | `PRAYERB`, `PRAYERG` | not in PST Forever |
| Stun, Blindness, Silence, Sleep, Haste, Slow, Web, Deafness | no persistent VVC attached to the creature; the spells use colour glows/tints, portrait icons and their projectiles/area art | custom effects remain, where PST Forever has one |
| Power Word: Blind / Silence, Glitterdust | `SPPOWWRD` / `GLDUSTH` | one-shot spell art, not a lasting status loop |

The most direct follow-ups are `SPNWCHRM` for the Charmed state and `SPMINDAT` for Hold Monster/Feeblemind;
the first is a true gap, the second would approximate Hold Person and paralysis because BG2 itself only uses
it for some of those spells.

## Limits of this port

- Only horror and confusion are ported. The face and poison cloud are intentionally left out, as are the
  statuses BG2 does not implement as lasting overhead VVCs.
- The rings sit at the module's chosen offset (z 64), not BG2's original placement, and they use BG2's native
  size rather than `[statusfx] size`.
- The HD frames are a 4x Lanczos upscale, not the AI upscale found in the separate BG2 HD Visual Project.
  That project has no upscaled `SPMINDAT` or `SPCONFUS` to reuse.
