# SPDX-License-Identifier: GPL-2.0-or-later
import sys; sys.path.insert(0,'D:/d2r-classes/tools'); import numpy as np
from anim import Rig,Clips
P='D:/d2r-classes/raw/data/data/hd/character/player/'
for c in sys.argv[1:]:
    R=Rig(f'{P}{c}/skeleton/{c}.skeleton'); k=Clips(f'{P}{c}/animation/combined.animations',R); H=R.idx['head'] if 'head' in R.idx else R.idx['head_bind_jnt']; feet=[R.idx[x] for x in ('R_Foot','L_Foot') if x in R.idx]
    print(c, 'kinds:', sorted({n.split('_',1)[1] for n in k.a if '_' in n and not any(x in n for x in ('fidget','neutral','front','_fe_'))}))
    for n in sorted(k.a):
        if n.startswith(('hth','1hs')) and any(x in n for x in ('cast','skill','cry','shout','special','howl','block','throw','taunt')):
            L=k.length(n); T=[k.pose(n,t) for t in np.linspace(0,L*.99,14)]; f=[min(t[i][3,1] for i in feet) for t in T] if feet else [0]
            print(f'  {n} {L:.2f}s lowest foot rises {max(f)-f[0]:.2f}')
