# Enemies use items

`[gameplay] enemy_items` lets the people you fight carry charms, bandages, candies and tricks, and use them, in real time and in
turn-based fights. On by default, off in both Vanilla presets, live in both options windows (page Enemy items).

The idea comes from "Potions for NPC" in [Sword Coast Stratagems](https://gibberlings3.github.io/Documentation/readmes/readme-stratagems.html)
by DavidW: enemies get potions by class and level when they appear, not when they need one, so what they drink is what you could have
found, and only a quarter of what they leave can be picked up. The items, the numbers and the code here are our own.

For players: `docs/enemy-items.html`, on the website. The chance and at-least-one tables there are checked by
`tests/tools/test_website.py` against `foe_items.h`; the icons are made by `tools/make_item_icons.py` from the inventory BAMs the game
gives each item.

## Where the code is

| File | What it does |
|---|---|
| `src/core/foe_items.h` | Who may carry items, the table, the dice, what to use on whom. No engine calls. Both options windows draw the table from it |
| `src/modules/gameplay/foe_items_module.cpp` | Hands the items out, keeps them from dropping, uses them in real time |
| `src/modules/tbc/tbc_module.cpp`, `FoeItemTick` | Asks once at the start of an enemy's turn, and gives the order as its action |
| `data/override/PFEJAR.ITM` | The game's jar of embalming fluid with its target changed from the user to another creature (the original `EMBALM` item only works on its user). Made by `tools/make_pfejar.py` |
| `tests/unit/test_foe_items.cpp` | The rules |
| `tests/ingame/scenarios/S190*.lua` | The same in the game, turn-based and real time |
| `tools/make_item_icons.py` | The item icons for the website, from the game's own inventory BAMs |

## Who

People only: GENERAL.IDS humanoid, good or bad, and RACE.IDS human, aasimar, githyanki, githzerai, Thokola, tiefling or bariaur. The game files
a few others under human, so the Transcendent One, Trias, the incarnations, Ignus, the Lady and some more are left out by their body, and
anyone with over 1000 hit points too.

Most thugs are neutral until a dialogue turns them on you. Anyone with a fighting class therefore gets their items when the party first comes
within 80 feet. Townsfolk (no class) get theirs if they become enemies. Someone who already carries an item of a kind gets no second one.

Dustmen (FACTION.IDS 2) have their own roll for embalming items, and githzerai (RACE.IDS 30) their own roll for Whispering Flasks. Those
rolls do not depend on class.

## What

One roll for each kind, at most one item of it. Fighters, thieves and townsfolk roll for healing, protection, strength or luck, tricks and
candies. Mages roll for healing, their armor spell, tricks and candies. Priests roll for healing, tricks and candies. Dustmen and githzerai
also roll for their own kind. The table is `kItems` in `foe_items.h`. "How often they carry items" multiplies every chance; a kind that
would pass 100% shares the 100 out (the rounding remainder goes to the earlier rows, so the group still adds up to 100).

**Healing (everyone)**

| Item | 1-2 | 3-5 | 6-8 | 9+ |
|---|---|---|---|---|
| Bandages, heals 3 | 20% | 10% |  |  |
| Blood Fly Charm, heals 3, regeneration | 10% | 10% | 15% | 5% |
| Needle and Thread, heals 6 | 10% | 15% | 5% |  |
| Clot Charm, heals 9 | 25% | 40% | 20% |  |
| Blood Charm, heals 18 |  | 15% | 40% | 35% |
| Heart Charm, heals 27 |  |  | 15% | 45% |

**Protection (not mages or priests)**

| Item | 1-2 | 3-5 | 6-8 | 9+ |
|---|---|---|---|---|
| Bone Charm, +2 armor class |  | 10% | 15% | 10% |
| Cockroach Charm, +4 armor class |  |  | 5% | 15% |

**Protection (mages only)**

| Item | 1-2 | 3-5 | 6-8 | 9+ |
|---|---|---|---|---|
| Crunchity Candy, the spell Armor |  | 20% | 15% | 10% |

**Strength and luck (not mages or priests)**

| Item | 1-2 | 3-5 | 6-8 | 9+ |
|---|---|---|---|---|
| Knot Charm, the spell Strength |  | 10% | 15% | 10% |
| Lucky Candy, the spell Luck |  |  | 5% | 10% |

**Tricks (everyone)**

| Item | 1-2 | 3-5 | 6-8 | 9+ |
|---|---|---|---|---|
| Adder's Tear, the spell Adder's Kiss | 10% | 15% | 20% | 25% |
| Thrice-Blind Charm, the spell Blindness | 10% | 15% | 15% | 15% |
| Murk, the spell Blacksphere |  | 5% | 10% | 15% |

**Candies (everyone)**

| Item | 1-2 | 3-5 | 6-8 | 9+ |
|---|---|---|---|---|
| Blessed Candy, the spell Blessing | 10% | 15% | 15% | 15% |
| Holy Candy, the spell Protection from Evil | 10% | 10% | 10% | 10% |
| Mechanus Candy, the spell Call Lightning (not used in a fight) | 5% | 10% | 10% | 10% |
| Frosty Mint Candy, the spell Friends (not used in a fight) | 10% | 10% | 10% | 10% |
| Quivering Candy, the spell Strength | 10% | 15% | 15% | 15% |

**Dustmen only**

| Item | 1-2 | 3-5 | 6-8 | 9+ |
|---|---|---|---|---|
| Dustman Embalming Charm, Lesser: embalms the undead, heals 5, +1 armor class | 30% | 35% | 35% | 30% |
| Jar of Embalming Fluid: embalms the undead, heals 5, +1 armor class | 15% | 20% | 20% | 25% |

**Githzerai only**

| Item | 1-2 | 3-5 | 6-8 | 9+ |
|---|---|---|---|---|
| Whispering Flask, heals 8, the spell Aid | 30% | 40% | 45% | 50% |

Planescape has no potion of invisibility, so there is nothing to match that part of the original idea. Mechanus and Frosty Mint candies
are carried but the module does not use them in a fight.

## When

- Below half its hit points, or an ally of its side within 80 feet is worse off: the best heal it has for the worst-off one. An ally can
  be healed instead of the user. Healing that is already on its way counts, so two of them don't spend an item on the same wound.
- A Dustman with an undead of its side within 80 feet and in sight, while a fight is on: its embalming charm or jar goes on the undead,
  once each.
- Otherwise, if one of you is in sight: Adder's Tear, Thrice-Blind Charm or Murk goes on your party. Murk is aimed where it catches the
  most of the party; Blacksphere's area affects everyone except the caster's friends, so its own side is safe. This comes before its own
  buffs.
- Otherwise, with one of you within 30 feet and in sight and the user at least half health: protection, mage armor, strength or luck, and
  the usable candies. One of a kind at a time, and never an effect that already runs on the creature, whoever gave it. A caster hands
  the Knot Charm to a fighter ally who has no Strength yet. So does a fighter who already has Strength or also carries a Quivering Candy,
  which only works on its user.
- Adder's Tear and Thrice-Blind Charm skip a party member who already has that effect.
- If the target dies first, the user drops the order and keeps the item. If it can't get there in 6 seconds (someone stands in the
  way), it gives up and leaves that target to the others for 24 seconds.
