# SPDX-License-Identifier: GPL-2.0-or-later
"""faces.py CLASS [dolls]: work/CLASS/p renders (portrait.py: dolls, closeup.py: faces) -> paperdolls IVP<hero><look><weapon>.MOS, record sheet STP<hero>.. (one face), bar face WMP<code>.BAM, small AMP<code>.BAM."""
import struct, os, sys, re, inspect, numpy as np
from PIL import Image, ImageDraw, ImageFilter
sys.path.insert(0, 'D:/d2r-classes/tools'); from clips import CLASSES; sys.path.append('D:/pst-ee-forever/tools')
who = sys.argv[1]; H = CLASSES[who]; CODE = {'barbarian': 'BRB', 'amazon': 'AMZ', 'assassin': 'ASN', 'druid': 'DRU', 'necromancer': 'NEC', 'paladin': 'PAL', 'sorceress': 'SOR', 'warlock': 'WRL'}[who]; R = 'D:/d2r-classes/'; W0 = f'{R}work/{who}/p/'; OUT = os.environ.get('FACES_OUT', R+'bam/'); os.makedirs(OUT, exist_ok=True); rng = np.random.default_rng(7)
def noise(w, h, o=5, seed=0):
    r = np.random.default_rng(seed); a = np.zeros((h, w))
    for k in range(o): n = 3*2**k; a += np.asarray(Image.fromarray((r.random((n, n))*255).astype('uint8')).resize((w, h), 3), float)/255/2**k
    return (a-a.min())/np.ptp(a)
def ground(w, h, lo, hi, seed=1, vig=1.0):
    n = noise(w, h, 6, seed)[..., None]; y, x = np.mgrid[0:h, 0:w]; r = np.hypot((x-w/2)/(w/2), (y-h/2)/(h/2)); v = np.clip(1.15-vig*r**2.4, 0, 1)[..., None]
    return (np.array(lo)*(1-n)+np.array(hi)*n)*v
def over(bg, im, tone=lambda c: c):
    a = np.asarray(im.convert('RGBA'), float); m = a[..., 3:]/255; return bg*(1-m)+np.clip(tone(a[..., :3]), 0, 255)*m
def pst(c):   # Torment's faces: little colour, black shadows, hard lights
    c = c*{'necromancer': .8, 'amazon': .92}.get(who, 1)
    l = c@[.3, .59, .11]; c = l[..., None]+(c-l[..., None])*.68; x = np.clip(c/255*1.12, 0, 1); x = x**1.25; return (x*x*(3-2*x)*.55+x*.45)*255*[1, .97, .91]
