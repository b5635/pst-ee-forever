# Changelog

Every release of pst_forever. The release workflow (`.github/workflows/release.yml`) puts the section of the
pushed tag (`## vX.Y.Z`) at the top of the GitHub release notes; a tag without a section here fails the release.
New ini keys get their defaults the next time the game starts or the options window opens (your values are kept).

## v0.7.5.2 - 2027-01-01

### Added
- **Baldur's Gate II status effect animations.** Fear and confusion can now show Baldur's Gate II's own overhead ring with its
  sound, instead of PST Forever's particles. The fear and confusion switches still choose which of the two shows. The option
  is on by default on the FX page of both options windows and in the ini as `[statusfx] bg2`; it works at once when changed
  in the game. The HD versions follow the HD spell effects switch and ship with the mod.

### Fixed
- **Acid hits now show the Icewind Dale animation and sound.** Fire, cold and electricity already did; acid hits now show
  Icewind Dale: Enhanced Edition's acid splash and sound instead of the particles, with the HD version included.
- **Weapon actions that hit but whose saving throw succeeds show a smaller hit effect.** Lacerate, Concussive Blow, Sunder
  Armor, Flare and Fire Blast now show a half-size hit and half the sparks when the target saves, and show it once the save
  result is known. The same applies to the blood, fire and fireball effects they trigger.
- **A weapon action's hit no longer shows twice in multiplayer.** When the attacker and the target were on different PCs, the
  target's PC showed the hit at full size first and then again with the save result. Only the target's PC shows it now, also
  when the blow ends the fight or the engine refuses the effect.
- **The options windows no longer think the HD effects download is installed when it is not.** The HD effect files that ship
  with the mod are left out of that check, so the "needs download" note shows again.

## v0.7.5.1 - 2027-01-01

### Added
- **A preview for the Icewind Dale hit visuals.** The fire, cold, electricity and acid hit animations and sounds now show
  in the options window on the FX page.

### Fixed
- **Icewind Dale hit visuals now draw over the creature they hit.** The hit animation was drawn behind the body; it now
  overlays its target and stays behind a creature standing in front of it.
- **A crash of the original game when music stops** (`Torment.exe+47A22D` in the log). If the game asked for silence while no song was
  loaded, it looked up a music file that wasn't there and closed. It now plays silence, and the next song starts as usual.

## v0.7.5 - 2027-01-01

### Added
- **Icewind Dale damage hit visuals.** Fire, cold, electricity and acid hits can now play Icewind Dale: Enhanced Edition's
  hit animations and sounds, instead of PST Forever's own particles. This is the default. The switch is on the FX page of both
  options windows and in the ini as `[statusfx] damage_iwd` (off = the particles). Every hit still lights the scene when the
  light option is on, and the HD versions follow the HD spell effects switch and ship with the HD effects download.

### Fixed
- **Neutral and allied NPCs no longer act on your turn.** A neutral fighting beside you (like the Hive thugs who join the
  fight) or another friendly NPC now takes its own turn where its initiative puts it, before or after the party; it no
  longer joins the party's shared turn or a swarm. In multiplayer, everyone needs this version.

## v0.7.4 - 2027-01-01

### Fixed
- **Updating from v0.7.3 now works.** The update check of v0.7.3 could not read a version with four parts, such as v0.7.3.1, so
  it said the release had no zip. This release is otherwise the same as v0.7.3.1.

## v0.7.3.1 - 2027-01-01

### Fixed
- **Buffs no longer run out while you look at the map in a turn-based fight.** The game keeps the world running behind the map screen, so a
  30 second buff was gone after 30 seconds there, and creatures could go on with their turn. The fight now waits on the map as it does in
  the other menus.
- A curse like the crypt priest's no longer seems to end when you open the options or another menu. Its icon disappeared and the fade sound
  played, but the curse itself was still on you.
- Going through about nine menu screens in a row no longer ends a turn-based fight and starts it over with new initiative.

## v0.7.3 - 2027-01-01

### Added
- **Volumetric fog.** The ground fog has depth now. Torches, spells and Ignus light it from where they stand, so it glows around them, and
  walls and people cast shadows through it. You'll see it best at night near a light. `[atmosphere] volumetric`, on by default, on the
  Atmosphere page of both options windows, with a slider for how strongly lights show in the fog. It works at once when you change it in
  the game. Turn it off to get the flat fog back, for example if foggy places run slowly on your PC. It needs the lighting pack, like the
  rest of the fog.
- **Dust and embers.** Small things drift in the air now, different in every area: dust in the Mortuary and other old rooms, soot over the
  Lower Ward, dark ash in Baator, grit on the wind around Curst, spores in Ravel's maze. Embers rise from torches, furnaces and other fires.
  It's very faint on purpose. `[atmosphere] particles`, on by default, on the Atmosphere page of both options windows, with a slider for
  the amount. You can change it while you play. It needs the lighting pack.
- **Gibs.** A melee blow that leaves a creature below -8 hit points tears it to pieces, by Baldur's Gate II's own rule and with its art. The
  pieces trail blood, leave stains and lie there until the corpse goes. Skeletons, golems and other hard bodies break apart instead. Never
  your own party. `[deaths] gibs`, on by default.
- **Petrified creatures turn to stone.** They go gray, stand for a few seconds, crack and fall to rubble. `[deaths] petrify`, on by default.
- **Elemental deaths.** Cold freezes the body until it shatters, fire burns it black, lightning chars it and it twitches, acid rots it away.
  The element only has to deal the killing blow. `[deaths] elements`, on by default.
- All three work at once when you change them in the game. The HD spell effects download will have the pieces in HD.
- **A guide for making your own voices** for the journal, quests, bestiary, biographies, items, spells and examine texts: `docs/VOICING.md`. Its
  script lists every text the mod can read and turns your recordings into a mod you can install.

### Changed
- Shorter descriptions in both options windows, in every language. Lines that repeated themselves or told you the obvious are gone.
- Fire hits are smaller, with a bit more smoke than flame.
- Cold hits throw chips of ice in place of the crystal shards.
- The HD pictures of items on the ground lost their thick black outlines and look like the originals again (HD creatures download).

### Fixed
- The game crashed after a long session. The engine numbers everything it creates (sparks, missiles, creatures) and closed once it ran out of
  numbers after 32767 of them. It starts over now.
- Active portals threw sparks for every drawn frame, about four times too many at 120 fps or more. They're back to the original rate. Those extra
  sparks also made the crash above come much sooner, for example in Ravel's maze.
- Bleeding from Lacerate and Rend no longer plays a weapon hit sound every turn.
- Multiplayer: the part that shows spells on the other players' screens didn't start when turn-based combat was on.
- Damage effects could be drawn behind the creature that was hit. They show on it now, and whoever stands in front still covers them.

## v0.7.2 - 2026-12-31

### Added
- **Turn Undead.** Priests you make in the character maker get a new button next to Run, Withdraw and Block in turn-based fights. It takes
  your action and uses the engine's own turning on every undead foe near you that you can see. Turned ones run for one round per level of
  the priest, and much weaker ones are destroyed. An evil priest takes control of those instead, and they fight for you for 12 rounds.
  Point at the button to see how far it reaches and whom it could affect. It's greyed while no undead is close enough, so you can't waste
  your action. Not for Fall-From-Grace. `[tbc] turn_undead`, on by default, under Maneuvers. You can switch it while you play.
- **Footsteps in combat.** The game has a hidden setting that silences footsteps as soon as a fight starts, and it's on unless you change it.
  You can now turn it off: "Disable footsteps in combat" on the Sound page of both options windows, and it's part of the recommended setup.
  It works at once when you change it in the game.

## v0.7.1 - 2026-12-31

### Added
- **Weapon actions.** In turn-based fights each kind of weapon has two special attacks, like in Baldur's Gate 3. Axes get Cleave and Lacerate,
  hammers Mighty Strike and Concussive Blow, clubs and maces Sunder Armor and Concussive Blow, Dak'kon's blade and other swords Cleave and Mighty
  Strike, daggers and punch daggers Precise Strike and Lacerate, fists and Fall-from-Grace Flurry of Blows and Concussive Blow. Ignus has Flare and
  Fire Blast, Morte Chomp and Rend, Nordom Steady Shot and Piercing Shot. Pick one on the hotbar and attack: it counts for the first attack of the
  round. Each has its own 2 uses until you rest. Rings show who Cleave and Piercing Shot will hit, and enemies use them too. Creatures without weapons have
  one: Rend for claws, Chomp for teeth and Brutal Slam for heavy bodies, up to 3 times when they have many hit points. Every action's
  hit has its own burst of light and sparks: blue when it leaves a penalty, gold when it doesn't. Lacerate and Rend spray blood, Ignus' two set
  the target ablaze, Morte's Chomp snaps shut in two rows of sparks, and Nordom's shots fly as bolts of light. `[gameplay]
  weapon_actions`, on by default, on the Gameplay page. The text over the target says how it went, as for Trip ("Cleave: Missed", "Failed" or "Success"), and whatever stays
  on it (bleeding, worse THAC0 or AC) shows as a status icon with the rounds left.
