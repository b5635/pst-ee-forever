# SPDX-License-Identifier: GPL-2.0-or-later
# moves.py OUT HERO_LOOK WEAPON : every 2nd frame of every move, direction 1, the Nameless One above the hero
import sys; sys.path[:0]=['D:/pst-ee-forever/tools/sprite_depth']; sys.path.append('D:/pst-ee-forever/tools')
import sprite_depth as sd, numpy as np; from PIL import Image
out,x,w=sys.argv[1:4]; M='WLK RUN STC S2C AT2 HIT DFB GUP SP1 SP2 SF1 SF2 CF1 TK1'.split(); S=90; W=np.full((S*14,S*16+20,3),(95,85,80),'uint8')
for j,mv in enumerate(M):
    for q,b in enumerate((sd.decode_bam(sd.read_res(f'D{mv}NO{w}B','BAM')),sd.decode_bam(open(f'D:/d2r-classes/bam/D{mv}{x}{w}B.BAM','rb').read()))):
        for i,k in enumerate(b.cycle_frames(2 if mv in ('WLK','RUN') else 1)[::2]):
            f=b.frames[k]; ys,xs=np.where(f.idx>0); x0=q*(S*8+20)+S*i; Y=ys-f.cy+S-14; X=xs-f.cx+S//2; ok=(Y>=0)&(Y<S)&(X>=0)&(X<S); p=np.asarray(b.palette)[:,:3].copy(); p[1]=(60,54,50); W[Y[ok]+S*j,X[ok]+x0]=p[f.idx[ys[ok],xs[ok]]]
Image.fromarray(W).save(out)
