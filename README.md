# Planescape Torment Forever

**Turn-based combat, real lighting, dice rolls and a bigger party for _Planescape: Torment: Enhanced Edition_.**

<p align="center"><b><a href="https://www.youtube.com/watch?v=xyM3J5TQhNo">▶ Watch the video on YouTube</a></b></p>

[![Website](https://img.shields.io/badge/Website-Features%20and%20comparisons-8A6D3F)](https://b5635.github.io/pst-ee-forever/)
[![Discord](https://img.shields.io/badge/dynamic/json?url=https%3A%2F%2Fdiscord.com%2Fapi%2Fv9%2Finvites%2FAgRUs6wwVM%3Fwith_counts%3Dtrue&query=%24.approximate_member_count&suffix=%20members&label=Discord&color=5865F2&logo=discord&logoColor=white)](https://discord.gg/AgRUs6wwVM)
[![YouTube](https://img.shields.io/badge/YouTube-Watch%20the%20video-FF0000?logo=youtube&logoColor=white)](https://www.youtube.com/watch?v=xyM3J5TQhNo)
[![Nexus Mods](https://img.shields.io/badge/Nexus%20Mods-Download-D98F40?logo=nexusmods&logoColor=white)](https://www.nexusmods.com/planescapetormentenhancededition/mods/27)

[![Latest release](https://img.shields.io/github/v/release/b5635/pst-ee-forever?label=Latest&color=8A6D3F)](https://github.com/b5635/pst-ee-forever/releases/latest)
[![GitHub downloads](https://img.shields.io/github/downloads/b5635/pst-ee-forever/total?label=GitHub%20downloads&color=8A6D3F)](https://github.com/b5635/pst-ee-forever/releases)
[![Build](https://img.shields.io/github/actions/workflow/status/b5635/pst-ee-forever/ci.yml?branch=main&label=Build)](https://github.com/b5635/pst-ee-forever/actions/workflows/ci.yml)
![Platforms](https://img.shields.io/badge/Platforms-Windows%20%7C%20Linux%20(beta)-8A6D3F)
[![License](https://img.shields.io/github/license/b5635/pst-ee-forever?label=License&color=8A6D3F)](COPYING)

<p align="center"><img src="docs/media/tbc_fight.gif" alt="A turn-based fight in the Hive: initiative cards along the top, each character moving and attacking on its own turn" width="600"></p>
<p align="center"><a href="https://www.youtube.com/shorts/Tl6QsnAJjfI">▶ Watch the one-minute showcase on YouTube</a> · <a href="https://www.youtube.com/shorts/_zjyLkb55OQ">▶ What if Torment had BG3 combat? (boss fights)</a> · <a href="https://www.youtube.com/shorts/daRm-AiPUEY">▶ Spell area previews</a></p>

Torment has one of the best stories in any cRPG but after playing a lot of modern games and Baldur's Gate 3 I found the game to be very... clunky. Which is why I made this: fights become turn-based, the Hive gets torch light and
night shadows, and the stat checks hidden in dialogue become dice you can roll.

NOTE: This is entirely vibe-coded with Opus 5.5.

This is a small native plugin that hooks into the original `Torment.exe` and
uses the engine's own rules for everything: the same THAC0, the same saves, the same scripts, the same
dialogue.

---

## What you get

### Turn-based combat

When a fight starts, the world pauses and everyone rolls initiative. Each character gets a turn with
one action and 31 ft of movement, BG3-style.

- **Initiative cards** across the top, a **hotbar** in the bottom bar and the party portraits on the left.
- **Movement line**: hover anywhere and a line on the floor shows where you'll walk, bending round corners, with a mark where you'll stop. The part you can't reach this turn breaks into red dashes. It warns you when the walk would provoke an attack of opportunity.
- **Aiming shows the walk too**: point at a target with a spell, an item or your weapon and the line ends where the character will stop to use it. If that's too far for this turn it says "Too far!" and you keep your action.
- **Spell area preview**: aim a spell and you see the ground it covers and who it will hit. It turns red when your own people are in the way. Works in real time too.
- Your **hit chance** shows next to the cursor when you hover an enemy.
- **Maneuvers**: Run, Withdraw, Block, Trip and Knockdown, each with its own rules card.
- **Attacks of opportunity** when someone walks out of melee.
- An **attack die** that spins for every swing and stops on the engine's real roll. Off by default, turn it on with Attack dice in the options.
- **Combat text** like BG3: damage numbers coloured by damage type, crits and misses, and a saving throw banner every time someone rolls a save. Conditions like Paralyzed or Unconscious show when they start, get struck through when they end, and are listed under the target's health bar.
- The enemy AI gets the same turn rules: it runs to close in, blocks when it is hurt and surrounded, and sometimes tries to trip you. Enemies behind walls or closed doors stay out of the fight until they can see you.
- **Shared turns**: party members next to each other in the turn order act at the same time. Switch between them by clicking a card, a portrait or the character. In multiplayer each player plays their own character in that time.
- **Swarms**: weak enemies of the same kind that are next to each other in the turn order act at the same time, so a pack of cranium rats is over quickly. Spellcasters and tougher enemies still take their own turns.
- Spell durations, regeneration and poisons tick on the round clock, so a 3-round Blur lasts 3 of your turns.
- Press **End** to end a turn early. When the last enemy falls, the game goes back to real time.

There are probably some broken stuff as I have barely tested but please make an issue / repro and I can look into it.

<p align="center"><img src="docs/media/combat.gif" alt="Turn-based maneuvers in the Hive: the Nameless One runs in, Annah trips a thug and he fails his save" width="720"></p>

<p align="center">
<img src="docs/media/spells.gif" alt="The Nameless One casts Ax of Torment on a Hive thug at night, the spell lights up the street" width="49%">
<img src="docs/media/maneuvers.gif" alt="A party member walks out of a thug's reach and draws an attack of opportunity; the attack die shows the miss" width="49%">
</p>
<p align="center">
<img src="docs/media/tbc_path.png" alt="Movement preview: a gold line to the target with the distance, 29 of 31 ft left on the bar" width="49%">
<img src="docs/media/tbc_aoo.png" alt="Attacks of opportunity at night as a party member walks past two thugs" width="49%">
</p>
<p align="center">
<img src="docs/media/maneuver_run.png" alt="Right-clicking a maneuver opens its rules card" width="420">
</p>

### Dialogue dice rolls

In vanilla, a reply that needs 13 Strength simply doesn't show up if you have 12. With Planescape Torment Forever
those replies are listed, greyed out, and clicking one opens a roll: **d20 + your ability modifier vs a
difficulty class**. Natural 20s and natural 1s count. Win, and the reply opens up for that conversation.
The die is a real 3D d20 that tumbles, lands and shows the total.

Don't want to roll? Turn the rolls off and those replies still show up greyed out, just not clickable. A second
option (`[dialogue] show_locked=0`) hides them again, as in the original game. If you'd rather not read what you're missing, `show_text=0` turns the
words into dots. When the game has the same reply for a low and a high ability, you see it once; `one_per_stat=0`
lists both.

<p align="center"><img src="docs/media/dialogue_roll.gif" alt="The Strength check panel: the 3D d20 tumbles, lands on 15, the bonus is added and SUCCESS opens the hidden reply" width="420"></p>

### Lock picking and door bashing

Locked doors and chests get the same panel: pick with lockpicking skill, or bash with Strength. Fail and
that lock is jammed for an hour. The game's own lock actions still do the work, so traps, sounds and XP are
delegated to the original game.

<p align="center"><img src="docs/media/lock_roll.png" alt="Bash the Door: a critical success on the d20" width="300"></p>

### 9-member party

Travel with the Nameless One and all seven companions at once, with a ninth place for a character you make
yourself. The portrait column (or the classic bottom bar) grows with you, and every member has their own character
record, inventory, spell book and marker on the area map. Joining, leaving, saves and scripts all go through the
engine's own code. The game's party lists are moved to 9-slot copies and every check that assumed six is patched.

<p align="center"><img src="docs/media/party8.gif" alt="All eight party members: paging through each character record, then each inventory" width="640"></p>

### Multiplayer _(alpha test, off by default)_

The game still has Baldur's Gate's multiplayer code in it, and this turns it on. One player hosts a new or saved game,
the others join over a direct connection and take over companions. Turn-based fights and dice rolls are shared, and the
bigger party works there too. There's also a character maker: pick a class, roll your abilities, pick skills and
spells, then a look, a voice and a name.

This is an early test. So far it has only been tried with two players, both on the same PC. Expect bugs, save often and keep
your single-player saves somewhere else. Everyone needs the same version of the mod, with turn-based combat left on. The host's
settings count for turns, movement, maneuvers, rolls and party size; set the other combat options the same on every PC.

To try it, open `pst_forever_config.exe`, go to the "Multiplayer (alpha test)" page, switch it on and start the game again.
The menus, the lobby and the crash fixes started out as [PSTEE-PassCoop](https://github.com/prwockle/PSTEE-PassCoop) by prwockle.

The whole story of how it works, from the lobby to shared turns, dice and making your own character, is on the website: [Multiplayer](https://b5635.github.io/pst-ee-forever/multiplayer.html). The maker has a page of its own: [Character creator](https://b5635.github.io/pst-ee-forever/character-creator.html).

### Dynamic lighting _(optional download)_

Fires, torches and glowing spells light the scene around them. Night is actually dark, with warm pools
of light around braziers. Characters cast figure-shaped shadows away from torches, spells and Ignus, and
pick up the colour of the light they stand in. Spell effects glow and bloom. The Hive-at-night fights in [this combat Short](https://www.youtube.com/shorts/_zjyLkb55OQ) show it moving: spells glowing in the dark and lighting up the street.

<p align="center"><img src="docs/media/lighting_night.png" alt="The Hive at night: vanilla (flat blue tint) vs Planescape Torment Forever (Ignus lighting the street)"></p>
<p align="center"><img src="docs/media/lighting_spell.gif" alt="Spiritual Hammer at night, vanilla vs lit" width="900"></p>

Lighting needs per-area data (height, normals, baked lights, sprite depth), so it's a separate download.
Without it, lighting just stays off. To use it:

1. Install the mod first (see [Installing](#installing)).
2. Download the lighting file from [Nexus Mods](https://www.nexusmods.com/planescapetormentenhancededition/mods/27?tab=files).
3. Unzip it into the same game folder, next to `Torment.exe`. Lighting turns on by itself next time you start the game.

### Fog, rain, dust and embers _(needs the lighting download)_

Low fog lies in streets, crypts, caves and Ravel's maze, and picks up the colour of torches and spells. Now and then a light rain
falls in Sigil's streets for 5 to 10 minutes, with puddles that reflect whoever stands by them. It never rains indoors.

Faint dust hangs in the Mortuary and other old rooms, dark ash falls in Baator, and grit blows on the wind around Curst. Embers rise
from torches, furnaces and other fires. Fog, haze, rain and dust each have their own switch and slider in the options.

<p align="center"><img src="docs/media/atmosphere.webp" alt="Ravel's maze without fog, then with ground fog and haze, then the party walking through light rain in the Lower Ward" width="720"></p>

### HD art _(optional download)_

Areas, creatures, spell effects, area animations and portraits at four times the resolution. All 123 areas are done.
The portraits in the bottom bar also get extra in-between frames, so the faces move smoothly. Each part is its own download on
[Nexus Mods](https://www.nexusmods.com/planescapetormentenhancededition/mods/27?tab=files), so you can pick the ones you want.
Unzip them into the game folder, next to `Torment.exe`.

<p align="center"><img src="docs/media/hires_hive.png" alt="The Hive at full size, vanilla on the left and with the HD areas, creatures and effects on the right: sharper ground, walls, people and Ignus" width="900"></p>

### Smooth motion

The engine moves everything in steps, usually 30 times a second, and many spell animations step slower than that. Planescape Torment Forever
draws the in-between pictures at your screen's frame rate: creatures walk and projectiles fly without hopping, the camera
glides, and with the HD spell effects even the spell's own frames blend into each other. The game's timing doesn't change,
only what you see between two steps.

<p align="center"><img src="docs/media/smooth_ax.gif" alt="Ax of Torment cast twice side by side: the original steps from frame to frame, the HD and smoothed one flies through in-between pictures; then the same flight in slow motion" width="960"></p>

### And more

- **Rogues start fights hidden**: when a fight starts, the thieves in your party try to hide with the game's best stealth odds, so they can open with a backstab.
- **Weapon actions**: in turn-based fights each kind of weapon has two special attacks, like in Baldur's Gate 3: Cleave with an axe, Sunder Armor with a mace, Piercing Shot with Nordom's crossbows. Each can be used twice until you rest, and enemies use them too.
- **Enemies use items**: the people you fight can carry charms, bandages, tricks and Dustman or githzerai items by their level and class, and use them when they're hurt, when an ally is worse off, when you come close or when an undead ally needs embalming. The Gameplay page in both options windows shows the chances, and you decide how much of the leftovers you find. [Every enemy and every chance](https://b5635.github.io/pst-ee-forever/enemy-items.html) is on the website.
- **Gore**: hits splash blood that matches what was hit (flesh, bone, metal), criticals spray, hurt creatures drip, and stains stay on the floor for a while.
- **Status effects you can see**: panic, stun, blindness, poison and silence get their own particle effects, paralyzed creatures pulse yellow, unconscious ones lie down, and fire, cold, lightning and acid hits each have their own look with a flash of light.
- **Spell cinematics**: big spells keep the interface on screen, your own zoom comes back when they end, and the solid full-screen flashes are drawn see-through.
- **Main menu title**: the plate on the main menu reads "Torment Forever". There's a switch if you want the old one back.
- **Keyboard scrolling** at the same speed in every direction, and a one-click WASD layout in the options window.
- **More sounds at once**: up to 64 instead of 12, so footsteps and hits don't drop out in big fights. You can change the number.
- **Examine voice-over**: the "examine" (?) text you click in the world is read aloud too, and a new line or a dialogue cuts the old one off.
- **Faster voices**: a slider makes dialogue, examine lines and everything else that's read aloud quicker, up to twice as fast, without high-pitched voices. Off by default.
- **Journal, biographies, bestiary and descriptions read aloud**: the Nameless One reads your quests and journal entries, each companion tells their own biography, and the narrator reads the bestiary, items and spells. It stops when you move on.

<p align="center"><img src="docs/media/blood.gif" alt="Real-time melee on a Hive thug: blood splashes and sprays on crits, numbers coloured by damage type" width="640"></p>

### Voice-over

The mod can read the rest of the game's texts aloud too: examine text, quests, the journal, biographies, the bestiary and
item and spell descriptions. The voices come from a separate voice pack, and there are two to choose from. Both voice the
same dialogue, so install one of them:

| | [PST Revoiced EE](https://www.moddb.com/mods/planescape-torment-ee-ai-voiceovers/downloads/pst-revoiced-ee) by guoling222 | [PST AI Voices](https://www.nexusmods.com/planescapetormentenhancededition/mods/16) by Neverdrak |
|---|---|---|
| Dialogue | Yes | Yes, except the Nameless One's replies (on purpose) |
| Examine text, biographies, bestiary | Yes | Yes |
| Quests, journal, items and spells | Yes | Not yet |
| Pick who gets a voice | - | Companions, key characters, side characters, everyone else |
| Download | ModDB | Nexus Mods or [GitHub](https://github.com/Drakonian/planescape-torment-ai-voices) |

**PST Revoiced EE** covers everything the mod can read; I worked with guoling222 on it. **PST AI Voices** is the alternative
if you like its cast better or only want some characters voiced. Tick "Bestiary, Biography and Examine Voices" in its setup.
That part was made for this mod and is very new, so if your download doesn't have it yet, take the version from GitHub.

Each kind of text switches on by itself once its voices are there. Without a voice pack the game sounds as it always did.

Want to record your own, or voice another language? [`docs/VOICING.md`](docs/VOICING.md) explains which files the mod looks
for, and comes with a script that lists every text and packs your recordings into a mod.

---

## Installing

**You need:** _Planescape: Torment: Enhanced Edition_ **version 3.2.2.0** (64-bit), from **GOG or Steam**. Both stores
ship the same `Torment.exe`. Older versions are not supported: the plugin checks the game's code before it touches
anything, and switches a feature off rather than crash if the code doesn't match. I don't offer support for anything
other than this version, feel free to fork or make a PR.

1. Download `pst_forever-<version>.zip` from the [Releases page](https://github.com/b5635/pst-ee-forever/releases) or [Nexus Mods](https://www.nexusmods.com/planescapetormentenhancededition/mods/27).
2. Unzip it into your game folder, next to `Torment.exe` (for example `C:\GOG Games\Planescape Torment - Enhanced Edition`,
   or on Steam `steamapps\common\Project P`; in Steam: right-click the game, Manage, Browse local files).
3. Start the game as usual.

Works alongside WeiDU mods (tested with PST-UB-Reloaded).

### Linux (beta)

From v0.6.0 on there is a version for the native Linux game (GOG 3.2.2), with the same features as on Windows:

1. Download `pst_forever-linux-<version>.7z` from the [Releases page](https://github.com/b5635/pst-ee-forever/releases).
2. Unpack it into the folder with the `Torment` file, with your archive manager or `7z x -aoa pst_forever-linux-<version>.7z -o"/path/to/game"`
3. Start the game with `./pst_forever.sh`. The normal shortcut still starts it without the mod. The options window is `./pst_forever_config`.

Lighting and HD art are the same downloads as for Windows. So far I've only run it on Ubuntu 24.04 under WSL, so if you try it on a
real Linux PC or a Steam Deck, [tell me how it went](https://github.com/b5635/pst-ee-forever/issues). I haven't tried Steam's own Linux version.

**With Steam Proton or Wine:** use the Windows zip and set the launch options to `WINEDLLOVERRIDES="version=n,b" %command%`.

**With other UI mods:** Planescape Torment Forever changes the game's menu file only in memory when the game starts, never on disk, so
when you install it doesn't matter.
- **Book of Torment:** dialogue dice rolls work in all four of its dialogue styles, and the journal voice-over in its
  journal styles.
- **Book of Torment and Hidden Gameplay Options:** install Book of Torment first, then Hidden Gameplay Options. The other
  way round, Book of Torment's own button on the Graphics options screen goes missing, because its installer no longer
  finds that screen's Done button. The log (`menu:` lines) names the UI mods it finds and says when that button is missing.

**To update:** unzip the new version over the old one. Your settings are kept, and new options show up with
their defaults.

**To uninstall:** delete `version.dll`, `pst_forever.dll`, `pst_forever_config.exe`, the `pst_forever` folder,
and `override\PF*.*`, `override\ACT_06.WAV`, `override\SHAIR.BAM`, `override\PORTRT6.BMP`, `override\PORTRT7.BMP`, `override\PORTRT8.BMP` and (from 0.3.0 or older) `override\CONTAINR.2DA` from the game folder.

Please backup your saves before trying this, in case something screws up or future saves become messed up. This is especially the case if you have 8 party members enabled.

## Options

Run **`pst_forever_config.exe`** in the game folder. Options are grouped by what they do, and most come with a short
looping clip or a before/after slider (drag it, or just hover). Each switch says whether it's the recommended setting,
numbers have sliders, and the plain list of every other setting is under Advanced. Search is at the top. It follows your
Windows light or dark mode, or you can pick one.

The first time the game starts with the mod, a small window asks how you want to play: **Vanilla with enhanced graphics** or
**Recommended**, with or without the bigger party. **I'll configure it myself** opens the full options window with your pick already in, and the game
starts when you close it. It also says when the HD art, the lighting or the voices (it links PST Revoiced EE, on ModDB) are not installed yet. Players updating from an older version don't get asked. To see it again, turn on "Show the start choice again"
under Advanced on the Game and controls page.

The first time you open it, it offers a few engine settings that suit the mod: WASD camera keys, Always Run and no cosmetic
attacks. The Start page also checks what's installed (HD art, lighting data, PST Revoiced EE voices) and links to the
downloads you're missing. Changes apply the next time you start the game.

It also checks GitHub for a new version once a day (or when you click Check for updates). Update now downloads the release,
checks it and puts it in the game folder for you; close the game first. Lighting and HD art are still separate downloads.

<p align="center"><img src="docs/media/options_window.png" alt="The Planescape Torment Forever options window, Turn-based combat page" width="640"></p>

Everything lives in `pst_forever\pst_forever.ini` if you prefer a text editor. Setting a module to `0`
removes its hooks completely.

### Languages

The mod's own texts (both options windows, the turn-based HUD, the roll panels) follow the game's language when a
translation for it is installed in `pst_forever\lang`, and are English otherwise; `language` under `[text]` picks one by
hand. Translations ship for every language the game has: German, French, Polish, Korean, Brazilian Portuguese,
Italian, Russian, Ukrainian, Simplified Chinese and Czech. They are machine-made for now and want a native speaker's
review. Want to improve one or add another? [`docs/TRANSLATING.md`](docs/TRANSLATING.md) shows how: one
text file, no tools needed.

## Something went wrong?

- The log is at `<game>\pst_forever\logs\pst_forever.log`, and fights write a round-by-round
  `combat.log` next to it. Please attach both to bug reports.
- If someone walks a strange way in a turn-based fight, or attacks somebody you didn't click, attach `odd_orders.log`
  from the same folder too. It stays there when you restart the game.
- With other mods installed, please also attach `WeiDU.log` from the game folder.
- If the game crashes, the engine writes a dump to `Documents\Infinity Engine - Enhanced Edition\crash\`;
  attaching the newest one helps a lot.
- To rule the mod out, switch the suspect feature off in the options window (or all of them).

[Open an issue](https://github.com/b5635/pst-ee-forever/issues) with what you did, what you expected and what happened,
or ask on [Discord](https://discord.gg/AgRUs6wwVM).

---

## For developers

**Setting up for the first time?** Follow [`docs/DEVELOPING.md`](docs/DEVELOPING.md). With Claude Code, run
`/setup` in the repository; with Cursor or another agent, ask it to follow that guide ([`AGENTS.md`](AGENTS.md)
points it there).

Planescape Torment Forever is a C++ DLL loaded through a small `version.dll` proxy. Every hook is checked byte-for-byte
against the on-disk `Torment.exe` before it is installed. Game logic lives in pure functions with unit tests;
features are also tested in the running game by Lua scripts that load a save, play out a scenario and assert
on the result.

```powershell
tools\check.ps1
```

builds the project (MSVC 2019 v142, CMake, x64), runs the unit tests and verifies every hook. `tools\deploy.ps1`
copies the build into the game folder and `tools\launch.ps1` starts the game straight into a save.
See [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) for how it fits together and [`CLAUDE.md`](CLAUDE.md) for the
full list of tools, in-game tests and probes.

The pictures in this README come from those in-game tests: `tools\record.ps1` records a scenario
(ffmpeg Desktop Duplication), `python -I tools/readme_gifs.py` cuts the GIFs (ffmpeg + gifski) and
`python -I tools/readme_media.py` makes the stills.

If you still have trouble, feel free to contact me or point your favorite LLM at it.

## Credits and license

- The [GemRB](https://gemrb.org) project, whose code and lighting data several features are ported from.
- The [IESDP](https://gibberlings3.github.io/iesdp/) for decades of file-format documentation.
- [EEex-Torment](https://github.com/sad0/EEex-Torment) by sad0, the EEex port for PST:EE 3.2.2.0. Its engine audit,
  struct layouts and hook notes helped us check our offsets and function names and turned up bugs on our side.
  Thanks also to Bubb for EEex and InfinityLoader, which that port builds on. We use their findings as research
  only; no code from either project is in Planescape Torment Forever.
- [SadoEE](https://github.com/sad0/SadoEE), also by sad0 (MIT), a Baldur's Gate EE mod with parties of up to 32. Two
  things in our bigger party come from it: the rule that lets a dialogue action written for six companions reach
  the 7th and 8th too, and the party check that runs before every save.
- [BG2 HD Visual Project](https://github.com/Gaurox/BG2-HD-Visual-Project) by Gaurox (MIT). Our HD art started from its
  recipe: SeedVR2 7B for the maps, the upscaler settings, cutting maps into overlapping pieces, and rebuilding the map files.
  The code that draws the bigger map tiles is ported from
  [InfinityEngine-Enhancer](https://github.com/TheForgotten69/InfinityEngine-Enhancer) by TheForgotten69 (MIT), by way of
  Gaurox's version of it. More in [How the HD art was made](https://b5635.github.io/pst-ee-forever/hd.html#how).
- [BG Pathfinding Redux](https://github.com/zach-hopkins/bg-pathfinding-redux) by Zach Hopkins (MIT). The way attackers pick a
  spot around their target comes from its attack positioning, and the cranium rats climbing over each other from its enemy
  cooperation.
- [Sword Coast Stratagems](https://github.com/Gibberlings3/SwordCoastStratagems) by DavidW. Enemies carrying and using items, and most of
  what they leave being lost, is the idea of its "Potions for NPC" component. No code of it is in Planescape Torment Forever.
- [BG2RadarOverlay](https://github.com/tapahob/BG2RadarOverlay) by tapahob (Aleksandra Lukianchenko, MIT). The spell area
  preview is its idea, and so are the darkened surroundings, the glowing rim and marking who gets hit.
- [PSTEE-PassCoop](https://github.com/prwockle/PSTEE-PassCoop) by prwockle (MIT). The multiplayer test's menus, lobby
  screens and crash fixes come from it.
- [OpenAL Soft](https://github.com/kcat/openal-soft) by Chris Robinson (LGPL), the sound library that plays the game on surround
  speakers and headphones. We ship it unchanged in `pst_forever\openal`.
- [IE AutoSpriter](https://github.com/Incrementis/IE-AutoSpriter-) by Incrementis, the Blender add-on that renders the
  character maker's hero sprites.
- Fire, explosion and smoke in the hit effects: [Unity Labs' free VFX flipbooks](https://unity.com/blog/engine-platform/free-vfx-image-sequences-flipbooks)
  (CC0). The screaming skull: [Human Skull](https://opengameart.org/content/human-skull-0) by CDmir (CC0).
- The frames in the in-game options window are cut from Beamdog's PST:EE UI renders, which they put out for
  modders to use ([PlanescapeTormentUI.zip](https://files.beamdog.com/files/PlanescapeTormentUI.zip)).
- Beamdog and Black Isle for the game.

Planescape Torment Forever is free software under the **GNU GPL v2 or later** ([COPYING](COPYING)). It contains no game
files; you need your own copy of _Planescape: Torment: Enhanced Edition_.
