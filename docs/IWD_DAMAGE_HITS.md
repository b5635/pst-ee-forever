# Icewind Dale damage hit visuals

`[statusfx] damage_iwd=1` (on by default, under **Icewind Dale hit visuals** on the FX page) plays Icewind
Dale: Enhanced Edition's damage-type hit animations and sounds when a creature takes fire, cold, electricity
or acid damage. Turned off, those hits use PST Forever's own particles. The damage hit effect option
(`statusfx.damage`) and the hit light (`statusfx.damage_light`) still apply.

The sources are the rows of Icewind Dale's `DMGTYPES.2DA` (`FIRE`, `ELECTRICITY`, `COLD`, `ACID`; `MAGICFIRE`
and `MAGICCOLD` use the fire and cold art again):

| damage | row | hit VVC / BAM | lingering BAM | sound |
|---|---|---|---|---|
| fire, magic fire | FIRE | `FIREH` | `FIREL` | `MISC_01C` |
| electricity | ELECTRICITY | `ELECTRH` | `ELECTRL` | `MISC_02C` |
| cold, magic cold | COLD | `COLDH` | `COLDL` | `EFF_M46` |
| acid | ACID | `ACIDH` | none | `EFF_M47` |

Acid has its own hit animation, `ACIDH` (ported as `PFACIDH`), so Melf's Acid Arrow hit animation is not
needed. The other hit animations have no Icewind counterpart for poisoning or stunning; those two keep PST
Forever's own particles.

`tools/import_iwd_damage_hits.py` copies the VVCs, BAMs and sounds from the Icewind Dale key into
`data/override/`, with every resource prefixed `PF` (the VVC's BAM reference is renamed too), and writes the
per-frame light rows into `data/vfxmod.tsv`. It keeps rows other tools put in that file (the BG2 status
effects). The module patches the engine's `DMGTYPES` `ANIMATION1`/`ANIMATION2` rows only while it plays a
hit, calls `CGameSprite::StartSpriteEffect`, and anchors the hit VVC over its owner (`engine/damage_hits.*`).
When the switch is off, the rows are restored to the game's own.

- **HD:** `data/hires/effects/PF*.HDS` (the seven hit and lingering BAMs, a 4x `tools/hires/farm.py`
  upscale) ship with the base mod and are copied to the game by deploy and package. With `[hires] effects`
  on the engine draws them; off, it draws the original BAMs. They are not in the separate HD effects
  download.
- **Light/glow:** the additive VVC draws are captured by the lighting module for bloom/glow, and the rows
  in `data/vfxmod.tsv` give each frame its colour, strength and position for the dynamic light. The damage
  hit light (`statusfx.damage_light`) is separate and still flashes in the hit's colour.
- In-game test: `tests\ingame\statusfx_iwd.lua` (the default hit, the live switch, particles, the acid hit,
  the hit light and, when HD effects are on, the acid HD draw). `tests\ingame\effects_anchor.lua` covers the
  z-order. Probe `PSTF_StatusFxIwd()`.
