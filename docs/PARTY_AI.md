# How the party plays itself

With `[tbc] auto_party=1` (or `PSTF_TBC_AUTOPARTY=2`) the party fights its turn-based turns without you and tries to play them well.
`PSTF_TBC_AUTOPARTY=1` is the old behaviour, attack the nearest enemy, which the scenario tests rely on.

It changes no rules. It sees the fight, picks one of the things a player could do with the turn, and gives the same order a click would.
Nobody's hit points, dice or stats are touched.

## Where the code is

| File | What it does |
|---|---|
| `src/modules/tbc/party_ai.h` | The catalogue of spells and items, and the scoring. No engine calls, so it can be tested alone |
| `src/modules/tbc/party_ai.inl` | Reads the fight, checks the way to the target, gives the order, tries something else if it fails |
| `tests/unit/test_party_ai.cpp` | What it should choose in small made-up fights |

## How it decides

Every option is worth the hit points it is expected to save the party. That puts an attack, a bandage and a spell on the same scale.

- An attack is worth more the more dangerous the target is, and most of all if it can kill it this turn. That's why the party goes for the
  necromancer first and keeps hitting whoever is already hurt.
- Damage beyond what the target has left counts for nothing, so a big spell isn't thrown at a skeleton with 3 hit points.
- Trip costs the damage of one swing. It's worth the target's next turn, plus the easier hits (+4) for friends who are near enough.
- Block is worth the blows it is likely to stop.
- Healing counts little at half health and a lot when the next round could bring that person down.
- Armour spells count by how much less often the enemies would hit. Attack buffs count by how many rounds are left.
- A disabling spell is worth the turns it takes away, times the chance that the save fails.
- Killing Strahan drops every undead he raised, so he counts as dangerous as all of them together (`IsMaster` in `party_ai.h`).
- The fight is lost when the Nameless One falls, so healing him comes before healing a friend in the same state.
- It keeps track of the damage each enemy has really done, and trusts that over what the enemy's weapon says.
- A buff can't save more hit points than its bearer has left to lose.
- Enemies whose hits can paralyse, like a ghast, count as more dangerous than their damage says.
- Spells cost something, more for higher levels. The cost shrinks when the fight is dangerous, so strong spells are kept for those.
- A spell that hits everyone loses a lot for each friend in the blast.
- Raise Dead goes to a fallen friend while there is still a fight to win.

After that it looks at the way there. Attacks of opportunity on the way are taken off the value. If it can't reach an enemy this turn it usually
waits, because the one who walks up gives the other side the first blow. It does close in on archers and casters, and on anyone who stays put.

It never withdraws and never runs.

## What it knows

`Catalogue()` in `party_ai.h` lists each spell, ability and item it may use: the kind of effect, amount, area, duration and save. Items are used from
the five quick slots only. An item that casts a spell counts as that spell. Anything that isn't in the list is never used, such as Identify or
Friends, and also Fist of Iron, Antimagic Shell and Blood Bridge, which cost their user more than they give here.

To teach it something new, add a row there and a case in the test.

## Reading what it thought

`pst_forever\logs\combat.log` has a line for every turn, with what it chose and what that was worth:

```
AI     Morte thinks: 8.0 rounds to go, danger 1.19, takes 3.8 a round. trips Necromancer (down 27%) = 16.7
```

Danger is the damage it still expects against the party's hit points. Above 1 it's a fight they could lose. If an order gets stuck, the log says
"does not get through" and it picks something else.

## What it can't do

- It plans one turn at a time. It doesn't set up a combination for the next round.
- It doesn't rest, shop or fill quick slots. Do that before the fight.
- It doesn't move to a doorway or behind a friend.
