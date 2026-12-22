# Spell areas

`[spellarea]` shows the ground a spell will cover while you aim it. Outside goes dark, inside glows, and every creature the
spell will reach gets a ring. The idea and the look are from tapahob's
[BG2RadarOverlay](https://github.com/tapahob/BG2RadarOverlay) (MIT, notice in `third_party/bg2-radar-overlay/`).

## What the overlay does, and what differs here

BG2RadarOverlay is a separate program. It reads the game's memory, works out the spell under the cursor from its SPL and PRO
files, and paints a WPF window over the game. That works for Baldur's Gate, where a spell's area is written in its projectile file.

Torment writes almost none of it there. `CProjectile::DecodeProjectile` builds a class of its own for nearly every spell, with
the radius in the code. So we keep a table by projectile number (`kAreas` in `src/modules/spellarea/spell_area.h`), taken from the Linux
binary's named code and checked against what the running game searches. A projectile with a plain .PRO file (other mods' spells)
is read from that file.

We draw inside the game: the glow and the rings lie on the floor under the creatures, the dark goes over the finished world, and
the HUD stays clear of both.

## Plan

| Step | Where |
|---|---|
| Log every area search the engine makes for a spell | `engine/area_search.*`, env `PSTF_AREA_LOG=1` |
| Table of every spell, scroll and charm | `spell_area.h`, `python -I tools/spell_areas.py check` |
| Rules: range, cone, whom it takes | `spell_area.h`, `tests/unit/test_spell_area.cpp` |
| Read the aim, draw it | `spell_area_module.cpp`, `engine/soft_draw.cpp` |
| Switches in both options windows, with a clip | `[spellarea]`, `data/config_media/spell_area.mp4` |
| Cast every spell and compare | `tests/ingame/spell_areas.lua` |
| The odd shapes again, strictly (6 px): cone and Globe from eight sides, sizes by level, Ice Knife, Elysium's Fires | `tests/ingame/spell_areas_odd.lua` |
| Hotbar and real mouse | `tests/ingame/spell_area_aim.lua` |

## The engine's rules

- A creature is in range when `dx² + (4/3 · dy)² <= r²`: the ground is drawn 3/4 as high as it is wide, so a circle looks flat.
- Nearly every search also needs a clear line of sight from the centre. Prayer and Cone of Cold do not.
- Whom it takes is a filter on allegiance: friends of the caster, foes, everybody but friends, or everybody.
- A scroll or charm casts its spell through opcode 146 or 148, so the spell's own projectile counts.

## The spells with an area

Radius in area pixels, 16 to a foot across. "The aim" is the clicked point, or the feet of the clicked creature.

