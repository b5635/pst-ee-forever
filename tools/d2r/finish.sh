#!/bin/bash
# after render_all.sh: the sets started before their scene was last built get the moves that changed since (all of them with the dagger), then every look is packed
cd /d/d2r-classes; export B='D:\ie-autospriter\Blender-4.5\blender.exe'
while [ "$(ps -W | grep -c 'blender.exe')" != 0 ] || ! grep -q '^sets done' work/render.log; do sleep 20; done
grep FAILED work/render.log
for f in work/r/*/?[CP].done; do s=$(basename $f .done); [ -d $(dirname $f)/${s:0:1}/${s:1} ] || rm $f; done   # placeholders that kept render_all.sh from drawing chain and plate (light armour only for now)
redo() { d=work/r/$1/$2$3; m=RUN,SF1,SF2,CF1,SP2; [ $2 = D ] && m=
  powershell -NoProfile -Command "\$p=Start-Process -PassThru -WindowStyle Hidden '$B' -ArgumentList '-b','work/$1/$2_lo.blend','--python-exit-code','1','--python','tools/sprite.py','--','$3','D:/d2r-classes/work/r/$1/$2/$3'$([ -n "$m" ] && echo ",'$m'") -RedirectStandardOutput '$d.log' -RedirectStandardError '$d.err'; \$null=\$p.Handle; \$p.PriorityClass='BelowNormal'; \$p.WaitForExit()"
  if grep -q '^DONE' $d.log; then touch $d.redone; rm -f $d.log $d.err; else echo FAILED redo $1 $2 $3; fi; }; export -f redo
for f in $(ls work/r/*/*.done); do c=$(basename $(dirname $f)); s=$(basename $f .done); w=${s:0:1}; l=${s:1}
  [ -f work/r/$c/$s.redone ] || { [ $(stat -c %W work/r/$c/$w/$l) -lt $(( $(stat -c %Y work/$c/${w}_lo.blend) + 30 )) ] && echo $c $w $l; }; done > work/redo.txt
echo "to redo: $(wc -l < work/redo.txt)"; xargs -a work/redo.txt -P 8 -L 1 bash -c 'redo $0 $1 $2'
echo "pictures $(find work/r -name '*.png' | wc -l) of 104960 (light armour), sets $(ls work/r/*/*.done | wc -l)"
bash tools/pack_all.sh
