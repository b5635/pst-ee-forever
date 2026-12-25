# Hero sprites: how they are made and how to add more

The character maker's eight heroes (Amazon, Assassin, Barbarian, Druid, Necromancer, Paladin, Sorceress, Warlock) are Diablo
II: Resurrected models, posed and rendered into Torment's sprite format. This page is the whole path from Diablo's files to
the game. What the heroes do in the game is in [MULTIPLAYER_PLAN.md](MULTIPLAYER_PLAN.md), "The Diablo heroes".

## Which steps do I need?

| I want to | Do |
|---|---|
| Change contrast, sharpness or colours | edit `pack.py`, then steps 5 to 7 |
| Change a hero's height | `K` in `sprite.py`, delete that hero's `.done` files, then steps 4 to 7 |
| Change a move | `MOVES` / `OWN` in `clips.py`, then steps 2 to 7 for that hero |
| Change the light or camera | `scene.py`, then steps 3 to 7 |
| Change a portrait or paperdoll | step 8 (`dolls` for the paperdolls alone) |
| Add a weapon type | "A new weapon type" below |
| Add chain and plate sprites | "Armour" below |
| Add a hero | "A new hero" below |

## Where things are

| Path | What | In git |
|---|---|---|
| `D:\d2r-classes\raw` | what came out of Diablo | no |
| `D:\d2r-classes\tools` | the scripts that run | a copy in `tools/d2r` |
| `D:\d2r-classes\png` | textures as PNG | no, step 2 makes them |
| `D:\d2r-classes\work\CLASS` | meshes, moves, Blender scenes, paperdoll renders | no, steps 2, 3 and 8 |
| `D:\d2r-classes\work\r\CLASS\WEAPON\LOOK\{pic,shadow}` | the rendered pictures, 6560 of each per look | no, step 4 |
| `D:\d2r-classes\bam` | the finished game files | copied to `data/chargen/heroes` |
| `D:\d2r-barbarian\weapons`, `D:\d2r-barbarian\png` | weapon models and their textures | no |
| `D:\ie-autospriter` | Blender 4.5 with the IE AutoSpriter add-on (0.38.43) | no |

The scripts have these paths written into them, so they run from `D:\d2r-classes`, not from the repository. After changing one,
copy it to `tools/d2r` and commit it. Both folders on another PC: same paths, or change them in the scripts.

`data/chargen/heroes` goes to the game folder with `tools\deploy.ps1`. It never goes in a release zip.

## The names

A sprite file is `D<move><hero><look><weapon>B.BAM`, for example `DWLKCLAB`: walk, Sorceress, leather, axe.

- Hero: A Amazon, S Assassin, B Barbarian, D Druid, N Necromancer, P Paladin, C Sorceress, W Warlock
- Look: L leather, C chain, P plate. Diablo calls them `lit`, `med` and `hvy`.
- Weapon: F fists, A axe, C club, D dagger, H hammer
- Move: 17 of them, listed in `clips.py`

One set (hero + look + weapon) is 17 files. One look of one hero is 85 files.

## The steps

Run these in Git Bash from `/d/d2r-classes`.

**1. Get the files out of Diablo.** Open `E:\Diablo II Resurrected` in CascView (`D:\CascView`, 2.4) and extract, with folders:
`data/data/hd/character/player/<class>` to `raw`, and `data/data/hd/items/weapon/<kind>` to `D:\d2r-barbarian\weapons`. The
eight classes, all their armour looks and the axe, club, hammer and knife folders are already there.

**2. Bake**: models, textures and moves into something Blender can read.

```
python -I tools/bake.py amazon
```

It needs `tools/bitknit.dll`, Granny's decompressor. Build it from `bitknit.cpp` with `tools/d2r/build_bitknit.ps1` if it is gone.

**3. Scenes**: one Blender file per hero and weapon. `render_all.sh` makes the missing ones itself. After changing `bake.py`,
`clips.py` or `scene.py`, build them again with `bash tools/rescene.sh` (all heroes). It leaves the detailed scenes that
paperdolls use alone, except the dagger's: delete `work/CLASS/<weapon>_hi.blend` and step 8 makes them again.

Old pictures stay until their `.done` file is gone, so delete those too after any change here.

**4. Render.**

```
LOOKS=L bash tools/render_all.sh 6 amazon assassin
```

The number is how many Blenders run at once. **Without `LOOKS=L` it also draws chain and plate, three times the work.** Finished sets
have a `.done` file in `work/r/CLASS` and are skipped, so a stopped run carries on where it was. To draw a set again, delete its `.done`.

**5. Pack** into game files.

```
bash tools/pack_all.sh amazon assassin
```

It says `MISSING` for any set without its 17 files. One hero alone: `python -I tools/pack.py amazon L`.

**6. Copy and measure.** Only the sprites, `D*.BAM`:

