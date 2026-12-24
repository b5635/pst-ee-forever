#!/bin/bash
# every rendered look -> game files, two at a time (about 1 GB each); [LOOKS='L C P'] pack_all.sh [CLASS ..]
cd /d/d2r-classes; for c in ${*:-barbarian amazon assassin druid necromancer paladin sorceress warlock}; do for l in ${LOOKS:-L}; do echo $c $l; done; done | xargs -P 2 -L 1 python -I tools/pack.py
for h in B A S D N P C W; do for l in ${LOOKS:-L}; do for w in F A C D H; do n=$(ls bam/D???$h$l${w}B.BAM 2>/dev/null | wc -l); [ $n = 17 ] || echo MISSING $h$l$w $n of 17; done; done; done; du -sh bam
