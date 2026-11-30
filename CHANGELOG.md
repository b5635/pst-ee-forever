# Changelog

Every release of pst_forever. The release workflow (`.github/workflows/release.yml`) puts the section of the
pushed tag (`## vX.Y.Z`) at the top of the GitHub release notes; a tag without a section here fails the release.
New ini keys get their defaults when you deploy or run `pst_forever_config.exe --upgrade` (your values are kept).

## v0.1.4 - 2026-11-29

### Added
- **Wounds and blood drips** (`[gore] wounds`, `wound_strength`, `drips`): creatures that bleed get bloodier as
  their HP falls (from 90 %) and drip blood below 60 %. Bone, metal and other non-bleeding creatures stay clean.
- **Damage-type hit effects** (`[statusfx] damage`, `damage_light`): fire burns, frost and rime, electric shocks,
  acid, poison and stunning hits each get their own particle effect and a short light flash.
- **Spell cinematics** (`[cinematic]`): the interface stays on screen while a big spell freezes the world
  (`keep_ui`), spell camera zooms can be skipped (`no_zoom`), and the solid full-screen flashes are drawn
  see-through (`soft_flash`, `flash_strength`, 70 % by default).
- **New turn-strip and HUD art**: green/red enamel action gems and a turning hourglass on the turn strip,
  BG3-style HP and movement bars in an iron frame.
- **WASD key bindings** button in the options window (`pst_forever_config.exe`, also `--keymap`): W/A/S/D scroll
  the map, Mage Spells moves to B, Character Stats to R, Attack to F, Always Run to Z.

### Changed
- **Turn-based: hidden enemies stay out of fights** (`[tbc] start_sees`): hostiles behind walls or closed doors
  no longer start a fight or join one unless they are already fighting the party.
- **Turn-based: the enemy AI only chases what it can see** (`[tbc] nudge_sees`).
- **Turn-based: quick actions are free** (`[tbc] instant_free`): instant and cosmetic script actions, equipping,
  and similar actions no longer use up a creature's turn; running spends movement like walking.
- **Combat text**: only a weapon hit's numbers add up into one; spell, script and heal numbers show one by one
  (each Magic Missile bolt has its own number).
- **Lighting**: solid objects (trap darts, blades, spikes, rubble, thrown skulls, gore, machinery, the move
  marker) no longer glow; Vampiric Touch keeps its glow. Nordom's bolts are drawn solid.
- Hotbar slots have a black background.

### Fixed
- **The Nameless One's death in a fight**: he now gets up at his revival point as in the real-time game instead
  of standing up on the spot and dying again.
- Walkers no longer wiggle in place when a crowd blocks their path (`[tbc] smart_paths`).
- Enemies with no feet left no longer wait for the turn limit while they re-queue their chase (`[tbc] stranded_end`).
- A neutral creature whose script chose nothing stands still instead of being pushed into attacking
  (`[tbc] neutral_stands`).
- A creature's Attack after a timed cosmetic action (e.g. Recoil) no longer lands a turn late.
- Cutscenes started during a fight hand control back at once (`[tbc] cutscene_handback`); loading a save,
  teleporting the party or raising a dead creature mid-fight no longer leaves anyone stuck.
- A crash inside the turn-based module ends its fight cleanly instead of leaving creatures frozen.
- Wound overlay no longer flickers on animation frames without a frame header.

## v0.1.3 and earlier

See the [GitHub releases](https://github.com/b5635/pst-ee-forever/releases) for their notes.
