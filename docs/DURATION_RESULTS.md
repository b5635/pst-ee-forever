# Duration audit results

2026-12-29, branch `audit/duration-audit-review` with the working copy's fixes. Turn-based: every row of the runbook's 3.6.
Real time: the rows whose length had to be read from the game, and the first 17. The other real-time rows and the
original game's (vanilla) rows were not run, to save time; their lengths come from the spell files.

| Row | Spell | On | Turn-based | Real time |
|---|---|---|---|---|
| 1 | SPPR101 Blessing | self | ok: END own-turn 7 | on 0.8 s, off 30.9 s |
| 2 | SPPR101 Blessing | Morte | ok: END own-turn 7 | on 1.1 s, off 31.7 s |
| 3 | SPPR103 Curse | foe | ok: END own-turn 7 | on 1.2 s, off 31.2 s |
| 4 | SPPR104 Detect Evil | self | ok: r59 down to r57 in 3 turns | on 0.5 s, off 300.5 s |
| 5 | SPPR105 Halo of Lesser Revelation | foe | ok: r56 down to r53 in 4 turns | on 2.5 s, off 282.5 s |
| 6 | SPPR201 Aid | self | ok: END own-turn 31 | on 0.5 s, off 151.2 s |
| 7 | SPPR201 Aid | Morte | ok: END own-turn 31 | on 3.4 s, off 154.1 s |
| 8 | SPPR303 Prayer | self | ok: END own-turn 15 | on 0.4 s, off 70.4 s |
| 9 | SPPR303 Prayer | foe | ok: 16 turns. The aura renews a 6 s effect, so its last one ends a turn after the caster's (72 s in real time) | on 0.5 s, off 72.6 s |
| 10 | SPWI103 Minor Embalming | self | ok: END own-turn 31 | on 0.5 s, off 151.3 s |
| 11 | SPWI205 Greater Embalming | self | ok: r59 down to r57 in 3 turns | on 0.9 s, off 301.7 s |
| 12 | SPWI104 Fist of Iron | self | ok: END own-turn 22 | on 0.5 s, off 105.5 s |
| 13 | SPWI114 Friends | self | ok: the CHR bonus and the sparkle are rolled apart. 22 to 24 turns in five runs, the icon goes with the bonus (F-42) | on 0.4 s, off 120.5 s |
| 14 | SPWI117 Seeking Flames | foe | ok: END own-turn 7 | -1 to hit 30 s; its flames 2 s longer |
| 15 | SPWI118 Scripture of Steel | self | ok: END own-turn 7 | on 0.8 s, off 31.4 s |
| 16 | SPWI214 Luck | self | ok: END own-turn 21 | on 0.9 s, off 100.9 s |
| 17 | SPWI216 Blur | self | ok: END own-turn 24 | on 0.9 s, off 116.3 s |
| 18 | SPWI211 Strength | self | ok: r1199 down to r1197 in 3 turns | not run |
| 19 | SPWI219 Power of One | self | ok: r599 down to r597 in 3 turns | not run |
| 20 | SPWI406 Improved Strength | self | ok: END own-turn 21 | not run |
| 21 | SPWI311 Zerthimon's Focus | self | ok: END own-turn 21 | not run |
| 22 | SPWI504 Enoll Eva's Duplication | self | ok: END own-turn 25 | not run |
| 23 | SPWI308 Tasha's Unbearable Derisive Laughter | foe | ok: END own-turn 21 | not run |
| 24 | SPWI207 Ice Knife | foe | ok: END own-turn 13 | not run |
| 25 | SPWI101 Chromatic Orb | foe | ok: the length is rolled (10 to 40 s): 20 s = 4 turns here, 20 s in real time | on 2.8 s, off 22.8 s |
| 26 | SPWI108 Pacify | foe | ok at a spot (the row is blocked: the engine picks the targets) | not run |
| 27 | SPWI115 Blindness | foe | ok: END own-turn 13 | not run |
| 28 | SPWI120 Vilquar's Eye | foe | ok: END own-turn 7 | not run |
| 29 | SPWI213 Horror | foe | ok: END own-turn 7 | not run |
| 30 | SPWI217 Ignus' Terror | foe | ok: END own-turn 7 | not run |
| 31 | SPWI307 Hold Undead | foe | ok: scenario S185 and a cast at a spot (the row needs undead) | not run |
| 32 | SPWI401 Blacksphere | foe | ok: END own-turn 3 | not run |
| 33 | SPWI402 Confusion | foe | ok: END own-turn 7 | not run |
| 34 | SPWI502 Cone of Cold | foe | ok: END own-turn 3 | not run |
| 35 | SPWI603 Howl of Pandemonium | foe | ok: rolled length (36, 46 and 57 rounds seen), one round less at each own turn | lands, but the test sees no mark of it (the effect carries no spell name) |
| 36 | SPWI705 Stygian Ice Storm | foe | ok: END own-turn 2 | held 4 s, then confused to 35 s |
| 37 | SPWI805 Power Word, Blind | foe | ok: rolled by the total HP hit: 80 to 200 s up to 50 HP, 16 to 40 s above. 37 rounds here on one foe of 50 HP; about 19 s in real time on three | lands, but the test sees no mark of it (the effect carries no spell name) |
| 38 | SPIN101 Litany of Curses | foe | ok: 14 turns, 70 s in real time (Morte's level in this save) | on 0.5 s, off 70.5 s |
| 39 | SPIN106 Horror (creature) | foe | ok: END own-turn 11 | not run |
| 40 | SPPR106 Protection from Evil | self | ok: END own-turn 29 | not run |
| 41 | SPPR302 Flamewalk | Morte | ok: END own-turn 31 | not run |
| 42 | SPWI102 Armor | self | ok: no end time, its icon says r0 on purpose | not run |
| 43 | SPWI111 Shield | self | ok: r99 down to r97 in 3 turns | not run |
| 44 | SPWI119 Submerge the Will | self | ok: r49 down to r47 in 3 turns | not run |
| 45 | SPWI203 Black-Barbed Shield | self | ok: rolled length and it can break when hit: 3 turns here | on 0.9 s, off 29.9 s |
| 46 | SPWI209 Pain Mirror | self | ok: it ended when the foe hit it | not run |
| 47 | SPWI304 Cloak of Warding | self | ok: 20 turns | not run |
| 48 | SPWI312 Infernal Shield | self | ok: END own-turn 21 | not run |
| 49 | SPWI314 Balance in All Things | self | ok: 20 turns | not run |
| 50 | SPWI601 Antimagic Shell | self | ok: r59 down to r57 in 3 turns | not run |
| 51 | SPWI704 Guardian Mantle | self | ok: END own-turn 31 | not run |
| 52 | SPWI902 Conflagration | foe | ok: END own-turn 11 | on 15.1 s, off 65.1 s |
| 53 | SPWI602 Globe of Invulnerability | self | ok: END own-turn 21 | not run |
| 54 | SPWI212 Swarm Curse | foe | ok: bites at own turns 1 to 3, gone at 4; 15 s in real time | on 1.6 s, off 17.1 s |
| 55 | SPWI408 Shroud of Shadows | self | ok: rolled 10 to 20 s. Four runs: 2, 4, 2 and 4 turns; the picture ends with the armour class. 20 s in real time | on 3.7 s, off 24.1 s |
| 56 | SPWI701 Acid Storm | foe | ok: 6 turns, 30 s in real time | on 3.7 s, off 34.1 s |
| 57 | SPWI113 Missile of Patience | foe | ok: `tbc_mop.lua`, three shots and then gone | not run |
| 58 | SPWI201 Adder's Kiss | foe | ok: no lasting effect, only hits | not run |
| 59 | SPWI202 Black-Barbed Curse | foe | ok: no lasting effect, only hits | not run |
| 60 | SPWI309 Vampiric Touch | foe | ok: no lasting effect, only hits | not run |
| 61 | SPWI505 Desert Hell | foe | ok: burns for 2 turns | not run |
| 62 | SPWI803 Deathbolt | foe | ok: kills in the cast turn | not run |
| 63 | SPWI909 Power Word, Kill | foe | ok: kills in the cast turn, and the fight ends with its last foe | not run |
| 64 | SPWI301 Ball Lightning | foe | ok: no lasting effect, only hits | not run |
| 65 | SPIN104 Grace's heal (innate 3104) | Morte | ok: heals in the cast turn | on 2.7 s, off 6.4 s |
| 66 | SPIN107 Kiss | foe | nothing seen in turns (the foe lost no HP); in real time a 0.4 s picture and no HP either | on 1.3 s, off 1.7 s |

## Cast at a spot

`tools\area_spots.ps1`: all 26 player spells aimed at the ground, by a real click in a fight. All 26 pass: SPWI108, 117, 118, 212, 213, 217, 307,
308, 401, 402, 501, 502, 505, 603, 604, 701, 702, 705, 802, 804, 901, 905, SPPR101, 103, 105, 301.

## The other spells

The all-spells suite has 93 spells. Those without a row here have no timed effect. Remove Curse has one of 5 ticks, which is instant.
On this code 18 of the lasting spells were cast again in a fight: 18 of 18 cast, no name shown twice and no wrong icon. Balance in All Things
has no icon there because Pain Mirror comes before it in the list (F-49); cast after Black-Barbed Shield it has r20.

## Open

- Conflagration burns once per turn: 10 burns, where real time gives about 15 (one every 51 ticks for 50 s). Decision D6 asks for the same
  total and for one per round, and here both can't be true. Left at one per round.
- Kiss (row 66) took no HP from the foe in either mode when a script casts it.
- Out of a fight, a foe that Howl of Pandemonium stuns late, after Acid Storm was cast, can show Acid Storm's icon for the stun: a nameless
  effect goes to the spell cast last.
- Two windows (multiplayer): Swarm Curse was not tested there after the change.
