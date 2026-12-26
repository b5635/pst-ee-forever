# SPDX-License-Identifier: GPL-2.0-or-later
"""Spriter PNGs -> PST BAMs: graded to PST's tones, hard edge, one 256-colour palette per look, entry 1 = floor shadow, 224..255 = the weapon part items recolour.
pack.py CLASS LOOK [WEAPONS [MOVES]] (with MOVES: in the palette the look's other files have) ; work/r/CLASS/<weapon letter>/<look letter>/{pic,shadow} -> bam/"""
import os, sys, glob, struct, numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image; from clips import *; from concurrent.futures import ThreadPoolExecutor
DIRS9 = ['south', 'south_south_west', 'south_west', 'west_south_west', 'west', 'west_north_west', 'north_west', 'north_north_west', 'north']; DIRS5 = DIRS9[::2]
AX, AY = 128, 158   # the floor point under him in the 256 px picture
KEY = np.array([[g, 255, 255] for g in range(75, 0, -12)][:6]+[[0, v, v] for v in np.linspace(250, 35, 26).round().astype(int)])   # as TNO's: bright to dark
def grade(c):   # the 8: PST has no deep blacks, its darkest twentieth lies at 27..56
    l = c@[.299, .587, .114]; g = np.clip(1.02*l-28*(1-l/255)**.5, 6, 255); g = 8+g*(1-8/255); c = l[..., None]+(c-l[..., None])*.86; return np.clip(c*(g/np.maximum(l, 1))[..., None], 0, 255)
def sharp(c, m):   # PST's renders are crisper than a filtered 3D picture
    p = np.pad(c*m[..., None], ((1, 1), (1, 1), (0, 0))); q = np.pad(m.astype(float), 1); s = sum(p[1+y:p.shape[0]-1+y, 1+x:p.shape[1]-1+x] for y, x in ((0, 1), (1, 0), (0, -1), (-1, 0))); n = sum(q[1+y:q.shape[0]-1+y, 1+x:q.shape[1]-1+x] for y, x in ((0, 1), (1, 0), (0, -1), (-1, 0)))
    b = np.where(n[..., None] > 0, s/np.maximum(n, 1)[..., None], c); return np.clip(c+(c-b)*.2, 0, 255)   # .45 left patterned clothes more speckled than any PST body
def load(pic):
    a = np.asarray(Image.open(pic).convert('RGBA')).astype(float); sh = np.asarray(Image.open(pic.replace('/pic/', '/shadow/')).convert('RGBA'))[..., 3] > 110
    m = a[..., 3] > 120; c = a[..., :3]; key = m & (np.minimum(c[..., 1], c[..., 2]) > 1.5*c[..., 0]+12) & (abs(c[..., 1]-c[..., 2]) < 40)
    ys, xs = np.where(m | sh); y0, y1, x0, x1 = ys.min(), ys.max()+1, xs.min(), xs.max()+1
    assert x0 > 0 and y0 > 0 and x1 < 256 and y1 < 256, f'{pic} is cut off by the picture edge'
    # small, and only the part with him in it: a look holds 6560 pictures (whole ones took 3 GB)
    return *(a[y0:y1, x0:x1].copy() for a in (m, sharp(grade(c), m).round().astype('uint8'), key, c[..., 1:].mean(-1).round().astype('uint8'), sh)), x0, y0
