#!/bin/bash
# both casts of a class with a weapon, small: castsheet.sh CLASS:W .. -> work/cast.png
cd /d/d2r-classes; export B=/d/ie-autospriter/Blender-4.5/blender.exe
t(){ c=${1%:*}; w=${1#*:}; $B -b --factory-startup --python-exit-code 1 --python tools/scene.py -- $c $w lo > work/$c/scene_t.log 2>&1 && $B -b work/$c/${w}_lo.blend --python-exit-code 1 --python tools/sprite.py -- L D:/d2r-classes/work/gest/$c$w SP1,SP2 > work/$c/gest.log 2>&1 || echo FAILED $1; }; export -f t
[ -n "$NOSHOT" ] || printf '%s\n' $* | xargs -P 3 -I{} bash -c 't {}'
python -I - $* <<'P'
import sys; from PIL import Image
R=[(a.replace(':',''),m) for a in sys.argv[1:] for m in ('SP1','SP2')]; W=Image.new('RGB',(16*90,100*len(R)),(95,85,80))
for j,(c,m) in enumerate(R):
    for i in range(16): q=Image.open(f'work/gest/{c}/pic/00-{m}/south_west/B_PST_{m}_{i+1:05d}.png').convert('RGBA').crop((83,68,173,168)); W.paste(q,(90*i,100*j),q)
W.save('work/cast.png')
P
