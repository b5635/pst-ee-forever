# Weapon actions: what is built, what to test, what is left

`[gameplay] weapon_actions` (Gameplay page, live, on by default, needs `[tbc] maneuvers`). Branch `weapon-actions`.

**State:** played through in the Windows game (2026-12-31): every action, its sounds, icons, uses through save, load and rest, enemies and
creatures using them. Not run in the game: the native Linux build (it builds, its unit tests pass) and two PCs in multiplayer.

## 1. What is built

| Weapon | Actions |
|---|---|
| Axe | Cleave: target and up to 3 other enemies within melee reach, half damage, each with its own rolls. Lacerate: save vs death or 2 damage at the start of its next 2 rounds |
| Hammer | Mighty Strike: damage rolled twice, the higher counts. Concussive Blow: save vs death or 2 THAC0 penalty for 2 rounds |
| Club, mace | Sunder Armor: save vs death or 1 AC penalty for 2 rounds. Concussive Blow |
| Dak'kon's blade, other swords | Cleave, Mighty Strike |
| Dagger, punch dagger | Precise Strike: +2 to hit. Lacerate |
| Fists, fist weapons, Fall-from-Grace | Flurry of Blows: one more attack, all attacks of the round at -2. Concussive Blow |
| Ignus | Flare: save vs spell or 1 THAC0 penalty for 3 rounds. Fire Blast: save vs spell or 1d4 more fire damage |
| Morte | Chomp: 1d3 more damage. Rend: 1 damage at the start of its next 2 rounds, no save |
| Nordom | Steady Shot: +2 to hit. Piercing Shot: up to 3 creatures in the bolt's way, half damage, each with its own rolls |
| Creatures without a weapon | Claws: Rend. Teeth: Chomp. Heavy bodies: Brutal Slam, which is Mighty Strike under another name |

Every action counts for the first attack of the round only and has its own 2 uses until a rest. A creature's uses go by its maximum hit points: none
under 15, 1 from 15, 2 from 35, 3 from 60 (`UsesFor`). How the code runs is in CLAUDE.md under "Weapon
actions"; the rules are in `src/modules/tbc/weapon_actions.h`, the engine side in `weapon_actions.inl`.

### Choices made where the request left room

Change any of these if it isn't what you meant.

1. **Precise Strike has no save.** The request names a save vs death, but the action has no lasting effect that a save could avoid.
2. **`fireball.ogg` plays as Ignus throws**, for Flare and Fire Blast alike, hit or miss (the user's answer). Nothing more plays when it lands.
3. **Other swords count as Dak'kon's kind.** The game has few: the skeleton's great sword, celestial fire, invisible enemy swords.
4. **Cleave only strikes whom the attacker's weapon reaches** from where it stands (the user's call; 3 cells between two people), at most 7 feet from the
   target, the closest to it first (`CleaveOthers`). While you aim from afar the rings go by where it will stop (`SwingSpot`).
5. **Piercing Shot always counts the creature you aimed at**, plus the first two it meets on the way. With more in the way, the ones after those two
   are spared, not the target. The line is 1.6 feet wide to each side (`kPierceFeet`).
6. **Only enemies are hit** by Cleave and Piercing Shot, never your own side.
7. **A second wound doesn't add up.** The worse one counts and starts anew. Wounds end with the fight.
8. **Who uses them:** your party, and enemies that are people (the same list as Enemies use items) or hold a real weapon,
   and creatures that fight with their bodies (section 1.1). Humanoids that aren't one of the peoples don't, nor undead without a weapon, but for ghouls.
9. **Turn-based fights only**, as Trip and Block.
10. **The first attack takes the use**, hit or miss. An action you armed and never swung costs nothing.
11. **One text a target, as Trip's** (the user's call): "Cleave: Missed", "Failed" (blocked or saved) or "Success". Nothing over the attacker as the swing starts, but for
    Flurry of Blows and Piercing Shot: only their name shows, over their user, and their targets show "Miss!" or the damage as always.
12. **What stays on a target has a status icon**, the action's own picture with the rounds left: Lacerate, Rend, Concussive Blow, Sunder Armor, Flare.

### 1.1 How creatures strike

The table is `kBeasts` in `weapon_actions.h`, one row for each body of the game's own creatures. Most of them hold no weapon item, or the engine's bare
fists, and those count as crushing: a rat would slam. So the body says how it strikes, and a creature weapon of its own (claws that slash, teeth that
pierce) can change that where the body allows it.

| Strikes with | Bodies |
|---|---|
| Claws (Rend) | Abishai, cornugon, Fhjull, glabrezu, ghouls and Acaste, grillig, trelon, wererats and Mantuok |
| Teeth (Chomp) | Cranium rat, lim-lim, trocopotaca, tuscampa, vargouille, worm |
| Its weight (Brutal Slam) | Gronk, lemure, modron, nupperibo, sohmien, stone golem, trigit |