def bam(frames, cycles, pal):
    """frames: (index picture, centre x, centre y)"""
    data = b''; fr = b''; body = []; o0 = 24+12*len(frames)+4*len(cycles); lut = sum(map(len, cycles)); o1 = o0+1024; o2 = o1+2*lut; off = o2
    for ix, cx, cy in frames:
        raw = bytearray(); f = ix.ravel(); i = 0; n = len(f)
        while i < n:
            if f[i]: raw.append(int(f[i])); i += 1
            else:
                j = i
                while j < n and j-i < 256 and not f[j]: j += 1
                raw += bytes((0, j-i-1)); i = j
        fr += struct.pack('<HHhhI', ix.shape[1], ix.shape[0], cx, cy, off); body.append(bytes(raw)); off += len(raw)
    cy = b''; s = 0
    for c in cycles: cy += struct.pack('<HH', len(c), s); s += len(c)
    return struct.pack('<4s4sHBBIII', b'BAM ', b'V1  ', len(frames), len(cycles), 0, 24, o0, o1)+fr+cy+pal+struct.pack(f'<{lut}H', *[x for c in cycles for x in c])+b''.join(body)
def colours(got):   # the look's 222 colours
    rng = np.random.default_rng(1); px = np.concatenate([(lambda q: q[rng.random(len(q)) < .25])(c[m & ~k]) for m, c, k, *_ in got.values()]); px = px[rng.permutation(len(px))[:600000]]
    side = int(len(px)**.5); q = Image.fromarray(px[:side*side].reshape(side, side, 3).round().astype('uint8')).quantize(222, Image.Quantize.MEDIANCUT, kmeans=3); P = np.array(q.getpalette()[:666], float).reshape(-1, 3)
    return P[np.argsort(P@[.299, .587, .114])]
def main(who, look, weapons='FACDH', moves=None, out='D:/d2r-classes/bam'):
    src = f'D:/d2r-classes/work/r/{who}'; hero = CLASSES[who]; os.makedirs(out, exist_ok=True); jobs = []
    for w in weapons:
        for key, code, n, _ in MOVES:
            if moves and code not in moves: continue
            jobs.append((w, code, [[f'{src}/{w}/{look}/pic/00-{code}/{d}/B_PST_{key}_{i+1:05d}.png' for i in range(len(os.listdir(f'{src}/{w}/{look}/pic/00-{code}/{d}')))] for d in (DIRS9 if key in NINE else DIRS5)]))
    with ThreadPoolExecutor(8) as ex: got = dict(zip([p for j in jobs for d in j[2] for p in d], ex.map(load, [p for j in jobs for d in j[2] for p in d])))
    if moves: b = open(f'{out}/DWLK{hero}{look}FB.BAM', 'rb').read(); o = struct.unpack_from('<I', b, 16)[0]; P = np.frombuffer(b, np.uint8, 1024, o).reshape(256, 4)[2:224, 2::-1].astype(float)
    else: P = colours(got)
    pimg = Image.new('P', (1, 1)); pimg.putpalette([int(x) for x in np.vstack([P, np.repeat(P[:1], 34, 0)]).round().ravel()])
    full = np.zeros((256, 3)); full[0] = (0, 255, 0); full[2:224] = P; full[224:] = KEY; pal = b''.join(struct.pack('4B', int(b), int(g), int(r), 0) for r, g, b in full.round())
    for w, code, dirs in jobs:
        frames, cycles = [], []
        for d in dirs:
            cyc = []
            for p in d:
                m, c, k, lum, sh, x0, y0 = got[p]; i = np.asarray(Image.fromarray(c).quantize(palette=pimg, dither=0)).astype(int); ix = np.minimum(i, 221)+2
                ix[k] = 224+np.abs(lum[k].astype(float)[:, None]-KEY[:, 1:].mean(1)-KEY[:, 0]*.0).argmin(1); ix = np.where(m, ix, np.where(sh, 1, 0))
                cyc.append(len(frames)); frames.append((ix.astype('uint8'), int(AX-x0), int(AY-y0)))
            cycles.append(cyc)
        open(f'{out}/D{code}{hero}{look}{w}B.BAM', 'wb').write(bam(frames, cycles, pal))
    print(who, look, len(jobs), 'BAMs,', len(got), 'frames')
if __name__ == '__main__': main(sys.argv[1], sys.argv[2], *(sys.argv[3:4] or ['FACDH']), moves=sys.argv[4].split(',') if len(sys.argv) > 4 else None)
