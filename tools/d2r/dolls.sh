#!/bin/bash
# the paperdolls with each weapon (the fists' scene also makes the faces), then the game's picture files. dolls.sh [CLASS ..]
cd /d/d2r-classes; export B=/d/ie-autospriter/Blender-4.5/blender.exe
one() { f=work/$1/$2_hi.blend; { [ -f $f ] || $B -b --factory-startup --python-exit-code 1 --python tools/scene.py -- $1 $2 hi; } > work/$1/scene_$2hi.log 2>&1 && $B -b $f --python-exit-code 1 --python tools/portrait.py -- $1 $2 > work/$1/port_$2.log 2>&1 || echo FAILED $1 $2; }
export -f one; C=${*:-barbarian amazon assassin druid necromancer paladin sorceress warlock}
for c in $C; do for w in F A C D H; do [ -f work/$c/p/doll_P$w.png ] || echo $c $w; done; done | xargs -r -P 3 -L 1 bash -c 'one $0 $1'
python -I tools/rigs.py
for c in $C; do echo $c; done | xargs -P 4 -I{} sh -c '$B -b work/{}/F_hi.blend --python-exit-code 1 --python tools/closeup.py -- {} > work/{}/near.log 2>&1 || echo FAILED face {}'   # the faces
printf '%s\n' $C | xargs -P 4 -I{} python -I tools/faces.py {}
