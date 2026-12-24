# SPDX-License-Identifier: GPL-2.0-or-later
# beside.py OUT MOVE WEAPON DIR HERO_LOOK,..  : the frames of a move beside the Nameless One's, feet on one line
import sys; sys.path[:0]=['D:/pst-ee-forever/tools/sprite_depth']; sys.path.append('D:/pst-ee-forever/tools')
import sprite_depth as sd, numpy as np; from PIL import Image, ImageDraw
out,mv,w,d,who=sys.argv[1:6]; d=int(d); rows=[('TNO',sd.decode_bam(sd.read_res(f'D{mv}NO{w}B','BAM')))]+[(x,sd.decode_bam(open(f'D:/d2r-classes/bam/D{mv}{x}{w}B.BAM','rb').read())) for x in who.split(',')]
n=max(len(b.cycle_frames(d)) for _,b in rows); S=110; W=np.full((S*len(rows),S*n,3),(95,85,80),'uint8')
for j,(nm,b) in enumerate(rows):
    pal=np.asarray(b.palette)[:,:3] if hasattr(b,'palette') else np.asarray(b.pal)[:,:3]
    for i,k in enumerate(b.cycle_frames(d)):
        f=b.frames[k]; ys,xs=np.where(f.idx>1)
        y=ys-f.cy+S-25+S*j; x=xs-f.cx+S//2+S*i; ok=(y>=S*j)&(y<S*(j+1))&(x>=S*i)&(x<S*(i+1)); W[y[ok],x[ok]]=pal[f.idx[ys[ok],xs[ok]]]
    print(nm,len(b.cycle_frames(d)))
Image.fromarray(W).save(out)