Creatures of other mods get an action only from a creature weapon of their own, by its damage type. Shadows and drones have none. The names of the bodies
come from the game's RESDATA.INI and what they look like from descriptions, not from the game: correct a row if one looks wrong there.

## 2. Test in the game (in this order)

Install the branch's build, start with `[gameplay] weapon_actions=1`. The log to read is `pst_forever\logs\combat.log`, lines `MOVE` and `AI`.

### Step 1: the scripted runs

| Run | Shows | Passes when |
|---|---|---|
| `tools\scenario.ps1 -Id S192` | The Nameless One with an axe, hammer, club, dagger and knuckles, each action once | ends with `ok` |
| `tools\scenario.ps1 -Id S192b` | Both AIs choose by themselves | ends with `ok`, `AI ... weighs` lines read sensibly |
| `tools\scenario.ps1 -Id S192c` | Vargouilles and a wererat: which action, and uses by hit points | ends with `ok` |
| `tools\scenario.ps1 -Id S192e` | Lacerate on a thug whose save vs death succeeds: no wound, no icon, the half-size hit effect | ends with `ok` |
| All three again with `tools\with_ini.ps1 -Set 'gameplay.weapon_actions=0'` | The checks notice when it is off | all fail |
| `tbc_moves.lua`, `tbc_moves2.lua`, `tbc_guard.lua` (run lines in their headers) | Trip, Knockdown, Block and attacks of opportunity still work: they share the changed hit filter | end with `ok` |
| S189, S189b | Ghouls still paralyze: same swing hook | end with `ok` |

They have all run in the game (2026-12-31, S192, S192b, S192c, S192d, `tools\weapon_uses.ps1`; 2027-01-01, S192e and
`tests\ingame\strike_look.lua` with the full and saved looks). If one fails, first check the scenario itself.

### Step 2: the parts most likely to be wrong

These rest on facts about the engine that could not be checked here.

1. **Halved and raised damage** (`WeaponDamage`). Expected: `cleave on X: damage 8 -> 4` in combat.log, and the same number over the head. If there is
   no such line, the blow's damage effect has dice, a spell parent, or no source id: log those fields in `HookDamageApply` and correct the test there.
   See "Better damage hook" in section 4.
2. **The extra rolls** (`engine::ExtraHit`). Expected: a die roll line per creature struck, no crash, and the round's attacks left unchanged.
3. **Damage on the others and the bleeding** (op 12, timing 1, no dice). Expected: `cleave 3 damage (type 256)`, the number over the head, pain, and a
   death that counts as the attacker's (experience).
4. **THAC0 and AC penalties.** `PSTF_Stats(id)` before and after: Concussive THAC0 +2, Flare +1, Sunder AC +1 (higher is worse). They should last
   exactly 2, 3 and 2 of the victim's own turns.
5. **Lacerate's save.** It rides on an AC change of 0. The save banner must show, and `Lacerate: Success` must match a failed save.
6. **Flurry of Blows.** With 1 attack a round it makes 2, with 2 it makes 3. Watch that the turn doesn't end early, also with `[tbc] quick_attacks=0`.
7. **Nordom.** Which item and ability is selected decides everything for him: `PSTF_WeaponActs()` must say `nordom steady=2 piercing=2`. His hit sounds
   wait until the bolt lands (1.5 s at most).
8. **Uses.** Use one, end the fight, wait 5 seconds, save, quit, load: the button shows 1. Then rest: 2 again. Then use one, travel to another
   area: still 1. `[menu] wait_instead` (4 hours) must not give uses back.

### Step 3: look and listen

1. Wind-up: slow start, quick finish, as Trip. Pullback and shoot for Nordom. Trip still sounds blunt, the axe still sounds like an axe.
2. Each sound: cleave (also on a miss), maim, mighty, concussive and sunder on the hit, fireball as Ignus throws. Are they too loud next to the
   game's own?
3. Rings under the right creatures while you point at an enemy with Cleave or Piercing Shot armed. Do the struck ones match the rings?
4. The hits' looks: run `tests\ingame\strike_look.lua` (run line in its header), then watch them in a fight. The burst sits on the chest, comes with
   the hit (for a shot: as it lands), points away from the attacker, and hides behind walls and creatures in front. Check a rat and a giant for
   size, a skeleton for Lacerate (a gold cut, no blood), Ignus for one fire per hit and not two, and the light it casts at night.
5. A bleeding creature drips clearly more, also at full health.
6. Hotbar: icons, uses left in the corner, gold number when armed, right-click description. Both layouts, and with `[tbc] bar_moves_only=1`.
7. The chance beside the cursor: 10 points less with Trip or Flurry armed, 10 more with Precise Strike or Steady Shot, at once when you click.
8. Swap weapons in a fight: the buttons follow, an armed action of the old weapon is gone.
9. The option in both options windows: off and on again in a fight.

### Step 4: multiplayer, two PCs

