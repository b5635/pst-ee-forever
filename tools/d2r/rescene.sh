#!/bin/bash
# all scenes again (after bake.py or scene.py changed), 3 at a time
cd /d/d2r-classes; export B=/d/ie-autospriter/Blender-4.5/blender.exe
one() { $B -b --factory-startup --python-exit-code 1 --python tools/scene.py -- $1 $2 $3 > work/$1/scene_$2$3.log 2>&1 || echo FAILED scene $1 $2 $3; }
export -f one
for w in D H C A F; do for c in warlock sorceress paladin necromancer druid assassin amazon barbarian; do echo $c $w lo; done; done | xargs -P 3 -L 1 bash -c 'one $0 $1 $2'
for c in warlock sorceress paladin necromancer druid assassin amazon barbarian; do echo $c D hi; done | xargs -P 3 -L 1 bash -c 'one $0 $1 $2'
echo scenes built $(find work -maxdepth 2 -name '*_lo.blend' -newer tools/scene.py | wc -l) of 40
