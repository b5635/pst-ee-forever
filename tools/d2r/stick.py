# SPDX-License-Identifier: GPL-2.0-or-later
import sys; sys.path.insert(0,'D:/d2r-classes/tools'); import numpy as np
from anim import Rig,Clips; from PIL import Image,ImageDraw
P='D:/d2r-classes/raw/data/data/hd/character/player/'; rows=[]
def load(c): R=Rig(f'{P}{c}/skeleton/{c}.skeleton'); return R,Clips(f'{P}{c}/animation/combined.animations',R)
R,k=load('barbarian'); rows=[('barbarian',R,k,n) for n in sorted(k.a) if any(n.endswith(x) for x in ('_cast','skill1','skill3','skill4','finditem','blast_start','blast_loop','inferno_start','inferno_loop','_taunt')) and n[:3] in ('hth','1hs')]
for c in 'amazon assassin druid necromancer paladin sorceress warlock'.split():
    R,k=load(c); rows+=[(c,R,k,n) for n in ('1hs_skill1','hth_skill1') if n in k.a][:1]
S=120; W=Image.new('RGB',(S*9+150,S*len(rows)),(250,250,250)); d=ImageDraw.Draw(W); a=.6
for j,(c,R,k,n) in enumerate(rows):
    par=getattr(R,'parent',None); L=k.length(n); d.text((4,j*S+40),f'{c}\n{n}\n{L:.2f}s',fill=0)
    for i,t in enumerate(np.linspace(0,L*.99,9)):
        T=k.pose(n,t); q=[(m[3,0]*np.cos(a)-m[3,2]*np.sin(a),m[3,1]) for m in T]
        for b,pp in enumerate(par):
            if pp is None or pp<0 or abs(np.array(q[b])-q[pp]).max()>2.5: continue
            f=lambda v:(150+S*i+S/2+v[0]*12,j*S+S-14-v[1]*12); d.line([f(q[b]),f(q[pp])],fill=(30,30,160))
    d.line([(150,j*S+S-14),(150+9*S,j*S+S-14)],fill=(200,120,120))
W.save('work/stick.png'); print(len(rows))