```
cp bam/D*.BAM /d/pst-ee-forever/data/chargen/heroes/
```

Then from the repository:

```
python -I tools/sprite_sizes.py list
python -I tools/sprite_sizes.py shade
python -I tools/sprite_sizes.py sheet build/tmp/heroes.png
python -m pytest tests/tools/test_sprite_sizes.py -q
```

`--heroes D:/d2r-classes/bam` on `list` or `shade` measures before you copy.

**7. Into the game.** `tools\deploy.ps1`, then `tools\mp\test_heroes.ps1 -Only amazon,assassin`. It closes a running game.

**8. Paperdolls and portraits.** `bash tools/dolls.sh amazon`. It skips paperdolls that exist: delete `work/CLASS/p/doll_P<weapon>.png`
to redo one. The faces are always made again. It writes `IVP*`, `STP*`, `WMP*`, `AMP*` and `MOS97*` into `bam`; set `FACES_OUT` to
write somewhere else first. **The stone and dead faces (cycles 7 and 9) were made by hand and a new run writes over them.** `python -I tools/faces.py CLASS dolls`
remakes only the paperdolls and leaves the faces alone. Test: `tests/tools/test_hero_portraits.py`.

The paperdolls are softened to look like the companions' in EE: the figure is shrunk about 4.1 times and blown up again
(`EE` and `soft` in `faces.py`), with no sharpening. Every weapon's doll is placed where the fists' doll of the same look stands, so
the figure doesn't move when a weapon goes in its hand. On 2026-12-24 the shipped dolls were redone from the shipped pictures
(figure cut from the fire, softened, moved back); a `dolls` run from the renders gives the same look, cleaner.

## What we aim for

Measured on the game's own people with `sprite_sizes.py`:

| | The game | Ours |
|---|---|---|
| Men, standing | 76 to 84 px | 79 to 84 |
| Women, standing | 77 to 79 px | 78, Amazon 81 with her topknot |
| Darkest tones | 27 to 56 | 27 to 53 |
| Speckle (`grain`) | 0.20 to 0.27 | 0.19 to 0.25 |

Diablo's women are smaller than Torment's, so `K` draws them larger: Amazon 7 %, Assassin 12 %, Sorceress 11 %. The heads
grow with them and still look right.

## A new weapon type

Say a sword, letter `S`, item code `S1`. Items carry their code at ITM 0x22. Many of PST's short swords have none, and those
show as fists: the list is in MULTIPLAYER_PLAN.md, "How a weapon gets drawn".

Art, in `D:\d2r-classes\tools`:

1. Extract the weapon's folder (step 1). Turn its textures into `weapon_<model>_{alb,nrm,orm}.png`:
   `python -I tools/texture.py D:/d2r-barbarian/png <the .texture files>`.
2. `clips.py`, `WEAPONS`: letter, name, Diablo's stance and the second attack. Every class has `1hs` (swing), `1ht` (stab),
   `2hs`, `2ht`, `stf`, `bow` and `xbw`. `survey_CLASS.txt` lists all the clips.
