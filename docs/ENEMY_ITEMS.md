# Enemies use items

`[gameplay] enemy_items` lets the people you fight carry charms and candies and use them, in real time and in turn-based fights. On by
default, off in both Vanilla presets, live in both options windows (page Enemy items).

The idea comes from "Potions for NPC" in [Sword Coast Stratagems](https://gibberlings3.github.io/Documentation/readmes/readme-stratagems.html)
by DavidW: enemies get potions by class and level when they appear, not when they need one, so what they drink is what you could have
found, and only a quarter of what they leave can be picked up. The items, the numbers and the code here are our own.

For players: `docs/enemy-items.html`, on the website. A change of the table in `foe_items.h` needs its numbers changed too
(`tests/tools/test_website.py` compares them).

## Where the code is

| File | What it does |
|---|---|
| `src/core/foe_items.h` | Who may carry items, the table, the dice, what to use when. No engine calls. Both options windows draw the table from it |
| `src/modules/gameplay/foe_items_module.cpp` | Hands the items out, keeps them from dropping, uses them in real time |
| `src/modules/tbc/tbc_module.cpp`, `FoeItemTick` | Asks once at the start of an enemy's turn, and gives the order as its action |
| `tests/unit/test_foe_items.cpp` | The rules |
| `tests/ingame/scenarios/S190*.lua` | The same in the game, turn-based and real time |

## Who

People only: GENERAL.IDS humanoid, good or bad, and RACE.IDS human, aasimar, githyanki, githzerai, Thokola, tiefling or bariaur. The game files
a few others under human, so the Transcendent One, Trias, the incarnations, Ignus, the Lady and some more are left out by their body, and
anyone with over 1000 hit points too.

Most thugs are neutral until a dialogue turns them on you. Anyone with a fighting class therefore gets their items when the party first comes
within 80 feet. Townsfolk (no class) get theirs if they become enemies. Someone who already carries an item of a kind gets no second one.

## What

One roll for each kind, at most one item of it. The table is `kItems` in `foe_items.h`. "How often they carry items" multiplies every chance;
a kind that would pass 100% shares the 100 out.

| | 1-2 | 3-5 | 6-8 | 9+ |
|---|---|---|---|---|
| **Healing (everyone)** | | | | |
| Clot Charm, heals 9 | 25% | 40% | 20% | |
| Blood Charm, heals 18 | | 15% | 40% | 35% |
| Heart Charm, heals 27 | | | 15% | 45% |
| **Protection (not mages or priests)** | | | | |
| Bone Charm, +2 armor class | | 10% | 15% | 10% |
| Cockroach Charm, +4 armor class | | | 5% | 15% |
| **Protection (mages only)** | | | | |
| Crunchity Candy, Armor | | 20% | 15% | 10% |
| **Strength and luck (not mages or priests)** | | | | |
| Knot Charm, Strength | | 10% | 15% | 10% |
| Lucky Candy, Luck | | | 5% | 10% |

Planescape has no potion of invisibility, so there is nothing to match that part of the original idea.

## When

- Below half its hit points: the biggest heal that isn't mostly wasted, else the one it has.
- Otherwise, with one of you within 30 feet and in sight: protection first, then strength or luck. One of a kind at a time.
- Real time: at most one item in 6 seconds, between its own attacks, steps and waits. Never into a spell, or while its script still has a
  variable to set. If it was attacking and its script gives no new order, it attacks again.
- Turn-based: the item is the turn's action.
- Charms and candies it had from the original game are used the same way.

## What is left over

Each item handed out is rolled for once. If the party may not have it, the game's own "undroppable" flag goes onto it, so it is lost with its
owner. 25% by default. Items from the original game are never touched.

Before anything is handed over the creature gets a mark (`PFSTOCK`, a local variable of its own). It means "had its roll", also when nothing
came of it. The items only follow once the mark reads back, so nobody can have items without the mark and roll again on a later visit. Mark and
items are part of the savegame. Turning the option off stops the handing out and the using, but takes nothing back.

## Reading what happened

`pst_forever.log`: `enemy items: Athug (18001A), level 2, class 2: gets CLOTCHRM`, then where it went and whether you can have it, then
`uses its CLOTCHRM`. The game's own message log says "Alley Thug uses: Clot Charm".

`PSTF_FoeItems([on[, chance[, recover]]])`, `PSTF_FoeStock(id)` and `PSTF_GroundItems()` are the probes, described in the module.
