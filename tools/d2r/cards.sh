#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# The turn order cards' pictures, start to end: cards.sh [CLASS ..] (all eight: about 2 minutes, one Blender at a time).
# Needs work/CLASS/F_hi.blend (scene.py) and Diablo II Resurrected installed, for the crypt. N=samples, OUT=folder.
set -e; cd /d/d2r-classes; mkdir -p cards/r; B=${BLENDER:-/d/ie-autospriter/Blender-4.5/blender.exe}; OUT=${OUT:-D:/pst-ee-forever/data/chargen/heroes}
H=${@:-amazon assassin barbarian druid necromancer paladin sorceress warlock}
for p in act1/catacomb/andy3 act1/crypt/cryptnsew act1/crypt/cryptcountess1 act1/graveyard/gravey act1/cathedrl/cathy3 act2/palace/harem2 act4/fort/fortress; do [ -f cards/set_${p##*/}.npz ] || python -I tools/cardset.py $p; done
python -I tools/cardpose.py $H; python -I tools/cardpose.py --floor
for h in $H; do $B -b work/$h/F_hi.blend --python-exit-code 1 --python tools/card.py -- $h ${N:-96} > cards/r/$h.log 2>&1 || { tail -5 cards/r/$h.log; exit 1; }; done
python -I tools/cards.py $H --out $OUT; python -I tools/cards.py --sheet D:/d2r-classes/cards/sheet.png --out $OUT