- **Uses left on every hotbar button.** Spells show how often they're memorized, items how many you have or how many charges are left, and
  weapon actions their uses. A button without a limit shows nothing. `[tbc] bar_uses`, on by default, under Combat HUD. Off hides the numbers
  on all of them.
- **A ring under a single target.** Point at someone with an attack, a spell or an item that takes one creature and they get the same ring as in
  an area spell: amber for enemies, green for a friend you help, red for a friend you'd hurt. `[spellarea] single`, on by default, under Spell
  area preview.
- **One banner per saving throw.** Some spells check the same throw more than once with different penalties. Litany of Curses did, so you could
  see a failed and a successful save at the same time. Now it's one banner, and it says failed if any part of the spell got through. `[tbc]
  save_merge`, on by default, under Saving throw banner.
- **Rogues start fights hidden.** When a fight starts, every thief in your party tries to hide, as if it were dark and nobody had seen them
  yet. It's the game's own stealth roll with its best odds (a skill of 40 hides 60% of the time, 80 nearly always), so a skilled rogue can open
  with a backstab. Works for part-time thieves like Annah, in real time and in turn-based fights. `[gameplay] rogue_stealth`, on by default, on
  the Gameplay page. You can switch it while you play.
- **A die for hiding.** When someone tries to hide, the same tumbling die and sounds as for a saving throw show whether it worked. `[tbc]
  hide_banner`, on by default, under Saving throw banner.
- **Footsteps.** People make a sound when they walk and run, and the ground changes it: stone, wood, dirt, grass, rugs, tombs and water. Chain
  and plate armor clink with every step, going by the armor a creature already sounds like when it's hit. Whoever floats, flies or crawls makes no
  sound, such as Morte, Ignus and the dabus. The game could always play footsteps, it just shipped without the sounds; these are from Icewind
  Dale. `[sound] footsteps`, on by default, on the Sound page of both options windows. Takes effect the next time the game starts.
- **The Needle and Thread has a sound.** You hear it when anyone uses one. Used from the inventory, it plays when you close that screen. The
  original game is silent there. `[sound] needle_sound`, on by default, on the Sound page, and takes effect the next time the game starts. If
  another mod has changed the item, its version stays and there's no sound.
- **Used items show their name.** Charms, bandages and the rest now show their name over whoever uses them, like a spell does. `[tbc]
  item_names`, on by default, under Floating combat text.
- **You hear effects wear off.** A sound plays when a buff or debuff ends on anyone in your party or in the fight. If several end at once you hear
  it once. `[sound] wear_off`, on by default, on the Sound page.
- **You hear paralysis.** Another sound plays when someone gets paralyzed, friend or enemy, whether by a spell, a ghoul, a trap or a script.
  `[sound] paralyze`, on by default, on the Sound page. You can switch both while you play.
- **The save list opens where you left it.** The Load and Save screens each remember how far down you scrolled, also after you quit, just as
  they already remember your search and order. `[menu] save_scroll`, on by default, under Search and sort your saves.

### Changed
- **The turn-based / real-time toggle sounds are as loud as the game's.** The combat mode button's two sounds were about 4 dB quieter than the
  game's own interface sounds. They are 4 dB louder now; the End Turn button has no sound of its own.
- **Ghouls paralyze for one round.** A failed save now holds the victim for 5 seconds, or 1 lost turn in a turn-based fight. It used to be 30
  seconds.
- **Fewer kinds of enemy items.** Enemies no longer carry Adder's Tears or candies; only mages still have Crunchity Candy. Thrice-Blind Charms are
  now only for wererats, who carry nothing else.
- **Enemies carry items less often.** A level 1 or 2 enemy now has something about 1 time in 4 (it was 85%), and the strongest fighters about 2 in
  3 (it was nearly all of them). The Gameplay page and the website show the new chances.
- **Enemy items moved to the Gameplay page.** The switch, both sliders and the table are now on the Gameplay page in both options windows. The
  Enemy items page is gone.
- **Enemies decide to run before they move.** In turn-based fights an enemy whose target is too far to walk to now runs from the start of its
  turn. It no longer walks as far as it can, runs, and then stops.
- **No attack cursor without an action.** Once your character has used their action for the turn, pointing at an enemy shows the normal cursor and
  no hit chance.

### Fixed
- **Stealth lasts in turn-based fights.** A hidden character became visible after 3 turns and the game's next stealth roll came many turns too
  late. Now it rolls at the start of the turn in which those 3 rounds are up, and only then: during a long turn the game used to roll again
  every 15 seconds.
- **Hidden characters provoked attacks of opportunity.** Someone in stealth can now walk away from an enemy without getting hit for it.
- **No Guard button on the hotbar.** The game's own Guard button still showed up outside of fights. It's gone now.
- **The hotbar was slow to follow.** Outside of fights it took up to a second to show the buttons of the character you selected. Now it changes at
  once.
- **Walks follow the line you see.** In turn-based fights the movement line and the walk were planned separately, so your character could pass
  somebody on the other side than the line showed, or change course halfway. They now walk along the line.
- **No short stops in a walk around others.** Walking around somebody used to be several walks in a row, with a small stop at every corner. It's one
  walk now, for enemies too. In multiplayer the short stops are still there.
- **Enemies that ran could still attack.** Running takes the action, but an enemy that ran around someone to reach you could get its attack back.
- **Your character went for the wrong enemy.** If the way to your target led around somebody, your character could turn to another creature of the
  same kind at the end, even one across the map. They now attack the one you clicked.
- **Puddles no longer darken selection circles.** On wet ground the circles under creatures, the movement line and the target rings keep their
  colour.

### Downloads
- **The lighting and HD packs changed too.** The lighting pack has new height maps for every area, so roofs and domes no longer show
  rectangles in the light. The HD packs have less flicker in sprites, spell effects and area animations. If you use either, download the current
  versions; the new sounds are in the mod zip and need nothing extra.

## v0.7.0 - 2026-12-30

### Added
- **Enemies use items.** The people you fight can carry charms, bandages, candies and tricks by their level and class, and they use them: a
  healing item when they are badly hurt or an ally is worse off, protection, strength or luck when you come close, and Adder's Tear, Thrice-Blind
  Charm or Murk on your party. Dustmen carry lesser embalming charms and jars of embalming fluid and use them on the undead; githzerai carry
  Whispering Flasks. Ghouls and other undead, fiends, animals and constructs never do. Works in real time, and in turn-based fights it takes
  their action; real time does not use items while a turn-based fight is running. The Enemy items page in both options windows and on the website
  shows who can carry what and how likely it is, with the game's own item icons. By default you find 25% of what they didn't use, from never to
  always. The idea is from Sword Coast Stratagems. `[gameplay] enemy_items`, `enemy_items_chance`, `enemy_items_recover`, on by default.
- **Faster voices.** A slider on the Voice page of both options windows makes spoken lines quicker, up to twice as fast, without making the
  voices sound high-pitched. Dialogue, examine lines, biographies, quests, the journal, the bestiary, items, spells and the read-aloud panel all
  count. Battle cries, companions' short answers, videos and music keep their speed. `[voice] speed` in percent, 100 by default (as recorded).
- **The camera shows who gets hit.** When Ignus, Nordom or anyone else attacks from afar or casts a spell on their turn, the camera moves so you see
  both them and their target, and neither is hidden behind the portraits, the turn order or the bottom bar. If you already see both, it stays where it
  is. It's a switch under Camera follows the turn on the Combat page. `[tbc] camera_action`, on by default.
- **Fire elementals burn like Ignus.** The ones from Planescape Torment: Encounters light up the ground around them and glow at night. The
  flaming one only casts the shadow of the small figure inside the fire, the rock one casts a full shadow.
- **Odd orders are logged.** In a turn-based fight the mod compares what you clicked with what your character does. If they take another way than
  the line showed or go for somebody else, it's written to `odd_orders.log` in `pst_forever\logs`. Attach that file if you report it.

### Changed
- **The attack die is off by default**, and off in all three presets. Hits, misses and crits still show over the creatures. If you had it on, the
  options window asks once whether you want to keep it. You can turn it back on with Attack dice on the Combat page.
- **Ignus goes out when he's down.** When he dies or gets knocked down, his light and glow fade with his flames, and they come back when he gets up.
  Fire elementals go out when they die.
- **Air elementals from Encounters have no shadow any more.** They're just wind.
- **Critical hits are a bit less bloody.** They throw about a third less blood than before.
- **Morte's taunt says "Taunted".** Litany of Curses used to show as "Stunned" over the target.
- **The insect swarm doesn't glow any more.** Insects aren't light, so Swarm Curse no longer lights up the floor either.

### Fixed
- **Spiritual Hammer no longer floods the floor with blood.** Every blow of it counted as a critical hit. Now it bleeds by the damage it does, like any
  other spell.
- **Effects stay behind whoever stands in front.** The yellow glow of a paralyzed creature, electric arcs, heat haze, frost and Block's shield of light
  used to show on top of a creature standing in front, and Block's shield on top of walls. Blood and poison did the same over Ignus, and over everybody
  with the lighting turned off.
- **Moving the mouse no longer freezes the game for a moment.** The game went through every button on the screen for every tiny mouse move.
  With a fast mouse it couldn't keep up, and the picture stood still for up to half a second, most of all while scrolling at the screen edges. It now looks at
  the newest mouse position once per frame.
- **Fewer stutters.** The game ran at a high frame rate but now and then a single frame took much longer than the rest: at the first attack roll
  of a fight, when the turn order cards came up, when a button or sound of the mod was used for the first time, when Ignus changed his pose, when a journal or bestiary entry
  started to be read aloud, and once a few seconds after a load. Most of that work now happens in the background. You can still
  see a short hitch right after a load and when the music changes.
- **Names and icons go to the right spell.** Prayer, Antimagic Shell and Globe of Invulnerability renew themselves every few seconds, and the mod
  took each renewal for a new spell. Armor could show up on the whole party, and Howl of Pandemonium, Acid Storm or Guardian Mantle could show as
  Globe or get no icon. The icons of Globe and Antimagic Shell also stopped blinking in real time.
- **Black-Barbed Shield says its name once** when you cast it.
- **Shroud of Shadows no longer shows as Guardian Mantle after a load.**
- **Swarm Curse bites on time in turn-based fights.** Each victim is bitten at the start of its own turns, also when you cast it at a spot
  on the ground.
- **Poison takes the right number of hit points in turn-based fights.** 20 seconds of it could take 25 instead of 20.

### Known issues
- Outside a fight, a foe that Howl of Pandemonium stuns late can show Acid Storm's icon if you cast Acid Storm right after Howl. Only the icon is
  wrong, the stun is not.

## v0.6.3 - 2026-12-27

### Added
- **Your party can play itself, and it's good at it.** With "Party plays itself" on, everyone takes their own turns in turn-based fights. They
  go for the most dangerous enemy, finish off the wounded, trip, block, cast, heal and use what's in the quick slots, and Raise Dead on a
  friend who falls. It plays by the same rules as you. Before, they only attacked whoever was nearest. `[tbc] auto_party`, off by default.
- **Quieter music under voices.** While a dialogue line, an examine line or a journal, bestiary, quest or biography reading
  plays, the music and the area's background sounds go down, and they come back a moment after the line ends. `[sound] duck`
  in percent, 60 by default (they play at 40 % of their volume), 0 turns it off. A slider on the Sound page of both options windows.
- **Acting ends your turn.** Once your attack, spell, ability or item is over, the turn ends by itself if walking away would provoke an attack of
  opportunity. If no foe could hit you for it, say because you just killed the only one near, you keep your movement and end the turn yourself.
  `[tbc] attack_ends_turn`, on by default. Turn it off to always keep moving afterwards.
- **Wait when you can't rest.** When it's too dangerous to rest, or resting isn't allowed, the game still tells you why. Now you can also wait
  there for 1 to 4 hours. Time passes, but nobody rests: no new spells, and only those who regenerate heal. Not during a fight.
  `[menu] wait_instead`, on by default.
- **Enemy casters throw all their missiles.** Ice Knife, Force Missiles and Elemental Strike give a caster more missiles at higher levels, but
  the original game lets enemies throw only the first. In turn-based fights they now throw every one, so Hezobol's Ice Knife is five
  knives instead of one. If the target dies, the rest go at the nearest foe the caster can see. `[tbc] ai_missiles`, on by default. Turn it off
  for the original game's single missile.
- **Search and sort your saves.** The Load and Save screens get a box above the list: type and only the saves whose name or
  area has those words stay, capitals or not. A switch beside it shows the saves in the game's order, A to Z or newest first. Each
  screen remembers its last search and order, also after you quit. `[menu] save_search`, on by default.

### Changed
- **Attacks start at once in turn-based fights.** A slow weapon used to stand around before each swing, up to two seconds, and an enemy's
  swing could come too late and be lost. Everyone now swings as soon as they're in reach. Hit chance, damage and attacks per round are the
  same, and real-time fights don't change. `[tbc] quick_attacks`, on by default.

### Fixed
- **Bone Charm's picture no longer loops until your next turn.** In a turn-based fight the short pictures and colour glows of charms, bandages,
  tattoos and some spells kept playing until their owner's next turn. They now stop after a second or so, as in real time.
- **Using an item on an ally always takes your action.** If you had to take a few steps to reach them, a bandage or clot charm was free and
  you could use another one in the same turn.
- **Linux: bandages from the inventory no longer crash the game.** The Linux game has a fault that a bandage's colour glow could set off. The mod
  already repaired it for multiplayer, and now does so in single player too.
- **Casters no longer waste their first turn on a punch.** An enemy whose script did some housekeeping first, like calling for help, was told to
  attack by hand before it got to pick a spell. The mod now waits until the script has really made its choice.
- **No more annoyed lines at the start of a turn.** The game took every turn's voice line for a click on the portrait, so after a few rounds
  the Nameless One answered as if you kept poking him.
- **The read-aloud panel no longer flashes up in dialogue.** A bestiary or journal entry that was waiting showed for a split second every time you
  picked a reply. It now stays away until the whole conversation is over.
- **Blocking creatures lower their guard.** Someone who blocked an attack stood frozen in the middle of a swing until their next turn. They now go
  back to their normal stance once the attack is over.

## v0.6.2 - 2026-12-26

### Fixed
- **The volume sliders work for all of the mod's sounds.** Dice rolls, saving throws, resisted spells and the combat mode button always played at
  full volume. They now follow the game's own sliders.
- **Dialogue and menu sounds are no longer quieter or muffled.** Voices in dialogue, rolls, buttons and menus play at the level of their slider,
  wherever the camera is and however far you zoom out. Your party's own answers are never muffled by a wall.
- **The game closes right away.** With directional sound on, it could hang for a couple of seconds after you quit. On Linux, with HD art, it
  could stay open for good.
- **Selection circles keep their colour.** With lighting on, night, shadows and fog darkened the circles under creatures, the movement line and the
  target rings. They now look the way the game draws them.

## v0.6.1 - 2026-12-26

### Added
- **Directional sound.** Sounds in an area come from where they happen, on stereo, headphones, 5.1 or 7.1. The game's own sound library is from 2009 and
  only uses the two front speakers of a 5.1 setup, so the mod brings a newer one (OpenAL Soft). It follows your system's speaker setup, or you pick one on the
  new Sound page of the options. `[sound] surround`, `speakers` and `surround_depth`, on by default.
- **Hear what you see.** How loud a sound is now depends on how far it is from the middle of the screen, so zooming out no longer silences the edges.
  `[sound] screen_distance`, on by default.
- **Walls muffle sounds.** A sound behind a wall or a closed door is dull and quieter until someone in your party can see the spot.
  `[sound] wall_muffle`, on by default.
- **Rooms echo.** The game's files say what kind of room each area is, but the Enhanced Edition ignores it. Halls and dungeons echo again; dialogue
  and music stay dry. `[sound] room_echo` in percent, on by default. This and the two above need directional sound.
- **Locked replies without rolls.** With dialogue rolls off, replies you miss an ability for are still listed in grey, but you can't pick
  them. `[dialogue] show_locked=0` hides them, as in the original game.
- **Skip the roll.** Click the roll panel while the die is rolling and it goes straight to the result.
- **Night torches in the Hive.** Torches and braziers burn in the streets after dark. `[lighting] night_lamps`, off by default, needs the lighting
  pack. `torch_art` picks original pixels or HD.
- **Keys on the hotbar buttons.** Each button shows its key in the corner (F1, C-F1 for Ctrl+F1). `[tbc] bar_keys`, on by default.
- **Level-up icon on the portrait.** `[menu] level_up_corner` moves the small icon from the health bar to the portrait's top right corner. Off by default.

### Changed
- **Locked replies can be read.** They used to show dots; now you see the words in grey. `[dialogue] show_text=0` brings the dots back.
- **The same reply is listed once.** The game often has one reply twice, for a low and a high ability. You now get one line to roll for, and the ordinary
  reply comes back if the roll fails. `[dialogue] one_per_stat=0` lists both.
- **Most options switch on without a restart.** Before, a feature that was off when the game started often needed one. The few that still do are marked with `*`.
- Voice and Sound have their own options pages, and the voice options tell you when the PST Revoiced EE voice pack is missing.
- The button that opens the options in the game now says "Planescape: Torment Forever".

### Fixed
- **Areas from other mods** (tried with Blizzard in Baator): a rare crash while the lighting was being set up is gone, and areas we have no light data for keep
  their painted brightness.
- **Creatures from other mods** no longer pick up traits of an unrelated creature. An Ice Devil threw sparks when hit, and another one burned like Ignus.
- **The Diablo heroes bleed.** Some of them threw metal sparks when they were hit.
- **Blizzard in Baator's bottom bar works with the BG3 layout.** The abilities behind its extra button are on the hotbar too.

## v0.6.0 - 2026-12-25

### Added
- **A version for the native Linux game (beta).** Turn-based combat, lighting, HD art, the bigger party, multiplayer and both options windows,
  for GOG's Linux version 3.2.2. Unpack `pst_forever-linux-v0.6.0.tar.gz` into the folder with `Torment` and start `./pst_forever.sh`. Lighting and
  HD art are the same downloads as for Windows. It has only been run on Ubuntu 24.04 under WSL so far, so please report what
  happens on a real Linux PC or a Steam Deck.

### Fixed
- **Multiplayer: a rare crash after changing a character's look.** The game picked one of the new body's sounds before it knew how many there were.
- **Hotbar keys work, and each button has its own.** The hotbar named its keys from F1 again for every row (weapons, spells,
  items, abilities), and in the BG3 layout pressing them did nothing. Now F1 to F12 press the first twelve buttons on the page you see and
  Ctrl+F1 to Ctrl+F8 the rest. Hold Shift as well to read the description. A key you bound to something else keeps doing that.
- **The item bar no longer turns into the ability bar.** With the classic bottom bar, opening Items (or Weapons or Spells) in a turn-based fight
  showed the right buttons for about a second, then they were swapped for the abilities. The same happened in the BG3 layout if you opened
  that bar with its hotkey.
- **The time shows again when you point at the pause gear.** In the BG3 layout the "Turn-based combat" plaque covered it. The
  plaque now shows the time while the mouse is on the gear.

## v0.5.0 - 2026-12-25

### Added
- **Ground fog.** Low fog hangs over streets, crypts, caves and Ravel's maze. It curls and swells where it lies, and a light wind
  moves it along outside. It hides feet and the bottom of walls, lights up
  around torches, spells and Ignus, and gets thicker at night. Walls and roots that hide your party hide the fog behind them too, and on a closed door it stays at the foot. Houses and shops have none, but the Mortuary, cellars and
  ruins do. `[atmosphere] ground_fog` and
  `ground_fog_strength`, on by default.
- **Haze.** A thin haze hangs in the air, a bit thicker toward the top of the screen, and smoke rises off flames. Smoky places like the Smoldering Corpse have more. `[atmosphere] haze`
  and `haze_strength`, on by default. Both need the lighting pack and have a switch and a slider on the new Atmosphere page.
- **Rain in Sigil.** Now and then it rains in Sigil's streets for 5 to 10 minutes. Drops splash on the ground you can walk on, puddles mirror whoever
  stands next to them, and the stone dries slowly afterwards. The floor under arches stays dry, and it never rains indoors. It has its
  own sound and changes nothing in the rules. In multiplayer the host's game decides the weather for everyone. `[atmosphere] rain`,
  `rain_strength`, `rain_chance` (how often) and `rain_sound` (volume), on by default. It needs the lighting pack too.

### Changed
- **Spells look closer to the original.** Bright HD spells like Spiritual Hammer came out as a white blob with a hard edge. The
  glow now fades out softly, lets the floor show through, and you can see the hammer in it again. Bloom and glow boost are lower too.
- **Creature shadows are lighter.** `[lighting] key_shadow_strength` is 60 (was 75) and `sprite_shadow_strength` 75 (was 100).
  If you still have the old values, the options window offers you the new ones.

## v0.4.2 - 2026-12-25

### Added
- **Companions' pictures beside their biography.** Open a character's Biography on the character screen and their
  bestiary picture, the one the journal's bestiary shows for them, sits in the wheel left of the text, in a framed plate.
  `[menu] bio_picture`, on by default.

### Changed
- **Block has a new look.** The thin rings are gone: taking Block raises a shell of warm light round the whole character
  for a moment, a faceted bubble with a glowing amber rim that flashes as it forms and then fades. A blow that the block
  stops throws sparks on the attacker's side that fall and cool.
- **A blocking character guards against the blow.** Taking Block plays a quick half swing and back. When a character in
  the block stance is attacked, they start their own swing, stop half way and hold it until the block is over. A hit
  that gets through plays their pain as before.
- **Up to 3 copies of the same sound can play together.** It was one, so hits and spells that landed together cut each
  other's sound off. When a fourth starts, the oldest is cut. If you already have the mod, the options window offers you
  the new setting once. `[sound] same_sound_copies`, 1 to 3.

### Fixed
- **Characters no longer hop up a pixel after a walk.** With smooth motion on, the Nameless One and his companions were
  drawn a pixel past the spot they stopped on, and up to a second later they hopped back into place. A character that
  stops is now drawn exactly where the game has it.
- **Multiplayer: Annah is no longer pale blue on the other player's screen.** Her daggers glow, and the other PC painted
  that glow over all of her. Any weapon with a pulsing glow did this. Both players need this version.
- **Multiplayer: a character you made shows its own name in fights**, not "party member 4".
- **Multiplayer: everyone sees the spells now.** The game never told the other players about a cast, so they saw the damage and
  nothing else. Missiles, clouds, shields and the big movie spells now show on every screen.
- **Multiplayer: no more spinning wheel that never goes away.** On the other player's screen a green pinwheel could sit on
  a caster for minutes.
- **Multiplayer: glowing weapons and shields light up the floor for everyone**, and a creature held outside a fight shows it on
  every screen.
- **Multiplayer: looking into a container no longer freezes your game while the others play on.**
- **Multiplayer: the story's special exits work.** With other players in the game, the Lady of Pain could not send you to her
  maze: you came out at the exit's usual place. The maze, the way back out of it and the foundry after the sabotage now lead
  where they do when you play alone, and the party that waits for you at the Fortress of Regrets is counted for everyone.
- **Multiplayer: you get your companion back.** When the story sent a companion away and they joined again, the host ended up
  playing them. They go back to the player who had them.
- **Multiplayer: the Nameless One's death no longer locks the other players out.** He got up, but everyone except the host was
  left without controls.
- **Multiplayer: cutscenes hold everyone.** In a cutscene that began from a conversation, the other players could walk around.
- **Multiplayer: the game-over box says what happened.** It showed random lines from the game's texts.
- **Multiplayer: two copies of the game on one PC no longer crash** when both open the same HD area file.
- **Characters you made have their own picture on the turn order cards.** They used to show the Nameless One's.

## v0.4.1 - 2026-12-24

### Added
- **Party members act together.** When party members are next to each other in the turn order, their turns now run at the same
  time. You still command one at a time: click another one's card at the top, their portrait or the character to switch, even
  while the first one is still walking or attacking. End Turn ends the turn of the one you command and moves you on to the next
  one who isn't done, and the enemy goes once everyone in the group has finished. In multiplayer, players whose characters are
  next to each other act at the same time, each with their own character. `[tbc] shared_turns`, on by default; the host's
  setting counts for everyone.

## v0.4.0 - 2026-12-24

### Added
- **Presets on the Start page.** Both options windows (`pst_forever_config.exe` and the PST Forever button in the game)
  now start with three presets: **Vanilla** (every feature off), **Vanilla with enhanced graphics** (HD art, lighting,
  smooth motion, effects, the new sounds and voices; the game's own interface, texts, combat and rules) and
  **Recommended** (the shipped defaults: turn-based combat, the new interface, everything else). Picking one sets the
  options in one go; each one can still be changed by hand afterwards. Testing switches, key bindings, memory settings,
  the crash fix in `[sound] listen_guard` and the PST Forever button itself are never touched.
- **A ninth party member.** The party now holds up to nine: the Nameless One, all seven companions and one more, for example
  a character you make. Portraits, formations, Reform Party, the save list and the combat interface all have the extra place,
  and the bigger party works in multiplayer too, where the host's party size counts for everyone. `[party] size` goes from 7 to 9
  and stays 8 unless you change it.
- **Multiplayer (alpha test).** It has its own page in both options windows and is off until you switch it on. One player
  hosts, the others join over a direct connection. So far it has only been tried with two players, both on the same PC. The
  menus, the lobby and the crash fixes started out as PSTEE-PassCoop by prwockle. Everyone can pause and resume the game and
  switch between turn-based and real time. The host can take pausing away from a player on the Players screen, which is
  opened from the options screen. The chat bar can be dragged anywhere by its tab and stays where you put it.
- **Rolled abilities in the character maker.** Like in Baldur's Gate and Icewind Dale: reroll as often as you like, store a roll
  and get it back later, and move points around. A fighter with 18 Strength also rolls the 18/xx part.
- **Spell picking with icons.** Mages and priests in the character maker pick their spells from a grid of icons, one spell level at a time.

### Changed
- **Fighters can put three points into one weapon.** The character maker stopped at two, but a level 3 fighter may have three.
- **Characters you make chant in their own voice for quick spells too**, a man's or a woman's. The chant still stops when the
  spell goes off, so with a quick spell you only hear the start of it.
- **Each look in the character maker comes with a fitting voice**, which you can still change. The names under the looks are gone.
- **Plus and minus in the character maker can be held down** to spend points quickly.
- **No new characters during a fight.** The button is off until it is over.
- **The character maker uses the game's own class descriptions.** The texts we had written ourselves are gone.
- **Alignments are in the usual order**: good, neutral, evil, and lawful, neutral, chaotic in each.
- **All ten translations are complete again.** About 200 newer texts were still in English.
- **Container sounds can be turned off.** The options window has a "Container sounds" switch (`[sound] container_sounds`),
  on by default, so nothing changes unless you turn it off. It takes effect the next time the game starts. The table that
  picks the sounds moved from `override\CONTAINR.2DA` to `pst_forever\assets\containers`; the old copy from 0.2.8 to
  0.3.0 is taken out at the first start (a `CONTAINR.2DA` from another mod is left alone).

## v0.3.0 - 2026-12-23

### Added
- **Spell area preview.** While you aim a spell, a scroll or a charm, the ground it will cover is lit, everything
  outside goes dark, and every creature it will reach gets a ring. Amber means only enemies get hit, red means
  somebody on your side does too, green is a blessing. The sizes are read from the game's own spell code and checked in game
  against what the game searches. Works in turn-based fights and in real time.
  New `[spellarea]` section: `preview`, `dim_outside`, `dark`, `marks`, all on the Combat page and live in game.
  The idea and the look come from tapahob's BG2RadarOverlay.

- **You get told when a recommended setting changes.** An update never touches your settings, so until now you had no way
  to know we suggest something else. Now both options windows show it at the top with "Use it" and "Keep mine", and the
  game mentions it once in the message log. Pick either one and it won't come up again.
- **See what's new before you update.** When a new version is out, the options window lists its main changes right there.
  "What's new" opens the full notes in the window, for every version you skipped, not just the latest one.

### Changed
- **A short pause after every spell.** Buff someone and the next turn used to start while the effect was still playing. Now
  the turn goes on for 2 seconds after a spell or item is done, and End Turn and new orders wait until then. Enemy spells
  get the same pause. Change the time with the "Pause after a spell or item" slider (`[tbc] spell_pause_ms`, 0 = no pause).
- **The same sound no longer stacks up.** Since the sound limit went up, a blessing on the whole party played its sound once
  per person, all on top of each other, and a fire spell on a crowd was just loud. Now when a sound starts again, the copy
  still playing is cut. Only the exact same sound file counts, and looping background sounds are left alone.
  `[sound] same_sound_once`, on by default, can be switched in game.
- **A missed Ice Knife stays on the ground for 5 seconds**, or for one round in a turn-based fight: it melts when its
  caster's next turn starts. Anyone who comes near sets it off, your side too. The game's own time was 3 seconds per
  caster level, and in turn-based fights the knife held up its caster's turn and then did nothing in anybody else's.
  `[tbc] ice_knife`, on by default.

### Fixed
- **Creatures no longer shine at night.** Pale skin, bone and metal kept most of their daytime brightness after dark, so
  Morte, Dak'kon's head and Annah's armour looked lit from inside. That came from "Keep highlights" (`[lighting]
  highlight_keep`), which is now 0 by default. If yours is still on the old 60, the options window offers you the new value.
- **No more striped light on walls.** Ignus or a torch next to a curved wall lit it in vertical bright and dark stripes.
  The height maps behind the lighting had steps in them, and those are now smoothed in all areas. This one is in the
  lighting download, so get the new lighting pack too.
- **Ignus no longer lights walls from behind.** When he stood under an arch or behind a wall, the side facing you lit up
  as if he stood in front of it. Same for glowing creatures and the spell effects and hit flashes on them. `[lighting]
  wall_block`, on by default.
- **No more crash when you walk into a new area.** With the HD areas installed the game could close right as the next map
  came up, for example between floors in the Mortuary. It was a bug in how we load the HD map pages ahead of time.
- **No more crash when an ambush starts.** With Planescape Torment: Encounters the game sometimes closed right as "You
  have been waylaid by enemies" came up. It is a bug in the game itself: text that a script puts on the map without a
  creature behind it was checked as if it had one. Other mods that show text that way could hit it too.
- **Turns follow the cards at the top.** When several party members stood next to each other in the turn order, they
  acted in party order instead of the initiative order the cards show. Now the next card is the next turn.
- **Enemy casters no longer attack and cast in the same turn.** Some enemy spells were not
  counted as the turn's action, so the caster still got its attack. It also got a free spell if one was ready right after its
  attack. Now it's one or the other. The Tiefling Hexer in Planescape Torment: Encounters did this.
- **Enemy casters get time to pick a spell.** An enemy that had not chosen anything after a second was told to attack. Its
  script only looks around about once a second, so sometimes the order came first and a mage walked up and punched someone.
- **Enemy spell timers no longer stop while a spell lands.** Many enemy casters wait a few seconds between spells. That time
  stood still from the moment a spell went off until the turn ended, so they often missed their next cast and attacked.
- **Casting a buff on yourself shows its name once.** The cast put "Armor" over your head, then the buff put it there
  again. Same for spells that work through a second spell of the same name.
- **Confusion works in turn-based fights.** You could still give orders to a confused party member, attacks ordered
  before the confusion carried on, and confused enemies often just stood there turn after turn. Now the game's own
  confusion roll happens once every turn: the creature stands around, attacks whoever is near (friends too) or
  wanders off, and you can't command it. `[tbc] confusion_turns`, on by default.
- **Creatures from Planescape Torment: Encounters cast shadows** (issue #5). Skeletons, orogs, animated armour and
  yuan-ti had none, because the game draws those bodies in several pieces and the lighting only took creatures drawn
  in one. They get the creature lighting now too, and their weapons cast a shadow with them.
- **Encounters skeletons and yuan-ti hold their weapons properly in HD.** Only the body was drawn in HD and it covered
  most of the weapon; what stuck out was the old low-res picture. No new download, the HD weapons were already in the pack.
- **Animated armour from Planescape Torment: Encounters no longer bleeds.** It gives off sparks now, like Vhailor. The
  mod's skeletons drop bone dust, earth elementals chip like stone and air elementals leave wisps.
- **Blood and status effects stay behind walls.** When a creature stood behind a wall, its blood, poison drips, stun
  stars and run dust were drawn on top of the wall. They are now cut off where the creature is. Floor stains hide too.
- **No more controls for someone you don't control** (issue #4). When a party member's turn comes up while they are
  scared, confused, berserk, charmed or feebleminded, the hotbar, End Turn, the turn strip and the move line stay
  hidden. They do whatever the game makes them do and the turn ends by itself. Someone stunned, asleep or held loses the
  turn, also when it hits them halfway through it. If the effect runs out first, you get the rest of the turn back.
- **End Turn waits until an action is over.** You could end a turn with Magic Missiles still in the air, or cut an
  attack short. The button is now grey from the moment you give the order until the last swing or missile has landed,
  and new orders wait as well. While a character is still walking up to the target you can change your mind. Spells that
  ask for several targets still let you pick the next one or drop the rest.
- **The formations bar no longer covers the combat mode button.** The button moved a little to the right with the classic
  bottom bar, and is a bit narrower with the BG3 one. The Reveal details magnifier moved along with it.
- Turn messages use the character's name. "party member 1 cannot act: turn lost" is now "Nameless One cannot act: turn
  lost".
- A confused character showed both "Confused" and "Confusion" over their head. Only "Confused" is left.
- Three script actions that other mods use no longer cost a creature its action for the turn.
- The new `[tbc] turn_lock` switch covers the first two. It is on by default, sits in both options windows and works live.

## v0.2.10 - 2026-12-21

The mod speaks your language now, and three visual bugs players reported are fixed: particles drew over
everyone (issue #2), Ignus shone through the creature in front of him (issue #3), and confusion had no
visual of its own (issue #7). The combat mode button no longer jumps, and the journal steps out of a
turn-based fight and back into place after it.

### Added
- **The mod speaks your language.** Every text the mod shows — both options windows, the turn-based HUD
  and its messages, the attack die, save banners, roll panels, install warnings, update errors — comes
  from a per-language string table now and follows the game's own language setting, with English as the
  fallback. The engine's own words the mod reads ("Heal:", spell counts, the Guard tooltip) are
  translated per language too, so they match whatever language the game is in. Ten new translations ship
  with this release: German, French, Polish, Korean, Brazilian Portuguese, Italian, Russian, Ukrainian,
  Simplified Chinese and Czech — machine-made and marked for review; `docs/TRANSLATING.md` says how to
  improve them, and corrections are welcome.
- **Confusion gets its own visual** (issue #7). A confused creature shows the Infinity Engine's
  confusion look over its head — three tilted yellow rings swirling and crossing, violet stars riding
  them, yellow sparkles — for as long as the state lasts, and every particle of it fades out within
  0.35 s when the spell ends, is removed early or the creature dies. The spell's pulsing colour glow is
  cut at once while the rings are on instead of lingering 2 s. New `[statusfx] confusion` switch (on by
  default, a sub switch of Status effect visuals in both options windows, live from the in-game panel).
- **The journal steps out of a turn-based fight.** The journal and bestiary popups cover the fight HUD.
  The new `[tbc] hide_journal` switch (on by default, under the Combat HUD feature) closes them when a
  fight starts and pushes the tabs back in their old order when it ends. Works with the vanilla journal
  and Book of Torment's journal skins; one opened mid-fight closes with the fight and does not come
  back.

### Fixed
- **Ignus no longer shines through the party** (issue #3). Standing in front of Ignus showed his flame
  and body through the creature in front of him, and by day his bloom halo drew over that creature as
  well. The lighting pass now gates his whole self-lit capture by draw order: a creature in front of him
  blocks him like any two sprites and takes the shadow he throws, and his visible flames still bloom
  around that creature's outline.
- **Blood and venom no longer draw over everyone** (issue #2). Particles from a bleeding or poisoned
  creature — gushes, drips, poison ticks, status sparkles — composited over every creature, because the
  layer priorities knew nothing of depth. Every creature now claims the pixels it draws and a particle
  hides only behind a creature drawn in front of the one it came from. The extra capture runs only while
  particles are in the air, so a calm screen costs nothing.
- **The combat mode button no longer jumps.** In the classic bar the mode plaque sat against the centred
  Quickloot bar and touched the Reveal magnifier, so the whole hotbar group lifted ~69 px while the bar
  was open. The plaque now sits 6 px right of the bar's right edge and never moves; the hotbar, turn
  strip and End Turn stay put, and the magnifier sits beside the plaque (above it on a narrow screen).
- **The fear effect's VFX is trimmed to 60 % of its size**: the old numbers read too big over a PST
  sprite.

## v0.2.9 - 2026-12-20

Compatibility release for **Book of Torment v2.2** (and Hidden Gameplay Options): its dialogue and journal
skins keep our roll rows, dice and voice-over working. Install order matters: **Book of Torment first**, then
this mod (its options button is missing when Hidden Gameplay Options went in first; the log now says so).

### Fixed
- **Blank dialogue lines in Book of Torment's dialogue skins.** Its SDB and TTON skins draw reply rows with
  `getDialogEntryText2/3`, which read the dialog table's text directly, so our obscured roll rows showed as
  blank lines there. Every `getDialogEntryText*` now checks for a roll row (wrapped at load and at every
  node; the names are logged once), and every menu with a dialog table gets its own hover die placed from that
  table's area instead of the vanilla `WORLD_DIALOG` position. Vanilla still finds only `WORLD_DIALOG`.
- **A blank key saved when clicking a roll row.** Book of Torment's `setDlgResponsesColor` skips roll rows,
  so the click saved an empty response key in Baldur.lua; roll rows are skipped now too.
- **Journal voice-over silent in Book of Torment's journal skins, and in the New journal style.** The skins
  never set the journal mode, so their text was taken for the quest page and never played: the speaker check
  works per menu now, every Book of Torment journal skin gets the voice column and the stub none (vanilla
  unchanged), and the New journal's bestiary menu is checked before the quest page.

### Added
- **Menu load check.** Our menu text starts and ends with a mark; a second after a load the log says whether
  all of it loaded, part of it or none (plus one on-screen line when not). That is the "combat HUD gone with
  mod X" report answered from the log. One log line at load names Book of Torment and Hidden Gameplay Options
  and whether Book of Torment's options button is missing. README: compatibility and install order; bug
  reports are asked for `WeiDU.log`.

## v0.2.8 - 2026-12-20

### Added
- **Container sounds from BG2:EE.** Opening and closing containers now plays sounds: bags, chests and crates,
  drawers, piles, tables, shelves and altars, spellbooks, corpses and barrels (with the close sound where BG2:EE
  has one). PST:EE was silent on containers only because it ships neither the container type table
  (`CONTAINR.2DA`) nor the twelve sounds BG2:EE names there; the engine's own path for them was already in the
  exe, so the mod now ships the table and the sounds and nothing else. Data only, no hook, no switch: with the
  files present the sounds are always on, and deleting `data\override\CONTAINR.2DA` brings back the vanilla
  silence. Removing the mod (or `deploy.ps1 -Remove`) deletes the table with the rest, so a removed mod never
  leaves a table pointing at sounds that are gone.

### Fixed
- **Reform Party's menu width with another menu before it.** v0.2.7's widening of the party pick menu searched
  all the text in front of the menu for its `size 1024 85` line, so when the bottom action bar (which carries
  the same size line) came first in the UI text, the bar was widened along with the party menu and its layout
  went off. Only the party menu's own size line is rewritten now; the menus before it keep theirs.

## v0.2.7 - 2026-12-20

### Fixed
- **The game closing by itself with all the HD packs on, on PCs with 16 GB or integrated graphics.** The HD memory
  for creatures and effects was 6 GB for everyone, and the effects preload filled it right after loading a save.
  Together with the HD areas and other big mods (PST Revoiced) that was more than a 16 GB laptop has, and the game
  just closed. The size is now picked when the game starts, from your free RAM and graphics memory: on a 16 GB PC
  with integrated graphics that's about 2 GB, on a big gaming PC it's still 6 GB. `[hires] cache_mb` is now `0` =
  Auto (an ini still on the old 6144 switches to Auto by itself). Type your own number and it's used as you set it.
  The log says what it picked and why (`hires: frame cache ...`).
- **Reform Party with 7 or 8 members.** The seven portrait slots no longer drag the engine's six slots off the
  positions the menu is drawn for and crowd the Remove/Done buttons: the six keep their own x (252..669, the
  engine's spacing), the extra slots continue its last step to the right (753, 837), and the Remove/Done buttons,
  the menu's width and the confirm panel and help text move right with the row by the engine's own gap, so the
  whole menu fits and stays aligned at every party size.

### Added
- **World text at the size of the interface text.** The description shown when a "?" info point is clicked, and
  the other floating world texts (the script DisplayText messages, the pause notice, the floating combat texts),
  are drawn at the same base size as the dialogues, the journal and the tooltips, so the game's Font Size slider
  scales both together and the two match at every slider position; before, the world text kept its own smaller
  size (10 against the interface's 14) and the slider never made them meet. On by default (`[text]
  world_size`), off = vanilla; it applies at once from the options windows, and the texts already on screen keep
  their size until the engine sets them again.

## v0.2.6 - 2026-12-18

### Added
- **Baldur's Gate 3 style turn order cards.** The card of whoever's turn it is grows while the previous one fades, and a
  creature that dies has its card fill red, drop out of the row and fade while the others slide together to close the gap.
  Cards go grey once a creature has had its turn this round or while it can't act (asleep, stunned, held, knocked down)
  and get their colour back at its next turn. Buffs and debuffs show as small icons under each card.
  `[tbc] card_death`, `[tbc] card_grey`, `[tbc] card_statuses`, all on by default.
- **The hover card's own settings.** The card at the top for whoever you point at shows always (the default), only in
  fights or never (`[tbc] hover_card`). The game's own name and health text over a creature's head is off: the card says
  the same; turned on, it only shows for creatures the card doesn't (`[tbc] head_text`). Off by default: the class line
  under the name (`[tbc] hover_subtitle`), the level after the name (`[tbc] hover_level`) and "Round 1: Morte" under the
  turn order (`[tbc] round_title`).

### Fixed
- **Floor shadows of other mods' creatures.** Planescape Torment Encounters moves the floor shadow of its BG2/IWD ports
  off the game's shadow palette entry (so it shows without our lighting); those BAMs are now in the shadow table, so the
  HD upscaler and the lighting pass leave them alone instead of cutting or darkening the wrong entry.

## v0.2.5 - 2026-12-17

### Fixed
- **'Empty' hints without the lock rolls.** The hint that says 'Empty' beside the cursor over an emptied container is
  now tied to the container colours themselves, not to the lock rolls' tick: it shows with `[locks] rolls=0` too, and
  turning the colours off still clears a hint that is up on the next tick, so it cannot stick. A stale hover is also
  dropped, so the hint no longer flashes for a moment when the colours come back on.

## v0.2.4 - 2026-12-16

### Added
- **Better attack spots.** In a turn-based fight, someone who has to go around the crowd takes the closest spot they can hit
  from. They leave room for the next one, keep out of opportunity attacks when they can, and stop as soon as they're in
  reach. If there's no room left around their target, enemies go for someone else they can get to. `[tbc] attack_spots`.
- **Cranium rats climb over each other.** A pack no longer gets stuck behind its own front row in turn-based fights. They
  don't stop on top of each other, and nobody else can walk through anyone. `[tbc] rat_pass`.
- **Spell chants.** Enemies and other creatures outside the party now chant while they cast, using Baldur's Gate II's
  casting voices. Each spell gets its school's chant, picked the way BG2 does it, and the chant cuts off when the spell
  goes off or the cast gets interrupted. Only male and female casters chant; cranium rats and the like stay quiet. The
  Nameless One and his companions never chant, and anyone with casting lines of their own (Ravel, Trias) keeps those.
  `[sound] cast_chants`.
- **Reveal details button.** The magnifier from the tablet interface is now on the combat HUD's bar. One click lights up
  containers, doors and items like holding Tab, until you click it again. `[tbc] reveal_button`.
- **Empty containers: grey, and an 'Empty' hint.** A chest or shelf with nothing left in it gets a darker grey
  outline when you point at it, hold Tab or use Reveal details, and pointing at one says so with 'Empty' next to the
  mouse. Ones that still hold something keep the game's own highlight tint on their items, so you can see what's
  worth a look. `[locks] container_colors`.
- **Space bar in conversations.** The engine's hidden "Allow Spacebar In Dialog" option is now in both options windows:
  Space works like the Continue button while someone's talking.
- **Options window on Linux (Steam Proton, Wine).** It now looks for Baldur.lua in the game's Proton prefix too
  (`steamapps/compatdata/466300/pfx/...`), and in the prefixes Lutris or Heroic set up. If it still can't find it, the
  Start page has a **Find Baldur.lua...** button: pick the file once and the window remembers it. From a terminal:
  `pst_forever_config.exe --lua-path <file or folder>`, and `--where-lua` prints which one it's using.

### Changed
- **The combat mode button stays put for the Quickloot bar.** It now sits left of the game's Quickloot bar (the centred 690 px
  one), so opening or closing that bar no longer moves it. With the classic bar, the turn strip and hotbar still lift above an
  open Quickloot bar, as before.
- **Swarms are on by default again.** New installs get them. If you're coming from v0.2.3, yours is still off: switch on
  "Swarms act together" in the options window.

### Fixed
- **Swarms wouldn't stay on.** In v0.2.3 the game switched them off again at every start. Now your choice sticks.
- **Archers walking up to their target.** A crowd around the target could send a ranged attacker on a detour that ended
  right next to it. Now only what's in the way before they can shoot counts.

## v0.2.3 - 2026-12-16

### Changed
- **Swarms are off by default.** They're still experimental, so "Swarms act together" now starts switched off. Turn it on in the options window or with `[tbc] swarm=1`. If you never changed it from v0.2.2's default, it goes off on update; if you want it, switch it back on.

## v0.2.2 - 2026-12-16

### Added
- **Swarms act together.** Weak enemies of the same kind that come right after each other in the turn order now take
  their turns at the same time, up to four at once. Two cranium rats in a row go together, but a rat that rolled a slot
  after someone else waits for its own turn. Spellcasters and enemies with a lot of HP or XP next to your party still act
  alone. `[tbc] swarm`, `swarm_max`, `swarm_hp`; `swarm=0` goes back to one at a time.
- **Eight faces in the save list.** With a party of seven or eight, the save and load screens now show everyone. Your old saves
  already have the pictures, so they show up there too.

### Changed
- **Options that need another option are greyed out.** Turn off Dynamic lighting, the combat HUD and the like, and
  everything that depends on it goes grey and says what it needs. This works in both options windows.

### Fixed
- **Silent clicks in the in-game options window.** Pages, cards, sliders and buttons asked for a sound Torment doesn't
  have. Now they click, and so does opening and closing the window.
- **Enemies got lost in a crowd.** Some turned around halfway, ran a lap around the whole group, or walked right up to you
  and then didn't attack. Now they take a way they can really walk, stop behind the crowd when the way around is too long,
  and hit whoever they can reach from there.
- **Only six portraits in the classic bottom bar.** With an 8-member party and the portraits at the bottom, the last two
  companions didn't show. Now all eight do. Past six members the buttons on both sides move outward to make room; on a narrow
  screen (4:3) the portraits get smaller instead.
- **Sprite outlines and highlights with HD creatures.** With Sprite Outlines on, HD creatures lost their dark outline and
  the one under the cursor only got scraps of its highlight. Both now follow the HD shape.
- **"Not installed" notes for things that are installed.** The options window remembered what it found the first time it
  ran, so HD art, lighting or voices added later still showed as missing. It now looks every time you open it or switch
  back to it.

## v0.2.1 - 2026-12-11

### Added
- **Potions from the inventory use your action.** In a turn-based fight, drinking a potion on the inventory screen now
  counts as that turn's action, and only the character whose turn it is can drink one. Before, anyone could drink
  as many as they liked for free. `[tbc] inventory_items=0` brings the old behaviour back.

### Fixed
- **Foes stood still after switching to real time mid-fight.** Enemies that were between actions waited for their
  scripts to pick something, and some scripts only attack once. Now each idle foe goes for the nearest party member it
  can see. `[tbc] handback_attack=0` turns it off.
- **Reform Party only showed six slots.** With an 8-member party, the last companions couldn't be seen or removed
  there. The screen now has eight slots.

## v0.2.0 - 2026-12-10

### Added
- **Switch between turn-based and real time while you play.** Some fights, like the Hive thugs, don't need turns. A new button
  sits on top of the bar, just above where "Action available" shows, and says which mode you're in: "Turn-based combat" or
  "Real-time combat". Click it (or press Home) to switch, with a sound for each way. It works in the middle of a fight too:
  the turns stop right away. The hotbar, the hover card and the rest of the HUD stay in real time. The choice is saved, so
  it stays the same in every save and after a restart until you switch again. `[tbc] turn_based`, `mode_key`.
- **Hit chance by the cursor in real time.** Pointing at an enemy outside a turn-based fight shows the chance to hit for
  the first party member you have selected, worked out by the game's own attack roll. `[tbc] realtime_hit_chance=0` turns
  it off.

### Fixed
- **Nobody selected after a fight.** A fight that ended on an enemy's turn left the whole party unselected. Whoever you
  had selected before the fight is selected again.
- **No lighting or shadows right after loading a save.** In places where nothing glows, the dynamic lighting could stay
  mostly off after a load, shadows included, until the first spell or glowing effect showed up. It now works from the
  first frame.

## v0.1.15 - 2026-12-10

### Added
- **Options inside the game.** There's a PST Forever button on the game's options screen (Esc in a game) and in the main
  menu's Options list. It opens the same pages as the options window, drawn in the game's own UI style, with the same
  previews. Most changes apply right away; the ones marked * need a restart. `[menu] ingame_options=0` hides the button.

### Fixed
- **The map's first open in an area is smooth now.** 0.1.14 read the area's HD pictures from disk ahead of time, but the
  game still unpacked every one of them on the spot when the map opened, about 6 ms each. That unpacking now happens in the
  background too, right after you arrive. On the Hive map the first open went from ~3 s of choppy frames to none.
- **Loading a save is a lot less jerky.** The first frame after a load went from about 400 ms to about 100 ms in the
  Hive. The area's pictures, the lighting maps and the effect art are now prepared in the background while the game
  loads, so they're ready when the area first shows.
- **No more hitch when your party starts walking right after a load.** The background loader now gets your party's
  animations ready first, then everyone else's.
- **Screens open smoothly the first time.** The inventory, record, spell screens, journal, the map and the fight HUD
  used to hitch for 20-50 ms on their first open in a session while the game unpacked its own UI art. The mod now
  remembers which art the game needed and gets it ready at startup (about 120 MB of RAM until it's used).

## v0.1.14 - 2026-12-10

### Fixed
- **Crash with the map open.** The game itself has a bug here: every frame it works out where sounds are heard from, and
  with the map open it could read past the end of the area's fog-of-war data. Usually that's harmless, but sometimes it
  crashes. We now check the bounds for it (`[sound] listen_guard`). Thanks to sergeysavin for the report and logs.
- **The map no longer stutters the first time you open it in an area.** The map shows the whole area at once, so with HD
  areas every picture of the area was loaded from disk in the same second. They're now read in the background when you
  arrive (`[hires] preload_pages`).

## v0.1.13 - 2026-12-10

### Added
- **A new options window.** `pst_forever_config.exe` is now a proper settings app. Options are grouped into pages (turn-based
  combat, HD art, lighting, effects, motion, rolls, party, voice), most have a short looping clip or a before/after slider,
  and every switch says whether we recommend it. Numbers get sliders, search is at the top, and everything else sits in an
  Advanced list at the bottom of each page with a plain explanation. It follows Windows light or dark mode. The Start page
  checks your install and offers WASD keys, Always Run and no cosmetic attacks.
- **Update button.** The options window checks GitHub once a day (or when you click Check for updates). When a new version
  is out, Update now downloads it, checks it against GitHub's SHA-256, copies the mod's files into the game folder and
  restarts the window. Close the game first. Your settings are kept. Lighting and HD art still come as separate downloads.
- `pst_forever_config.exe --version`, `--check-update` and `--install-zip FILE` for scripts.

### Changed
- **Softer screen flashes are softer by default** (`[cinematic] flash_strength` 40, was 70). If you never changed it, it
  moves to 40 on its own.
- The dice and save sounds always play with their roll now: `[dialogue] roll_sounds`, `[locks] roll_sounds` and
  `[tbc] save_sound_ms` are gone from the ini.

### Fixed
- Preview clips in the options window play smoothly with the window maximized (smaller clips on the cards, each frame scaled
  once, only the clips redrawn).

## v0.1.12 - 2026-12-09

The v0.1.11 build never made it out: a check in the release build mistook a harmless instruction for a write to address 0
and stopped it. The check is fixed, and this release has everything that was meant for 0.1.11:

### Added
- **Torches, crucibles and glowing orbs light the scene** (`[lighting] anim_lights`, on by default). Area animations that give off light now
  do it while the game draws them, and the light sits in front of the wall the flame is painted on.
- **HD art loads ahead of time** (`[hires] cache_mb`, `preload_area`, `preload_effects`). On arrival the game reads every animation of every
  creature on the map in the background, and every HD spell effect once you're in the game, so a fight doesn't stop to load files.
  `cache_mb` is the video memory for it (6144 by default, capped at your card's memory minus 1.5 GB). Set the two preloads to 0 to load
  things when they are first drawn.

### Fixed
- **Fewer stutters at the start of a fight.** Creature animation tables and depth files are read on a background thread now, not
  in the middle of a frame. Slow frames are logged with the cause (`perf: hitch ...`).
- **A torch next to a highlighted container no longer picks up the highlight's picture.**

## v0.1.11 - 2026-12-09

Not released (the release build stopped on a faulty check). Everything below is in v0.1.12.

### Added
- **Torches, crucibles and glowing orbs light the scene** (`[lighting] anim_lights`, on by default). Area animations that give off light now
  do it while the game draws them, and the light sits in front of the wall the flame is painted on.
- **HD art loads ahead of time** (`[hires] cache_mb`, `preload_area`, `preload_effects`). On arrival the game reads every animation of every
  creature on the map in the background, and every HD spell effect once you're in the game, so a fight doesn't stop to load files.
  `cache_mb` is the video memory for it (6144 by default, capped at your card's memory minus 1.5 GB). Set the two preloads to 0 to load
  things when they are first drawn.

### Fixed
- **Fewer stutters at the start of a fight.** Creature animation tables and depth files are read on a background thread now, not
  in the middle of a frame. Slow frames are logged with the cause (`perf: hitch ...`).
- **A torch next to a highlighted container no longer picks up the highlight's picture.**

## v0.1.10 - 2026-12-08

### Fixed
- **The game no longer crashes with HD creatures, effects or area animations on.** In 0.1.9 it closed the moment the first HD sprite was
  drawn, usually right after loading a save. The release build put one of our writes at address 0. If you turned `sprites` or `animations`
  off to get around it, you can turn them back on.

## v0.1.9 - 2026-12-04

### Added
- **The main menu says Torment Forever** (`[menu] title`, on by default): FOREVER sits on the title plate where "Enhanced Edition" was.
- **Quests, journal, biographies, bestiary, items and spells can be read aloud** (`[voice] quests`, `journal`, `biography`, `bestiary`,
  `items`, `spells`, on by default). Pick a quest and the Nameless One reads it. In the journal, click an entry or the speaker next to it, and click again
  to stop. Open a character's biography and they tell it in their own voice. The narrator reads the bestiary and the descriptions of items and spells, without the numbers and the notes. The voice
  stops when you close the screen or pick something else. The voice files (`VT<strref>.WAV` in `override`) are not included.
  Without them the screens look and sound as before.
- **Conditions have names** (`[tbc] conditions`, on by default). Paralyzed, Unconscious, Stunned, Panic, Confused, Blinded, Poisoned and
  a few more show over a creature when they start and get struck through when they end, no matter what caused them. They are
  also listed under the health bar of whoever you point at, and next to the portraits.
- **Paralyzed creatures pulse yellow** (`[statusfx] paralysis`, on by default) until they can move again.
- **More sounds at once** (`[sound] max_voices`, 64 by default, up to 240). The game plays 12 sounds at a time, and only 8 after you travel
  on the world map, so footsteps and hits could go missing in a big fight. Set it to 0 for the game's own limit.
- **Unconscious creatures lie down** (`[tbc] lie_down`, on by default) and get up when they wake. They used to sleep standing.
- **The line shows where you will walk to cast or attack** (`[tbc] too_far`, on by default). Point at a target with a spell, an item or your
  weapon and the line ends at the spot where the character will stop. If that's more than you can walk this turn, it says "Too far!".

### Changed
- **New movement line** (`[tbc] path_glow`, on by default). It lies on the floor under everyone, bends round corners, and light runs along it to a
  mark where you will stop. The part you can't reach this turn breaks up into red dashes.
- **Damage numbers land in random spots** around the body. They may overlap a little, but you can always read both.
- **New icons for Trip, Run, Block and Withdraw**, bone on black like the game's own buttons. Block used to borrow the Guard icon.

### Fixed
- **Casting at someone too far away no longer gets stuck on "Action in progress".** With no movement left the character waited for a walk
  that never came. The order is refused now with "Too far!", and you keep your action. The same goes for items and attacks.
- **You can click people under the health bar** (`[tbc] click_through`, on by default). The damage numbers, names and messages over the world
  no longer block the mouse either.
- **No movement line while the mouse is on the portraits, the bottom bar or another creature you can't attack.**
- **The attack die no longer spins at helpless targets.** The game always hits someone who is paralyzed or unconscious and never rolls,
  so the die kept spinning for a result that never came. It stays still now and the box says "Guaranteed hit, due to helplessness".

## v0.1.8 - 2026-12-03

### Fixed
- **Spells glow with the lighting download alone.** Two lists that tell the mod which spell effects give off light were missing
  from it, so some of them stayed dark. Download the lighting files again to get them.
- **Shadows start at the feet** (`[lighting] shadow_feet`, on by default). A creature's shadow used to hang on one point
  between its feet, so in many poses it touched one foot and missed the other, or floated next to both. Now it
  starts under every foot on the ground, standing or walking. Morte still floats above his.
- **Bodies on the ground no longer cast a standing shadow** (`[lighting] shadow_fall`, on by default). When someone falls
  dead, the shadow slides into the body and leaves a thin dark edge around it. It comes back out when they get up.
- **Shadows stay on the floor in a leap** (`[lighting] shadow_jump`, on by default). When Annah does her flip attack, her
  shadow lets go of her feet and meets them again when she lands. The same goes for other creatures that jump.
- **Blood no longer glows in the dark.** Stains, drips, bone dust and the dust from Run now take the light of the
  spot they are on. At night, blood used to show up bright red.
- **Big spells fill the screen again.** Deathbolt, Stygian Ice Storm, Mechanus Cannon, Celestial Host and Abyssal Fury are painted for a
  zoomed-in view, and the mod was blocking that zoom. You got a small picture with cut-off edges, and Deathbolt's lightning was a
  white box. They zoom in now, and your own zoom comes back when the spell ends. Stygian Ice Storm also covers the full width of a
  wide screen (`[cinematic] fit_zoom`, on by default).
- **Infernal Orb no longer leaves the screen orange** (`[cinematic] tint_end`, on by default). If one hit at night, the tint
  never went away. This one is a bug in the game itself.
- **White flashes keep their picture.** Rune of Torment, Meteor Storm Bombardment, Celestial Host, Desert Hell and Chain Lightning Storm
  turned the world into blank white shapes when lighting was on. They now brighten the scene and leave the interface alone.
- **No more blood over a black sky.** Blood, hit effects and movement lines go dark when a spell blacks out the world.
- **Screen shakes last as long as they should** (`[smooth] screen_effects`, on by default). With the smooth frame rate
  they were over several times too soon, and so were the fade between menus and Deathbolt's lightning.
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
- **Ignus casts a shadow** (`[lighting] shadow_burning`, on by default). Only his body throws it, the flames don't. It hangs
  a little away from his feet because he floats, and it slides under him when he dies. `shadow_burning_strength` sets how dark it is.
- **New hit and fear effects.** A fire hit bursts and leaves the target in flames. Acid sticks to the chest, runs down
  and drips into small puddles, and poison does the same more quietly. Lightning crawls over the body.
  Magical fire burns white-hot and golden with no smoke, and magical cold throws broken lumps of ice.
  Frightened creatures have a violet skull screaming over their heads until the fear ends. Hits look as heavy as the
  damage they do: under 5 is small, 10 is medium and 20 or more is the full thing.
- **Air that bends** (`[statusfx] distortion`, on by default). Heat shimmers over fire, heavy hits send out a shock
  wave and cold puts frost over the target. The game's own fire, explosion and cold spells get it too
  (`spell_distortion`, needs the lighting module).
- **HD creatures** (`[hires] sprites`, on by default). Everyone you meet, from the Nameless One to the Lady of Pain, redrawn at four
  times the resolution. Townies keep their own colours. You need the HD creatures download.
- **HD spell effects** (`[hires] effects`, on by default). You need the HD spell effects download.
- **HD area animations** (`[hires] animations`, on by default). Candles, portals, gears and other moving parts of an area now match
  the HD areas. They come with the HD spell effects.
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
- **Spell zooms are on by default** (`[cinematic] no_zoom=0`). If you have an older `pst_forever.ini`, it keeps `no_zoom=1`: the five
  spells above zoom anyway, the others don't.
- **Lighting and HD art are on Nexus Mods now**, as separate downloads next to the mod. The GitHub release only has
  the mod itself.
- **Smaller lighting files.** Installed, they take about 0.6 GB instead of 1.5 GB. Download them again to get the smaller ones.
  The old ones still work.
- **Faster unpacking.** Creature depth, HD creatures, HD spell effects and area animations are packed with zstd now, which takes
  much less time to unpack while you play.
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