| Spell | Name | Projectile | Area | Centre | Takes |
|---|---|---|---|---|---|
| SPIN106 | Aura of Fear (creatures only) | 269 | circle, r 360 | the aim | all but friends, no undead |
| SPPR101 | Blessing | 256 | circle, r 600 | the aim | friends |
| SPPR103 | Curse | 257 | circle, r 600 | the aim | foes |
| SPPR105 | Halo of Lesser Revelation | 259 | circle, r 480 | the aim | foes |
| SPPR301 | Call Lightning | 261 | circle, r 120 | the aim | everyone |
| SPPR303 | Prayer | none | circle, r 720 | the caster | everyone |
| SPWI108 | Pacify | 222 | circle, r 2160 | the caster | all but friends |
| SPWI117 | Seeking Flames | 257 | circle, r 600 | the aim | foes |
| SPWI118 | Scripture of Steel | 256 | circle, r 600 | the aim | friends |
| SPWI207 | Ice Knife | 221 | circle, r 60 | the aim | everyone |
| SPWI212 | Swarm Curse | 218 | circle, r 36 per caster level, 13 levels at most | the aim | all but friends |
| SPWI213 | Horror | 235 | circle, r 360 | the aim | foes, no undead |
| SPWI215 | Knock | 236 | circle, r 180 | the aim | locks only |
| SPWI217 | Ignus' Terror | 278 | circle, r 360 | the aim | foes, no undead |
| SPWI305 | Elysium's Tears | 239 | circle, r 80 | the aim | foes |
| SPWI307 | Hold Undead | 237 | circle, r 2160 | the aim | everyone, undead only |
| SPWI308 | Tasha's Unbearable Derisive Laughter | 240 | circle, r 600 | the aim | all but friends: living men with INT over 4 |
| SPWI313 | Fiery Rain | 280 | circle, r 80 | the aim | foes |
| SPWI401 | Blacksphere | 301 | circle, r 480 (360 up to level 9) | the aim | all but friends |
| SPWI402 | Confusion | 264 | circle, r 720 | the aim | all but friends |
| SPWI405 | Force Missiles | 227 | circle, r 72 | the aim | everyone |
| SPWI410 | Elemental Strike | 281 | circle, r 72 | the aim | everyone |
| SPWI501 | Cloudkill | 230 | circle, r 400 | the aim | foes |
| SPWI502 | Cone of Cold | 243 | cone from the caster | the caster | foes |
| SPWI505 | Desert Hell | 244 | circle, r 400 | the aim | foes |
| SPWI506 | Fire and Ice | 245 | circle, r 360 | the aim | everyone, not the caster |
| SPWI601 | Antimagic Shell | none | circle, r 120 | the caster | everyone |
| SPWI602 | Globe of Invulnerability | 266 | circle, r 120 | the caster | everyone |
| SPWI603 | Howl of Pandemonium | 231 | circle, r 400 | the aim | all but friends |
| SPWI604 | Chain Lightning Storm | 246 | circle, r 400 | the aim | foes |
| SPWI701 | Acid Storm | 247 | circle, r 400 | the aim | foes |
| SPWI702 | Blade Storm | 232 | circle, r 400 | the aim | foes |
| SPWI705 | Stygian Ice Storm | 248 | circle, r 400 | the aim | foes |
| SPWI802 | Meteor Storm Bombardment | 249 | circle, r 400 | the aim | foes |
| SPWI804 | Ignus' Fury | 251 | circle, r 400 | the aim | foes |
| SPWI805 | Power Word, Blind | 252 | circle, r 180 | the aim | foes |
| SPWI901 | Celestial Host | 254 | circle, r 400 | the aim | foes |
| SPWI902 | Conflagration | 270 | circle, r 120 | the aim | everyone |
| SPWI905 | Elysium's Fires | 233 | 8 circles, r 240 | the aim | foes |
| SPWI914 | Rune of Torment | 300 | circle, r 400 | the caster | foes |

Every other spell takes one target or its caster and shows nothing (`kSingle`). Some of those hide the bystanders for their
cutscene with a search 1000 px wide (Deathbolt, Abyssal Fury, Conflagration); it hits nobody.

Some to know about:

- Antimagic Shell has no projectile of its own either. The shell dispels all magic on everyone within 120 px, its caster included, once a round
  (`CProjectilePSTSpriteAttachedObject::AIUpdate`, op 375 kind 8).
- Prayer has no projectile. An effect on the caster looks round itself every few ticks (`CPersistantEffectPrayer::AIUpdate`), helps friends and
  hurts foes. Prayer, Antimagic Shell and Globe of Invulnerability are cast without a target, so the picture shows during the cast.
- Conflagration burns its target, and whoever stands within 120 px of them, for as long as it lasts.
- Globe of Invulnerability and Pacify start up to 34 px in front of the caster, the way they face, and Cone of Cold's tip is 10 px further out.
  Elysium's Tears, Elysium's Fires and Fiery Rain burst 30 px above where they were sent.
- Tasha's laughter works on living males with an Intelligence over 4. The engine stops going through its list at the first creature too
  dim for the joke, so now and then someone with a ring is left out.

## Checking it

`spell_areas.lua` casts each spell for real, compares the engine's own search with the picture (centre, radius, who is in it), and
checks that spells with one target search nowhere (`pstfAreaRest = true` as a prefix line casts the ones left out of the main list). `python -I tools/spell_areas.py check` names any spell or item projectile the
table does not know, for example after installing another mod.

### Odd ones worth knowing

- Cone of Cold aimed closer than about 32 px has no cone at all in the engine and hits nobody, so nothing is shown.
- Ice Knife shatters over a 60 px circle where it hits, and that takes everyone, your side too. When the throw misses, the knife
  drops behind the target and lies there for 5 seconds, or until its caster's next turn in a turn-based fight (`[tbc] ice_knife`;
  3 seconds per caster level in the engine); it goes off for whoever steps within 47 px of it. The preview shows the hit.
- Swarm Curse stops on its last whole step of flight, up to about 28 px short of its target. The size is right at every level.