3. `bake.py`: add the model to the weapon list, with its path.
4. `scene.py`: `GROW` (how much bigger than Diablo's, 1.35 to 1.4 for the big ones, or it vanishes at this size) and `BLADE`
   (which part items recolour).
5. The weapon letters `FACDH` / `F A C D H` are also in `pack.py`, `faces.py`, `render_all.sh`, `pack_all.sh`, `rescene.sh`, `finish.sh`
   and `dolls.sh`.
6. Steps 2 to 8 for all heroes. To draw only the new sets, leave the other `.done` files alone.

`1ht` and `1hs` clips on the Warlock come from the Necromancer (`k2` in `bake.py`). Other stances need the same there, since the
Warlock's own weapons float beside his hand. `bake.py` takes one weapon in the right hand; a bow or a shield needs work on
that first (`R_weapon_attach`).

Code, in `src/modules/chargen`:

1. `chargen_body.h`: `kBodyWeapons`, the codes in `BodyFor`, the swing sounds in `BodyIni`.
2. The set numbers. A hero has 16 numbers, 15 used (3 looks x 5 weapons), and the 5 is written out in several places (`/ 5`,
   `% 5`, also in `chargen_module.cpp`). **Don't renumber: saves hold these numbers.** Give new weapons a block of their own, 0x380 on is
   free, and teach `HeroOf`, `BodyFor` and `BodyLetters` about it. Check a new range against RESDATA.INI first.
3. Only if players should pick it as a weapon skill: `Skill`, `kSkillFacts` and `SkillsOf` in `chargen_rules.h`, a `cg.skill_*` text, and
   the chat line that sends a character to the other players (one digit per skill, so every PC needs the same version).
4. Tests: `tests/unit/test_chargen.cpp` and the weapon steps in `tests/ingame/hero.lua` and `hero_play.lua`.

## Armour

Everyone wears leather, whatever they put on. We had three armour items of our own and took them out on 2026-12-23. The
models for chain and plate are extracted, their paperdolls are made, and their set numbers are reserved. Missing: the sprites and
the code that picks them.

1. Sprites: `LOOKS='C P' bash tools/render_all.sh 6`, then `LOOKS='C P' bash tools/pack_all.sh`, and copy as in step 6. That is 80 sets,
   twice the leather work.
2. Nothing to do for the lookup: `SetUpHeroes` sees which sets have pictures and uses the leather ones for the rest.
3. Code: `BodyFor` has to add `5 * look` again, and `DressHeroes` has to read the worn armour (`engine::ItemAt(id, 8)`, slot 8 in the
   running game, 1 in a CRE file) and turn it into a look. Commit `bdfa968` has the old version, with `kArmours` and
   `BuildArmour` for items of our own. Going by the game's own armour items would need a rule for which count as chain or plate.

## A new hero

`CLASSES` in `clips.py`, the class lists in the `.sh` files, `CODE` in `faces.py`, `kHeroes` in `chargen_body.h` (a free letter and a free
block of 16 numbers), a face in `chargen_rules.h` and a row in `data/chargen/races.tsv`. A model from somewhere else needs its own
`bake.py`: everything after that only reads `mesh_*.npz` and `clips.npz`.

## The turn order card pictures

The turn order cards show a knees-up picture of each hero: `PFTCAMA`, `ASS`, `BAR`, `DRU`, `NEC`, `PAL`, `SOR`, `WAR`. They are the same kind of
file as the game's bestiary pictures, MOS V2 at 316 x 492, each with its own page (`MOS9860.PVRZ` to `MOS9867.PVRZ`). The PNGs are in
`data/chargen/heroes/cards`. These are only for the cards, so don't use them in the bestiary or on the biography screen.

```
bash tools/cards.sh            # all eight, about a minute and a half; or cards.sh druid paladin
```

It needs Diablo II Resurrected installed (`casc.py` reads the crypt's pieces straight from it, no CascView) and `work/CLASS/F_hi.blend` from
step 3. It also writes `D:\d2r-classes\cards\sheet.png`, which shows ours beside the companions' pictures at full and at card size. Look at
that after a change, because the small size is the one the player sees.

- `cardpose.py`: which moment of which Diablo clip a hero stands in, and what they hold. `--try CLASS CLIP:TIME` bakes a trial.
- `card.py`: the crypt, the lights, and per hero the turn, the place in the frame (`see` = how much of them shows, `over` = room over the head;
  heads sit as close to the top edge as the companions') and the object behind them.
- `cards.py`: colours, the soft black frame, the game files.

The model for all of it is how the companions look in the bestiary: Annah, Dak'kon, Vhailor and the Nameless One stand mostly at ease, in one
hard white light, with teal stone on the left, rust colours low down and black on the right.

## Testing with weapons

New characters start with nothing. `[dev] starting_gear=1` gives them one of each weapon their class can use, and the hero tests
switch it on by themselves. In multiplayer every PC needs the same value.

## Time and memory

On this PC, 2026-12-23: 15 sets took about an hour with 6 to 9 Blenders, so all 40 leather sets are around 3 hours. Nine at once
left under 3 GB of memory free, and a pack running beside them failed for lack of it. Six is safe. Packing takes a few minutes per
hero with nothing else running, more beside renders, and needs about 1 GB.

## Going back

The art before the 2026-12-23 change is in `D:\d2r-classes\work\bam_before`, the women's old renders in `work\r_before`, and
`work\REVERT.txt` says how to put them back. Before a big change, make such a copy: `cp -r bam work/bam_before_<what>`.

## Things that go wrong

- **A set with files missing crashes the game.** The engine doesn't check. `pack_all.sh` prints `MISSING`; don't copy until it is quiet.
- **`cut off by the picture edge`** from `pack.py`: a pose leaves the 256 px picture. Make the weapon or the hero smaller, or `SIZE` in
  `scene.py` larger (`pack.py` has 256 and the foot point 128, 158 written in).
- **`FAILED` in the render output**: the reason is in `work/r/CLASS/<set>.log` and `.err`.
- **Patterned clothes look speckled**: too much sharpening, `sharp` in `pack.py`.
- **The weapon has the wrong colour**: palette entries 224 to 255 are what items recolour. `pack.py` finds them by the cyan `scene.py` paints
  on the blade.
- **Never upscale or edit the BAMs by hand.** The next pack writes over them.

Small helpers in `tools/d2r`: `moves.py` and `beside.py` put a hero's frames next to the Nameless One's, `stick.py` and `skills.py` show what a
Diablo clip looks like before you bake it, `castsheet.sh` shows both casts.
