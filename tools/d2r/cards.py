# SPDX-License-Identifier: GPL-2.0-or-later
"""The turn cards' pictures: cards.py [CLASS ..] [--out DIR] puts card.py's two renders together, grades them like the game's own bestiary pictures of the companions,
and writes DIR/PFTC<xxx>.MOS (MOS V2, 316 x 492) with its page MOS98<nn>.PVRZ and the picture as DIR/cards/PFTC<xxx>.png. cards.py --sheet OUT.png = beside the eight companions'."""
import io, os, struct, sys, zlib, numpy as np
from PIL import Image, ImageDraw, ImageFilter
R = 'D:/d2r-classes/cards/r/'; REPO = 'D:/pst-ee-forever/'; W, H = 316, 492
CODE = {'amazon': 'AMA', 'assassin': 'ASS', 'barbarian': 'BAR', 'druid': 'DRU', 'necromancer': 'NEC', 'paladin': 'PAL', 'sorceress': 'SOR', 'warlock': 'WAR'}
PAGE = 9860   # MOS9860..9867: the game's own end at 2011, the heroes' other pictures at 9855
def lum(c): return (c@[.3, .59, .11])[..., None]
def curve(c, black, gain, gamma): return np.clip((c-black)/(1-black)*gain, 0, None)**gamma
def shoulder(c): return np.where(c < .7, c, .7+.3*np.tanh((c-.7)/.3))
def picture(who):
    h, b = (np.asarray(Image.open(f'{R}{who}_{k}.png').convert('RGBA'), float)/255 for k in ('hero', 'hall')); m = h[..., 3:]; fig = h[..., :3]; bg = b[..., :3]*b[..., 3:]
    l = lum(fig); fig = l+(fig-l)*.74; fig = shoulder(curve(fig, .025, 1.15, 1.15))*[.98, .99, .95]   # hard, a little drained, bone rather than pink
    l = lum(bg); bg = np.asarray(Image.fromarray((np.clip(l+(bg-l)*1.05, 0, 1)*255).astype('uint8')).filter(ImageFilter.GaussianBlur(1.1)), float)/255; bg = curve(bg, .015, .85, 1.15)
    k = np.asarray(Image.fromarray((m[..., 0]*255).astype('uint8')).filter(ImageFilter.GaussianBlur(16)), float)[..., None]/255; bg = bg*(1-.45*k)   # darker close round him, as if he stood in his own shadow
    c = bg*(1-m)+fig*m; im = Image.fromarray((np.clip(c, 0, 1)*255+.5).astype('uint8')).resize((W, H), Image.LANCZOS).filter(ImageFilter.UnsharpMask(.8, 70, 0))
    f = Image.new('L', (W*4, H*4)); ImageDraw.Draw(f).rounded_rectangle((14, 14, W*4-15, H*4-15), 130, fill=255); f = np.asarray(f.filter(ImageFilter.GaussianBlur(14)).resize((W, H), Image.BOX), float)[..., None]/255   # the game's soft black frame
    return Image.fromarray((np.asarray(im, float)*f+.5).astype('uint8'))
def write(im, name, page, out):
    """MOS V2 with one DXT5 page of its own, the kind of file the game's bestiary pictures are"""
    p = np.zeros((512, 512, 4), 'uint8'); a = np.dstack([np.asarray(im), np.full((H, W), 255, 'uint8')]); p[:H+8, :W+8] = np.pad(a, ((4, 4), (4, 4), (0, 0)), 'edge'); buf = io.BytesIO(); Image.fromarray(p).save(buf, format='DDS', pixel_format='DXT5')
    pvr = struct.pack('<13I', 0x03525650, 0, 11, 0, 0, 0, 512, 512, 1, 1, 1, 1, 0)+buf.getvalue()[128:]; open(f'{out}/MOS{page:04d}.PVRZ', 'wb').write(struct.pack('<I', len(pvr))+zlib.compress(pvr, 9))
    open(f'{out}/{name}.MOS', 'wb').write(struct.pack('<8s4I', b'MOS V2  ', W, H, 1, 24)+struct.pack('<7I', page, 4, 4, W, H, 0, 0))
def sheet(path, out):
    sys.path.append(REPO+'tools'); import ui_art
    own = [Image.fromarray(ui_art.mos(n)[..., :3]) for n in ('jrannkn', 'jrdkkkn', 'jrvhakn', 'jrnofkn', 'jrigykn', 'jrffgkn', 'jrmrtkn', 'jrndmkn')]; ours = [Image.open(f'{out}/cards/PFTC{CODE[w]}.png') for w in CODE]
    S = Image.new('RGB', (8*W+90, 2*H+30+330), (58, 54, 50))
    for r, row in enumerate((ours, own)):
        for i, a in enumerate(row):
            S.paste(a.resize((W, H), Image.LANCZOS), (10+i*(W+10), 10+r*(H+10)))
            for k, (w, h) in enumerate(((48, 75), (72, 112))): S.paste(a.resize((w, h), Image.BILINEAR), (20+i*(w+6)+(0, 480)[k], 2*H+40+r*(122)))
            S.paste(a.resize((48, 75), Image.LANCZOS).resize((144, 225), Image.NEAREST), (1140+i*150, 2*H+40)) if r == 0 else None
    S.save(path)
if __name__ == '__main__':
    a = sys.argv[1:]; out = a[a.index('--out')+1] if '--out' in a else REPO+'data/chargen/heroes'
    if '--sheet' in a: sheet(a[a.index('--sheet')+1], out)
    else:
        os.makedirs(out+'/cards', exist_ok=True)
        for w in [x for x in a if x in CODE] or CODE: im = picture(w); n = 'PFTC'+CODE[w]; im.save(f'{out}/cards/{n}.png'); write(im, n, PAGE+list(CODE).index(w), out); print(n, w)
