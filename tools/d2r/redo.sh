#!/bin/bash
# some moves again, after a change in clips.py or bake.py that touches only those: scene, render, pack in the colours the look already has. Bake first.
# redo.sh N CLASS:MOVE,MOVE .. (N = Blenders at once; moves by file code), e.g. redo.sh 4 amazon:STD,SF1,SF2. Carries on where it stopped: work/redo/<CLASS>_<weapon>.done
cd /d/d2r-classes; N=$1; shift; mkdir -p work/redo; export B='D:\ie-autospriter\Blender-4.5\blender.exe'
one() { t=work/redo/$1_$2; r=work/r/$1/$2/L; [ -f $t.done ] && exit 0
  run() { powershell -NoProfile -Command "\$p=Start-Process -PassThru -WindowStyle Hidden '$B' -ArgumentList $1 -RedirectStandardOutput '$2.log' -RedirectStandardError '$2.err'; \$null=\$p.Handle; \$p.PriorityClass='BelowNormal'; \$p.WaitForExit()"; }
  run "'-b','--factory-startup','--python-exit-code','1','--python','tools/scene.py','--','$1','$2','lo'" ${t}_scene; grep -q ^SAVED ${t}_scene.log || { echo FAILED scene $1 $2; exit 0; }
  for m in ${3//,/ }; do rm -rf $r/pic/00-$m $r/shadow/00-$m; done   # a move that got shorter would keep its last pictures
  run "'-b','work/$1/$2_lo.blend','--python-exit-code','1','--python','tools/sprite.py','--','L','D:/d2r-classes/$r','$3'" $t
  if grep -q '^DONE' $t.log; then rm -f $t*.log $t*.err; touch $t.done work/r/$1/$2L.done; echo "drawn $1 $2 $3 $(date +%T)"; else echo FAILED $1 $2; fi; }; export -f one
for w in F A C D H; do for x in $*; do echo ${x%%:*} $w ${x#*:}; done; done | xargs -P $N -L 1 bash -c 'one $0 $1 $2'
for x in $*; do n=$(ls work/redo/${x%%:*}_?.done 2>/dev/null | wc -l); [ $n = 5 ] && python -I tools/pack.py ${x%%:*} L FACDH ${x#*:} || echo "NOT PACKED ${x%%:*}: $n of 5 weapons drawn"; done