- Real time: at most one item in 6 seconds, between its own attacks, steps and waits, and only outside a turn-based fight. Never into a
  spell, or while its script still has a variable to set. If it was attacking and its script gives no new order, it attacks again.
- Turn-based: the item is the turn's action. The real-time path stays out of the fight (`tbc::FightRunning()`), so it cannot use an item
  between turns.
- Items it had from the original game are used the same way. If it already carries one of a kind, no second one is rolled.

## What is left over

Each item handed out is rolled for once. If the party may not have it, the game's own "undroppable" flag goes onto it, so it is lost with its
owner. 25% by default. Items from the original game are never touched.

Before anything is handed over the creature gets a mark (`PFSTOCK`, a local variable of its own). It means "had its roll", also when nothing
came of it. The items only follow once the mark reads back, so nobody can have items without the mark and roll again on a later visit. Mark and
items are part of the savegame. Turning the option off stops the handing out and the using, but takes nothing back.

## Reading what happened

`pst_forever.log`: `enemy items: Athug (18001A), level 2, class 2: gets NEEDLE, TBCHRM, C_1106`, then where the items went and whether
you can have them, then `uses its TBCHRM on ...`. A targeted use logs the target; a self use does not. The game's own message log says
"Alley Thug uses: Clot Charm". A failed or lost item says `did not get to use its ...`.

`PSTF_FoeItems([on[, chance[, recover]]])`, `PSTF_FoeStock(id)` and `PSTF_GroundItems()` are the probes, described in the module.

## Tests

- Unit: `tests/unit/test_foe_items.cpp` — table, group and class limits, healing an ally, embalming an undead, the harmful tricks, candies,
  the group order, the options table and the amounts the party AI counts with.
- In game: `S190` (turn-based self heal), `S190b` (real-time rolls, flags, recovery, the mark), `S190c` (who gets the special rolls,
  ally healing, the lesser charm, a Whispering Flask and the jar of embalming fluid on undead), `S190d` (Adder's Tear, Thrice-Blind,
  Quivering Candy and Murk), `S190e` (turn-based healing of an ally), `S190f` (a whole brawl with nothing staged; real time with
  `-Env @{PSTF_TBC_NOFIGHT='1'}`) and `S190g` (eight small scenes: who heals whom, who hands a buff on, and that nobody gets one twice).