def crisp(im, r=.8, k=110): a = im.getchannel('A'); im = im.convert('RGB').filter(ImageFilter.UnsharpMask(r, k, 0)).convert('RGBA'); im.putalpha(a); return im
FIRE = Image.open('D:/pst-ee-forever/graphics/hero_fire.png').convert('RGB')   # one for all heroes: tools/make_hero_fire.py there
LOOP = Image.open('D:/pst-ee-forever/graphics/hero_fire_loop.png').convert('RGB'); LOOP = [FIRE]+[LOOP.crop((i % 4*305, i//4*239, i % 4*305+305, i//4*239+239)) for i in range(1, 16)]   # it burns in the long idle, as Ignus's does
def fire(w, h, im, vig=0, FIRE=FIRE):   # the middle of it, a glow round the figure, dark towards an oval edge
    k = min(FIRE.width, round(FIRE.height*w/h)); a = np.asarray(FIRE.crop(((FIRE.width-k)//2, 0, (FIRE.width-k)//2+k, FIRE.height)).resize((w, h), Image.LANCZOS), float)
    g = np.asarray(im.getchannel('A').filter(ImageFilter.GaussianBlur(h*.022)), float)[..., None]/255; a = 255-(255-a)*(1-g*np.array([.85, .36, .05]))
    y, x = np.mgrid[0:h, 0:w]; e = np.hypot((x-w/2)/(w/2), (y-h/2)/(h/2)); return a*(1-vig*np.clip((e-.68)/.32, 0, 1)**1.3)[..., None]
PAGE = [9700+20*sorted(CLASSES).index(who)]; seen = {}   # MOS97xx.PVRZ and up, 20 numbers a hero; the game ends at 1072, our own pages at 9675
def mos(path, rgb, mask):
    """MOS V2: one picture on a DXT5 page, as the game's own big pictures are"""
    import io, zlib
    h, w = mask.shape; key = rgb.tobytes()
    if key not in seen:
        H, W = (next(k for k in (256, 512, 1024) if k >= n+8) for n in (h, w)); p = np.zeros((H, W, 4), 'uint8'); a = np.dstack([rgb.clip(0, 255), mask*255]).astype('uint8')
        p[:h+8, :w+8] = np.pad(a, ((4, 4), (4, 4), (0, 0)), 'edge'); buf = io.BytesIO(); Image.fromarray(p).save(buf, format='DDS', pixel_format='DXT5')
        pvr = struct.pack('<13I', 0x03525650, 0, 11, 0, 0, 0, H, W, 1, 1, 1, 1, 0)+buf.getvalue()[128:]
        open(f'{OUT}MOS{PAGE[0]:04d}.PVRZ', 'wb').write(struct.pack('<I', len(pvr))+zlib.compress(pvr, 9)); seen[key] = PAGE[0]; PAGE[0] += 1
    open(path, 'wb').write(struct.pack('<8s4I', b'MOS V2  ', w, h, 1, 24)+struct.pack('<7I', seen[key], 4, 4, w, h, 0, 0))
def ellipse(w, h):
    y, x = np.mgrid[0:h, 0:w]; return ((x-w/2+.5)/(w/2))**2+((y-h/2+.5)/(h/2))**2 <= 1
sheets = []; EE = 4.1   # EE's party dolls are the 1999 figure blown up about 4.1 times (tools/hires/portraits.py): soft, never sharpened
def soft(im): w, h = im.size; return im.resize((round(w/EE), round(h/EE)), Image.LANCZOS).resize((w, h), Image.BICUBIC)
for L in 'LCP':   # dolls: he fills the oval as the Nameless One does his, and stands where his fists' doll stands with any weapon
    b = Image.open(f'{W0}doll_{L}F.png').getbbox(); s = 690/(b[3]-b[1]); at = ((701-round((b[2]-b[0])*s))//2-round(b[0]*s), 118-round(b[1]*s))   # the same camera in every weapon's scene
    for w in 'FACDH':
        im = Image.open(f'{W0}doll_{L}{w}.png'); im = im.resize((round(im.width*s), round(im.height*s)), Image.LANCZOS); cv = Image.new('RGBA', (701, 956)); cv.paste(im, at); cv = soft(cv)
        pic = over(fire(701, 956, cv, 1), cv, pst); m = ellipse(701, 956); mos(f'{OUT}IVP{H}{L}{w}.MOS', pic, m)
        if w in 'AFH': sheets.append(np.where(m[..., None], pic, 60).astype('uint8')[::2, ::2])
if 'dolls' in sys.argv[2:]: sys.exit(print(who, 'paperdolls only, pages up to', PAGE[0]-1))   # faces.py CLASS dolls: leaves the faces alone
import ui_art; gear = ui_art.mos('STPANN')[..., 3] > 127   # Torment's own notched edge
near = lambda n, size, box=None: crisp(Image.open(f'{W0}near_{n}.png').crop(box).resize(size, Image.LANCZOS))
y, x = np.mgrid[0:150, 0:150]; r = np.hypot(x-74.5, y-74.5); im = near('rec', (150, 150)); pic = over(fire(150, 150, im, .6), im, pst)*np.clip((78-r)/9, 0, 1)[..., None]
for L in 'LCP':
    for w in 'FACDH': mos(f'{OUT}STP{H}{L}{w}.MOS', pic, gear)
FW, FH = 65, 51; faces, sick, hurt = ([near(k+i, (FW, FH)) for i in [f'{j:02d}' for j in range(16)]+['B']] for k in 'abc')
for f in (faces, sick, hurt):   # the shut lids are a dozen pixels in the shadow of the brow: twice the difference, or nobody sees the blink
    o, b = (np.asarray(k, float) for k in (f[0], f[16])); f[16] = Image.fromarray(np.dstack([(o+(b-o)*2.2)[..., :3], o[..., 3]]).clip(0, 255).astype('uint8'), 'RGBA')
def wall():   # Torment's stone wall: mottled grey, one black crack down the left edge, one with branches down the right
    S = 8; r = np.random.default_rng(6); d = Image.new('L', (FW*S, FH*S)); g = ImageDraw.Draw(d)
    for pts, w in (([(8, -1), (6, 9), (8, 19), (4, 29), (5, 40), (1, 52)], 2.6), ([(62, -1), (57, 6), (49, 10), (50, 19), (48, 30), (50, 41), (48, 52)], 1.7), ([(48, 27), (41, 30), (36, 34)], 1.1), ([(50, 38), (57, 43), (64, 44)], 1.3), ([(35, -1), (34, 5), (37, 9)], 1.8)):
        q = [np.array(a)+(np.array(b)-a)*k/5+r.normal(0, .55, 2) for a, b in zip(pts, pts[1:]) for k in range(5)]; g.line([tuple(x*S) for x in q], fill=255, width=int(w*S*.8), joint='curve')
    c = np.asarray(d.filter(ImageFilter.GaussianBlur(3)).resize((FW, FH), Image.BOX), float)[..., None]/255
    return paint(cloud(.5, .55, 21, 5)[0], (72, 68, 60), (112, 107, 97), (150, 146, 134))*(1-.93*c)
def rock(c):   # as dead(): soft, grainy, hard light and black shadows
    l = 255*(np.clip(c@[.3, .59, .11], 0, 255)/255); l = np.clip((l-22)*1.12, 0, 235); r = np.random.default_rng(len(who)); return (l*(1+r.normal(0, .08, l.shape)))[..., None]*np.array([1, .97, .88])*(1+r.normal(0, .04, l.shape+(3,)))
def dead():   # the user's sheet (graphics/hero_death.png, 3 by 3) brought down to Torment's dead faces: soft, grainy, few colours, grey-green bone
    i = ['barbarian', 'amazon', 'assassin', 'druid', 'necromancer', 'paladin', 'sorceress', 'warlock'].index(who); x, y = (84, 561, 1035)[i % 3], (13, 352, 692)[i//3]
    im = Image.open('D:/pst-ee-forever/graphics/hero_death.png').convert('RGB').crop((x, y, x+413, y+324)).filter(ImageFilter.GaussianBlur(2)).resize((FW, FH), Image.BOX); c = np.asarray(im, float); r = np.random.default_rng(i)
    l = (c@[.3, .59, .11])[..., None]; s = np.clip((c.max(-1)-c.min(-1))/np.maximum(c.max(-1), 20)*4-1.05, 0, 1)[..., None]; b = np.clip((c[..., 2]-c[..., 0])/18, 0, 1)*(np.hypot(np.mgrid[0:FH, 0:FW][1]-24, 0) < 8)*(who == 'barbarian'); s = np.maximum(s, b[..., None])   # s: hair, gold, paint keep their colour, bone goes grey-green
    c = (l+(c-l)*(.5+.7*s))*(np.array([.92, 1.03, .96])*(1-s)+s); c = 255*(np.clip(c, 0, 255)/255)**.82*.92
    y, x = np.mgrid[0:FH, 0:FW]; f = np.clip(1.6-np.hypot((x-28)/13, (y-24)/17), 0, 1)[..., None]   # the face is smooth, hair and wall are grainy
    return c*(1+r.normal(0, .11, (FH, FW, 1))*(1-.75*f)+r.normal(0, .03, (FH, FW, 3))*(1-.6*f))
frames = []
def cloud(sx, sy, seed, o=4):   # noise with cells sx by sy of the picture's height, at 6 times the size
    r = np.random.default_rng(seed); y, x = np.mgrid[0:FH*6, 0:FW*6]/(FH*6.); a = 0
    for k in range(o):
        g = r.random((64, 64)); u, v = x/sx*2**k+.5, y/sy*2**k+.5; i, j = u.astype(int), v.astype(int); f, q = u-i, v-j; f = f*f*(3-2*f); q = q*q*(3-2*q); G = lambda a, b: g[b % 64, a % 64]
        a = a+((G(i, j)*(1-f)+G(i+1, j)*f)*(1-q)+(G(i, j+1)*(1-f)+G(i+1, j+1)*f)*q)/2**k
    return np.clip((a/(2-2**(1.-o))-.5)*1.9+.5, 0, 1), x-.64, y-.5
def paint(t, *c): p = np.stack([np.interp(t, np.linspace(0, 1, len(c)), [k[i] for k in c]) for i in range(3)], -1); return p.reshape(FH, 6, FW, 6, 3).mean((1, 3))
# Torment's own grounds for these states, the same behind every companion: green smoke standing up, red clouds lying, blue rain aslant, dark clouds
SICK = paint(cloud(.16, .62, 3)[0], (18, 32, 6), (48, 66, 18), (92, 108, 48)); HURT = paint(cloud(.75, .17, 5)[0], (58, 0, 0), (128, 6, 2), (192, 26, 8)); SLEEP = paint(cloud(.6, .2, 8)[0], (12, 12, 15), (30, 30, 35), (54, 54, 60))
def rain():
    r = np.random.default_rng(4); S = 6; im = Image.new('RGB', (FW*S, FH*S), (34, 92, 142)); g = ImageDraw.Draw(im)
    for _ in range(150):
        x, y = r.random(2)*[FW*S*1.2, FH*S*1.2]-20; l = r.uniform(25, 85); g.line((x, y, x+l*.72, y-l*.6), fill=[(24, 74, 124), (64, 124, 166), (104, 156, 186), (22, 84, 130)][r.integers(4)], width=int(r.integers(8, 17)))
    return np.asarray(im.resize((FW, FH), Image.BOX), float)
for bg, tone, fs in ((None, pst, faces), (SICK, lambda c: pst(c)*np.array([.74, 1.02, .8]), sick), (HURT, pst, hurt)):
    frames += [over(fire(FW, FH, f, FIRE=LOOP[i % 16]) if bg is None else bg, f, tone) for i, f in enumerate(fs)]
frames += [over(rain(), near('d', (FW, FH)), lambda c: pst(c)*np.array([.76, .96, 1.08]))]   # held
r = np.random.default_rng(3); frames += [over(wall()*(1+r.normal(0, .07, (FH, FW, 1)))*(1+r.normal(0, .03, (FH, FW, 3))), near('e', (FW, FH)).filter(ImageFilter.GaussianBlur(.45)), rock)]   # stone
frames += [over(SLEEP, near('f', (FW, FH)), pst), dead()]
cyc = []
for s in range(3): cyc += [[17*s, 17*s+16, 17*s], list(range(17*s, 17*s+16))]   # the idle is a blink, the other one looks round
cyc += [[51], [52], [53], [54]]
def bam(path, fr, cycles, mask=None):
    al = np.concatenate([f.reshape(-1, 3) for f in fr+(fr[-1:]*8 if len(fr) > 50 else [])]);   # the dead face shares no colours with the rest: more say in the palette
    # entry 0 is the key green, entry 1 the engine's shadow (drawn as see-through black, also in a portrait: black and grey blocks on the
    # brightest skin): 254 colours from entry 2 on, entry 1 black and never used
    n = int(len(al)**.5); q = Image.fromarray(al[rng.permutation(len(al))[:n*n]].reshape(n, n, 3).clip(0, 255).astype('uint8')).quantize(254, Image.Quantize.MEDIANCUT, kmeans=2); p = q.getpalette()[:762]
    p += p[:3]*((762-len(p))//3); pal = b'\0\xff\0\0'+b'\0\0\0\0'+b''.join(struct.pack('4B', p[i+2], p[i+1], p[i], 0) for i in range(0, 762, 3)); ref = Image.new('P', (1, 1)); ref.putpalette(p+p[:3]*2); h, w = fr[0].shape[:2]; o0 = 24+12*len(fr)+4*len(cycles); L = sum(map(len, cycles)); o1 = o0+1024; o2 = o1+2*L; fe = b''; body = b''
    for f in fr:
        ix = np.asarray(Image.fromarray(f.clip(0, 255).astype('uint8')).quantize(palette=ref, dither=0)).astype(int); ix = np.where(ix >= 254, 0, ix)+2; ix = ix if mask is None else np.where(mask, ix, 0); fe += struct.pack('<HHhhI', w, h, 1, 1, o2+len(body) | 0x80000000); body += ix.astype('uint8').tobytes()
    ce = b''; s = 0
    for c in cycles: ce += struct.pack('<HH', len(c), s); s += len(c)
    open(path, 'wb').write(struct.pack('<4s4sHBBIII', b'BAM ', b'V1  ', len(fr), len(cycles), 0, 24, o0, o1)+fe+ce+pal+struct.pack(f'<{L}H', *[x for c in cycles for x in c])+body)
bam(f'{OUT}WMP{CODE}.BAM', frames, cyc); yy, xx = np.mgrid[0:43, 0:43]; rr = np.hypot(xx-21, yy-21)
small = [over(fire(43, 43, im), im, pst)*np.clip((21.5-rr)/2+.3, 0, 1)[..., None] for i in (0, 4, 8, 12) for im in [near(f'a{i:02d}', (43, 43), (30, 0, 438, 408))]]; bam(f'{OUT}AMP{CODE}.BAM', small, [[0, 1, 2, 3]], rr <= 21)
W = Image.new('RGB', (1450, 700), (90, 60, 90)); x = 0
for s in sheets[:0]+sheets[1:9:3]+sheets[3:5]: pass
for i in (0, 4, 8): W.paste(Image.fromarray(sheets[i]).resize((263, 358)), (x, 0)); x += 270
W.paste(Image.fromarray(np.where(gear[..., None], pic, 60).astype('uint8')).resize((300, 300)), (830, 0))
for i, f in enumerate(small): W.paste(Image.fromarray(f.clip(0, 255).astype('uint8')).resize((86, 86)), (1140+(i%2)*90, (i//2)*90))
for i, k in enumerate((0, 16, 4, 12, 17, 33, 34, 50, 51, 52, 53, 54)): W.paste(Image.fromarray(frames[k].clip(0, 255).astype('uint8')).resize((FW*3, FH*3), 0), ((i%7)*200, 370+(i//7)*160))
assert PAGE[0] <= 9720+20*sorted(CLASSES).index(who), PAGE; W.save(f'{R}work/{who}/faces.png'); print(who, 'pages up to', PAGE[0]-1)
