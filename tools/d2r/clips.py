# SPDX-License-Identifier: GPL-2.0-or-later
"""What is made, for every class: PST move -> D2R clip. Frame counts are the Nameless One's (DxxxNO?B.BAM), so with the engine's one frame per
step every move also takes as long as his. (key in the spriter, file code, frames, recipe). Names with | = the first one the class has.
loop = last frame leads back to the first; walk = loop, foot forward on frame 0; once; hit = once, the blow lands on frame `HIT`; mix = one pose to another; breath = a loop with one breath in it, as PST's (a clip with two is folded in half);
fidget = one of Diablo's own, about 3x as fast (as the breath is), from the stand and back: (clip, fewest, most pictures), so the count in the third column is not theirs, and pack.py and scene.py count what is there;
gesture = from the first clip's pose into a stretch of the second (from, to, how far) and back; fall / rise = the death clip up to where the body lies still, and back."""
MOVES = [('STD', 'STD', 12, ('breath', '{t}_townneutral')), ('WLK', 'WLK', 16, ('walk', '{t}_townwalk')), ('RUN', 'RUN', 12, ('walk', 'hth_run')),   # with a weapon too: only the fist that holds it comes from the armed run (bake.py)
   
    ('STC', 'STC', 12, ('breath', '{t}_neutral')), ('STDtoSTC', 'S2C', 12, ('mix', '{t}_townneutral', '{t}_neutral')), ('STCtoSTD', 'C2S', 12, ('mix', '{t}_neutral', '{t}_townneutral')),
    ('AT1', 'AT1', 16, ('hit', '{t}_attack1')), ('AT2', 'AT2', 16, ('hit', '{t2}')), ('HIT', 'HIT', 12, ('once', '{t}_gethit')),
    ('DFB1', 'DFB', 16, ('fall', 'hth_death')), ('GUP', 'GUP', 12, ('rise', 'hth_death')), ('SP1', 'SP1', 16, ('once', '{t}_cast')), ('SP2', 'SP2', 16, ('once', '{t}_skill1|1hs_skill1|{t}_cast')),
    ('STDF1', 'SF1', 16, ('fidget', '{t}_town_fidget_02|{t}_townfidget_01', 32, 48)), ('STDF2', 'SF2', 16, ('fidget', '{t}_town_fidget_03|{t}_townfidget_02', 24, 32)),
    ('STCF1', 'CF1', 16, ('gesture', '{t}_neutral', '{t}_attack1', .1, .24, .8)),
    ('TK1', 'TK1', 12, ('once', '{t}_town_fidget_03|{t}_townfidget_03'))]
HIT = 7
NINE = ('WLK', 'RUN')
WEAPONS = {'F': (None, 'hth', 'hth_attack2|hth_kick'), 'A': ('axe', '1hs', '1hs_attack2'), 'C': ('club', '1hs', '1hs_attack2'), 'H': ('hammer', '1hs', '1hs_attack2'), 'D': ('dagger', '1ht', '1ht_attack2')}
LOOKS = {'L': 'lit', 'C': 'med', 'P': 'hvy'}   # leather, chain, plate
CLASSES = {'barbarian': 'B', 'amazon': 'A', 'assassin': 'S', 'druid': 'D', 'necromancer': 'N', 'paladin': 'P', 'sorceress': 'C', 'warlock': 'W'}
# second cast where skill1 is no cast (a leap, a backflip, a jab): (class, move) -> recipe. back = the clip, then its last pose back to the second
OWN = {('amazon', 'SP2'): ('back', '1hs_blast_start|hth_blast_start', '{t}_neutral'), ('barbarian', 'SP2'): ('back', '1hs_arctic_blast_start', '{t}_neutral'), ('assassin', 'SP2'): ('once', '{t}_skill2|hth_skill2'),
    ('amazon', 'STDF1'): ('fidget', '{t}_town_fidget_01', 32, 48), ('amazon', 'STDF2'): ('fidget', '{t}_town_fidget_02', 24, 32),
    ('warlock', 'STDF2', 'hth'): ('fidget', 'hth_townfidget_03', 24, 32)}   # his own second one is an odd nod; with a weapon he has the Necromancer's, which is fine
DAMP = {('amazon', 'STD'): .65}   # she sways more than anybody in PST