1. A guest's Cleave on the host's creatures, and the other way round: damage halved once, not twice, and the victims' PC rolls the saves.
2. Text, sounds and heavier dripping show on both.
3. Uses of a guest's character after saving on the host. Only the owner's game writes the variable, and whether it reaches the host's savegame is
   not known. If it doesn't, the owner has to tell the host (a new `ActMsg`) and the host writes it.

### Step 5: Linux

The new code uses no new addresses, so what works for Trip should work here. Run S192 on the native game too: the ranged and melee call sites are
numbered differently there (`kMeleeHitSites`).

## 3. The look of the hits

Drawn by our own shader, after Baldur's Gate 3's weapon attacks. `tools/strike_preview` draws them all without the game.

| Action | Look |
|---|---|
| Cleave | A gold arc sweeps across, 18 sparks after it |
| Lacerate | Our blood: a sheet of it whips round after the blade |
| Mighty Strike | The big one: gold rays, a smoky ring, 34 sparks all round |
| Concussive Blow | A blue ring and a four-pointed star, few sparks |
| Sunder Armor | Pale blue splinters, 24 heavy sparks that drop |
| Flare | Our fire: a blue flash, then a tall jet of flame up the body with blue flames in it, embers shoot up |
| Fire Blast | Our fire: a fireball bursts, two more beside it, small ones fly off, black smoke and a shock wave |
| Chomp | A bite of sparks: two curved rows, longest at the fangs, snap shut on it, then a small pale burst and the sparks fly out sideways and drop |
| Rend | Our blood: three long jets, one after the other, and a weaker spurt after each |
| Precise Strike | A thin pale lance and a small star, 7 narrow sparks |
| Flurry of Blows | A small gold burst for each hit, each in another spot |
| Steady Shot | A thin pale bolt of light flies dead straight into the target, then a small eight-pointed star |
| Piercing Shot | A heavy gold bolt with a twisting trail flies through everybody in its way and out behind the target, sparks out of each back |

Lacerate and Rend are the gore module's blood (`Particles::Tear`), Flare and Fire Blast the status effects module's fire (`Fx::Flare`, `Fx::Blast`, built
on `Fx::Burn`). On a body without blood, or with those effects switched off, a burst of light stands in for them. When the blow does fire damage too, the
usual burning is left out, so there is one fire and not two.

Shape, colour, size and sparks are one row each in `kStrikeLooks` (`src/modules/tbc/strike_fx.h`). They show only while weapon actions are on.
When the blow hits but the saving throw succeeds and the lasting effect is not applied, the same hit is shown at half size with half the sparks
(`SavedStrikeLook`, `kStrikeSavedScale`), and the blood, fire and fireball are called with `strength` 0.5; the hit effect is shown when the save
result is known (`weapon_actions.inl` ActCheck), not at the swing. This covers Lacerate, Concussive Blow, Sunder Armor, Flare and Fire Blast.

## 4. What is left

| Task | Where | Notes |
|---|---|---|
| Better damage hook | `src/engine/combat.cpp`, both symbol manifests | Ask the engine for the weapon's damage instead of rolling it: hook Swing's two calls of `CGameSprite::Damage` (Windows RVA 0x4342F1 melee, 0x43407F ranged, worked out and not verified; Linux 4E8A20). Then Cleave's others and Mighty Strike's second roll get every bonus the engine knows. Today `BlowOf` counts dice, the item's bonus, strength and the damage bonus stat, not proficiency or backstab |
| Loudness of the 8 sounds | `sounds/README.md` | Not measured against the game's own |
| Balance | `kActs`, `ActWorth` | Do enemies use them too often? One attack in four is always plain, `kActWorthIt` is the bar to clear |
| Translations | `data/lang` | All ten are machine-written: a native speaker should read the names |
| Media | options window, website | A clip for the Gameplay card and a line in `docs/weapon-actions.html` once it has been seen in the game |
| Merge | `main` | After steps 1 to 3. Then change "not run in the game yet" in CLAUDE.md |

Known gap: loading a later savegame of the same game can look like a rest when exactly the same uses were spent in both. It gives those uses back.

## 5. Reference: item types in the game's own files

The item file's type (0x1C) decides, except for hand weapons, where the name does (`EdgedHandWeapon`): the damage type there misleads.

| Type | Items | Kind |
|---|---|---|
| 0x19 | 18 axes | Axe |
| 0x15 | 15 hammers | Hammer |
| 0x11 | 47 clubs and maces | Mace |
| 0x10 | 59 daggers | Dagger |
| 0x13, 0x14, 0x39, 0x45 | 37 small swords (Dak'kon's blades KARACH and its forms, celestial fire, invisible swords), the skeleton's great sword | Sword |
| 0x1C | punch daggers, SMALLSWD, UMEI | Dagger |
| 0x1C | FIST, FISTIRON, KNUCKLES, IRON1-3, gauntlets, GTOUCH, GKISS | Fist |
| 0x1C | ZFIST, ZFISTW, SHADOW1-3, SAVANT, SHARD, POLEARM | none |

Morte, Nordom and Ignus are known by who they are (SPECIFIC.IDS 9, 4, 5), not by the item.
