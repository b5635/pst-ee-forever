#!/bin/bash
# every class x weapon x look through the spriter, N at a time (first argument, 6); finished ones (.done) are skipped. render_all.sh N [CLASS ..]
cd /d/d2r-classes; N=${1:-6}; shift; mkdir -p work/r; export B='D:\ie-autospriter\Blender-4.5\blender.exe'
scene() { [ -f work/$1/$2_lo.blend ] || $(cygpath "$B") -b --factory-startup --python-exit-code 1 --python tools/scene.py -- $1 $2 lo > work/$1/scene_$2.log 2>&1 || echo FAILED scene $1 $2; }
one() { d=work/r/$1/$2$3; [ -f $d.done ] && exit 0; mkdir -p work/r/$1
  powershell -NoProfile -Command "\$p=Start-Process -PassThru -WindowStyle Hidden '$B' -ArgumentList '-b','work/$1/$2_lo.blend','--python-exit-code','1','--python','tools/sprite.py','--','$3','D:/d2r-classes/work/r/$1/$2/$3' -RedirectStandardOutput '$d.log' -RedirectStandardError '$d.err'; \$null=\$p.Handle; \$p.PriorityClass='BelowNormal'; \$p.WaitForExit(); exit \$p.ExitCode"
  if grep -q '^DONE' $d.log; then touch $d.done; rm -f $d.log $d.err; else echo FAILED $1 $2 $3; fi; }
export -f scene one; C=${*:-barbarian amazon assassin druid necromancer paladin sorceress warlock}
for c in $C; do for w in F A C D H; do echo $c $w; done; done | xargs -P $N -L 1 bash -c 'scene $0 $1'
for l in ${LOOKS:-L C P}; do for c in $C; do for w in F A C D H; do echo $c $w $l; done; done; done | xargs -P $N -L 1 bash -c 'one $0 $1 $2'
echo "sets done: $(ls work/r/*/*.done | wc -l) of 120"
