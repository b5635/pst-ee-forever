# Changelog

Every release of pst_forever. The release workflow (`.github/workflows/release.yml`) puts the section of the
pushed tag (`## vX.Y.Z`) at the top of the GitHub release notes; a tag without a section here fails the release.
New ini keys get their defaults the next time the game starts or the options window opens (your values are kept).

## Unreleased

### Fixed
- **Screen shakes last as long as they should** (`[smooth] screen_effects`, on by default). With the smooth frame rate
  they were over several times too soon, and so was the fade between menus.
- **Edge scrolling is even** (`[smooth] edge_scroll`, on by default). Moving the view with the mouse at the screen edge
  now goes at the same speed in every direction and at any frame rate, like the scroll keys already did.
- **Pausing no longer restarts a fight.** The game turns its clock back a tick when it pauses, for example when you
  right-click a spell on the hotbar to read it. The mod could take that for a loaded save: the fight ended and
  began again with new initiative rolls.
- **Right-click works on every hotbar button.** With exactly 12 spells or abilities in a list, the last one
  showed no description.
- **Hidden creatures stay hidden.** While the game isn't drawing a creature (a script hid it, or a big spell is
  playing), the mod no longer draws blood, status effects, lights or text for it, and it can't start a fight.
- **Save banners name the right save.** Saves against death and polymorph were mixed up: a creature that made its
  save against a knock-down showed "(Polymorph)", and a failed one showed the wrong roll. Only the text was wrong,
  the engine always rolled the right save.

### Added
- **HD portraits** (`[hires] portraits`, on by default). The paperdolls in the inventory, the portraits on the character
  sheet and the animated faces on the bottom bar, all upscaled. You need the portrait files in
  `pst_forever\assets\hires\portraits`; without them you see the originals.
- **Smoother faces** (`[smooth] portraits`, on by default). With the HD portraits in, the faces on the bottom bar move at
  60 frames a second instead of 15.
- **Smoother spell effects** (`[smooth] effects`, on by default). HD spell effects (`[hires] effects`) move between their
  pictures at the full frame rate. Without the HD effect files nothing changes.
- **Dialogue effects reach your 7th and 8th companion** (`[party] player_series`, on by default). When a dialogue
  does something to the party one by one, like the wish scroll healing everyone, the last two members no longer
  miss out.
- **A party check before every save.** If the join order and the portraits ever disagree, the mod puts them right
  before the game writes the save, and notes it in the log.

### Changed
- **No more gray spot on the floor under missiles** (`[cinematic] floor_light`). Magic Missile and five other spells drew
  one. Set it to 1 for a spot in the missile's colour, or 0 to get the gray one back.
- **The chance to hit is the real one** (`[tbc] hover_engine_hits`, on by default). The number next to the cursor
  now comes from the game's own attack roll instead of THAC0 and AC alone. It counts luck, armor against your
  weapon's damage type, range, invisibility, weapon bonuses and an armed Trip.
- **Updating no longer resets your settings.** The zip doesn't ship `pst_forever\pst_forever.ini` anymore. The
  mod writes it the first time the game starts (or when you open `pst_forever_config.exe`), and after an update
  it adds any new options with their defaults and leaves your values alone. The previous file is kept as
  `pst_forever.ini.bak`.

## v0.1.7 - 2026-11-30

### Added
- **Install warnings in the options window.** A band at the top of `pst_forever_config.exe` tells you when
  `Torment.exe` isn't the GOG 3.2.2.0 build the mod needs (and says so plainly if it's the old 32-bit one), or
  when lighting is on but `pst_forever-assets.zip` isn't installed.

### Changed
- **Lighting turns itself on once the assets are there.** `[lighting] enabled` now defaults to 1. Without the
  assets download it stays off, same as before, so nothing changes until you unzip it. An ini you carried over
  keeps its old value: if yours says 0, switch lighting on once in the options window.

## v0.1.6 - 2026-11-30

### Added
- **Better keyboard scrolling** (`[smooth] key_scroll`, on by default): the camera moves at the same speed in
  all eight directions and stays smooth at any frame rate. Rolling from one key to another no longer drops a
  press, and with two opposite keys held the last one wins. In vanilla, up/down is slower than left/right and
  some key combinations get ignored.

### Changed
- **Creature shadows stay on the floor by default.** `[lighting] creature_shadows` is now off, so a shadow
  passes under the creatures standing in it without darkening them with a hard edge. If you carried an old ini
  over, it keeps your old value, so set it to 0 yourself (ini or options window).

### Fixed
- **Shadows in crowds** no longer turn into dark blocks over the floor and the creatures behind. Each shadow
  now comes from its own creature's silhouette.

## v0.1.5 - 2026-11-30

### Added
- **Shadows from torches and spells** (`[lighting] point_shadows`): a creature near a light casts a figure shadow
  pointing away from it, longer the lower the light. These replace the old grainy ones. Ignus counts too: at
  night his fire throws everyone's shadows away from him, though he doesn't cast one himself.
- **Lights fill shadows** (`shadow_fill`): torchlight and spell light now brighten the floor inside a creature's
  shadow instead of getting dimmed by it.
- **Creatures shade each other** (`creature_shadows`): someone standing in another creature's shadow gets darker
  where the shadow covers them.

### Changed
- **Creature shadows look like actual figures now.** Before, you got a dark blob at the feet next to a thin
  line. The line was the sprite squashed flat along the light. Now the sprite gets laid on the ground facing
  the light, so the shadow keeps its width and you can make out the head, arms and legs, whichever way the
  light falls. Creatures that cast one don't get the blob anymore. The blob stays for areas with no main light.
  New key `key_shadow_blur` (0 = hard edge). New defaults: `key_shadow_strength=75`, `key_shadow_length=95`,
  `contact_shadow_strength=45`, `contact_shadow_size=18`. If you carried an old ini over (deploy or
  `--upgrade`), it keeps your old values, so change these by hand to get the new look.
- **No more blood painted on sprites.** It sat still while the sprite moved and looked pasted on. Hurt
  creatures now drip on the floor instead, starting at 75 % HP (was 60 %) and up to 5 drops a second (was 3).
  `[gore] wounds` and `wound_strength` are gone; `drips` still turns the drops off.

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
