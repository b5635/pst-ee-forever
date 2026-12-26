# SPDX-License-Identifier: GPL-2.0-or-later
"""One class for Blender: bake.py CLASS -> work/CLASS/{mesh_hi,mesh_lo,clips}.npz and png/CLASS/*.png"""
import os, sys, re, json, glob, numpy as np
R = 'D:/d2r-classes/'; sys.path.insert(0, R+'tools'); import texture; from PIL import Image; from gr2 import Gr2
from anim import Rig, Clips, meshes, local; from clips import *
c = sys.argv[1]; P = f'{R}raw/data/data/hd/character/player/{c}/'; O = f'{R}work/{c}/'; G = f'{R}png/{c}/'; os.makedirs(O, exist_ok=True); os.makedirs(G, exist_ok=True)
files = {os.path.basename(f).lower()[:-8]: f for f in glob.glob(P+'textures/*.texture')}
ALIAS = {'natalya_body': 'assassins_body', 'natalya_hair': 'assassin_hair'}
get = lambda x: x.get() if hasattr(x, 'n') and x.n else (None if hasattr(x, 'n') else x)
def png(name, normal):
    out = f'{G}{name}.png'
    if not os.path.exists(out):
        im = texture.load(files[name])
        if normal: a = np.asarray(im).astype(float)/127.5-1; x, y = a[..., 3], -a[..., 1]; im = Image.fromarray(((np.dstack([x, y, np.sqrt(np.clip(1-x*x-y*y, 0, 1))])+1)*127.5).astype('uint8'))
        im.save(out)
    return name
def material(q):
    m = {}; e = get(q['ExtendedData']) or {}
    for z in q['Maps'] or []:
        w = get(z['Map']); f = os.path.basename(str((get(w['ExtendedData']) or {}).get('fileTextureName', ''))).lower().rsplit('.', 1)[0]
        for a, b in ALIAS.items(): f = f.replace(a, b)
        k = {'AlbedoTexture': 'alb', 'ORMTexture': 'orm', 'NormalTexture': 'nrm', 'HRTTexture': 'hair'}.get(z['Usage'])
        if k == 'hair': m['hair'] = 1
        elif k and f in files: m[k] = png(f, k == 'nrm')
        elif k: print('  no texture', q['Name'], f)
    m['cut'] = .35 if 'hair' in m else (.5 if e.get('PrimaryAlphaThresholdEnabled') else 0); return m
rig = Rig(f'{P}skeleton/{c}.skeleton'); mats = {}
HELM = re.compile('half_?helm|full_?helm', re.I)
W = 'D:/d2r-barbarian/weapons/data/data/hd/items/weapon/'
for tag, lod in (('hi', 0), ('lo', 2)):
    out, meta = {}, []
    def add(coll, path, bone=None, tex=None):
        g = Gr2(path); r = g.read(g.root_type, g.root); by = {get(b['Material'])['Name']: get(b['Material']) for m in r['Meshes'] for b in m['MaterialBindings']}
        for m in meshes(path)[0]:
            if HELM.search(m['name']): continue
            for x in m['mats']:
                if not tex and x not in mats: mats[x] = material(by[x])
            s = m['ext']['VertexScale'] if m['ptype'] == 17 else 1; k = f'm{len(meta)}'; out[k+'_pos'] = (m['pos']/32767*s if m['ptype'] == 17 else m['pos']).astype(np.float32)
            out[k+'_uv'] = m['uv'].astype(np.float32); out[k+'_tri'] = m['tri'].astype(np.int32); out[k+'_w'] = m['w'].astype(np.float32) if m['w'] is not None else np.zeros((0, 4)); out[k+'_bi'] = m['bi'] if m['bi'] is not None else np.zeros((0, 4), np.uint8)
            meta.append(dict(key=k, coll=coll, name=m['name'], mats=m['mats'], groups=m['groups'], bones=m['bones'], bone=bone, tex=tex))
    add('body', f'{P}head_lod{lod}.model')
    for look in ('lit', 'med', 'hvy'):
        for part in ('torso', 'larm', 'rarm', 'legs', 'special1', 'special2'): add(look, f'{P}{part}_{look}_lod{lod}.model')
    for coll, p in (('axe', 'axe/axe'), ('club', 'club/club'), ('hammer', 'hammer/war_hammer'), ('dagger', 'knife/dagger')): n = p.split('/')[1]; add('w_'+coll, f'{W}{p}/{n}_lod0.model', 'R_weapon_attach', f'weapon_{n}')
    np.savez(f'{O}mesh_{tag}.npz', meta=json.dumps(meta), mats=json.dumps(mats), **out); print(c, tag, len(meta), 'meshes', sum(len(out[m['key']+'_pos']) for m in meta), 'points')
k = Clips(f'{P}animation/combined.animations', rig); clips = {'names': json.dumps(rig.names)}; ix = rig.idx
HEAD = 'head' if 'head' in ix else 'head_bind_jnt'; FEET = [next(x for x in (f'{a}_Foot', f'{a}_leg_03_bind_jnt', f'ankle_{a}_JNT') if x in ix) for a in 'RL']
def pick(s, t, t2): return next(x for x in s.format(t=t, t2=t2).split('|') if x in k.a and (not k2 or t == 'hth' or x in k2.a))
# The Warlock's weapons float beside his open hand (his magic); in PST that looks broken. The Necromancer has the same skeleton (minus the coat):
# with a weapon he takes the Necromancer's clips, walking and running only the arm that holds it. What the Necromancer lacks keeps the Warlock's own rest.
GRIP = {ix['R_weapon_attach']}; HAND = rig.parent[ix['R_weapon_attach']]
for i in range(len(rig.names)):
    if rig.parent[i] == HAND or rig.parent[i] in GRIP: GRIP.add(i)
k2 = None
if c == 'warlock':
    P2 = P.replace('warlock', 'necromancer'); k2 = Clips(f'{P2}animation/combined.animations', Rig(f'{P2}skeleton/necromancer.skeleton')); arm = set()
    for i, b in enumerate(rig.names):
        j = i
        while j >= 0 and rig.names[j] != 'R_Clavicle': j = rig.parent[j]
        if j >= 0: arm.add(b)
def loc(n, t):
    tr, o = k.tracks(n), []; other = {}
    if k2 and n[:4] in ('1hs_', '1ht_'):
        other = k2.tracks(n); own = tr
        if 'walk' in n or n.endswith('_run'): other = {b: x for b, x in other.items() if b in arm}
        else: tr = k.tracks('hth_townneutral')
    for b, (p, q, s) in zip(rig.names, rig.rest):
        z = other.get(b) or tr.get(b)
        if z: tt = t if b in other or not other or 'walk' in n or n.endswith('_run') else 0; p, q, s = z[0].at(tt, (0, 0, 0)), z[1].at(tt, (0, 0, 0, 1)), z[2].at(tt, np.eye(3).ravel())
        o.append((np.array(p, float), np.array(q, float), np.array(s, float).ravel()))
    return o
def blend(A, B, f):
    o = []
    for (p, q, s), (p2, q2, s2) in zip(A, B): q, q2 = q/np.linalg.norm(q), q2/np.linalg.norm(q2); q2 = -q2 if q @ q2 < 0 else q2; o.append((p*(1-f)+p2*f, q*(1-f)+q2*f, s*(1-f)+s2*f))
    return o
world = lambda n, t: rig.world([local(*x) for x in loc(n, t)]); memo = {}
def track(n):   # hand, feet and head over the clip, 60 steps
    if n not in memo: ts = np.linspace(0, (k2 if k2 and n[:2] == '1h' else k).length(n)*.999, 60); memo[n] = ts, np.array([[world(n, t)[ix[b]][3, :3] for b in ('R_weapon_attach', 'L_weapon_attach', *FEET, HEAD)] for t in ts])
    return memo[n]
info = []
length = lambda n: (k2 if k2 and n[:2] == '1h' else k).length(n)
def breath(n, u, d=1):   # u 0..1 -> pose. Starts on the clip's first pose, so the moves around it join
    if n not in seen:
        L = length(n); X = np.array([world(n, L*i/24)[[ix[b] for b in (HEAD, 'R_weapon_attach', 'L_weapon_attach')]][:, 3, :3].ravel() for i in range(24)]); F = (abs(np.fft.rfft(X, axis=0))**2)[1:].sum(1); a, b = F[:2]/F.sum()
        seen[n] = L > 1.2 and b > .3 and b > .6*a; info.append(f'{n} {"two breaths, folded" if seen[n] else "one breath"}')
    L = length(n)/(2 if seen[n] else 1); x = loc(n, L*u)
    if seen[n]: x = blend(x, loc(n, L+L*u), u)   # from the first half over to the second, whose end is the clip's start; the other way round it jumps
    return blend(loc(n, 0), x, d)
seen = {}
def times(kind, r, n, w):
    N = pick(r[1], *w); L = (k2 if k2 and N[:2] == '1h' else k).length(N)
    if kind == 'loop': return N, [L*i/n for i in range(n)]
    if kind == 'once': return N, [L*.999*i/(n-1) for i in range(n)]
    if kind == 'walk':
        ts, p = track(N); d = p[:, 2]-p[:, 3]; d = d[:, 2]; z = np.nonzero((d[:-1] < 0) & (d[1:] >= 0))[0]; info.append(f'{N} {len(z) or 1} cycle(s) {L:.2f}s'); s = ts[d.argmax()]; return N, [(s+L*i/n) % L for i in range(n)]
    ts, p = track(N)
    if kind == 'hit':
        cand = p[:, [0]] if w[0] != 'hth' else p[:, [2, 3]] if 'kick' in N else p[:, :2]; v = np.linalg.norm(np.diff(cand, axis=0), axis=2).max(1); v[:6] = 0; v[-10:] = 0
        a = int(v.argmax()); fwd = cand[..., 2].max(1); e = min(a+10, 59); hit = ts[a+int(fwd[a:e].argmax())]; hit = min(max(hit, L*.2), L*.75); info.append(f'{N} hit {hit/L:.2f}')
        return N, list(np.interp(np.arange(n), [0, HIT, n-1], [0, hit, L*.999]))
    h = p[:, 4]; still = np.linalg.norm(h-h[-1], axis=1) < .25; e = ts[max(int(np.nonzero(~still)[0][-1])+1, 5)] if (~still).any() else L*.999; e = min(e+.1, L*.999); info.append(f'{N} lies at {e:.2f} of {L:.2f}s')
    t = [e*i/(n-1) for i in range(n)]; return N, t if kind == 'fall' else t[::-1]
for w, (_, t, t2) in WEAPONS.items():
    for key, code, n, r in MOVES:
        r = OWN.get((c, key, t), OWN.get((c, key), r))
        if r[0] == 'mix': A, B = (loc(pick(x, t, t2), 0) for x in r[1:]); fr = [blend(A, B, f*f*(3-2*f)) for f in ((i+.5)/n for i in range(n))]
        elif r[0] == 'back':
            g, b = (pick(x, t, t2) for x in r[1:]); L = k.length(g)*.999; e = loc(g, L); h = n-5; fr = [loc(g, L*i/(h-1)) for i in range(h)] + [blend(e, loc(b, 0), f*f*(3-2*f)) for f in ((i+1)/5 for i in range(5))]
        elif r[0] == 'breath': N = pick(r[1], t, t2); fr = [breath(N, i/n, DAMP.get((c, key), 1)) for i in range(n)]
        elif r[0] == 'fidget':
            g = pick(r[1], t, t2); L = length(g); n = min(max(round(L*20/3), r[2]), r[3]); b = loc(pick('{t}_townneutral', t, t2), 0); info.append(f'{g} {n} pictures')
            fr = [blend(b, loc(g, L*i/n), (lambda q: q*q*(3-2*q))(min(1, i/4, (n-i)/4))) for i in range(n)]
        elif r[0] == 'gesture':
            b, g, t0, t1, top = r[1:]; b, g = pick(b, t, t2), pick(g, t, t2); L = (k2 if k2 and g[:2] == '1h' else k).length(g); Lb = (k2 if k2 and b[:2] == '1h' else k).length(b); u = [i/(n-1) for i in range(n)]
            fr = [blend(loc(b, Lb*.5*x), loc(g, L*(t0+(t1-t0)*x)), top*(lambda q: q*q*(3-2*q))(min(1, x/.38, (1-x)/.38))) for x in u]
        else: N, T = times(r[0], r, n, (t, t2)); fr = [loc(N, x) for x in T]
        if key == 'RUN' and t != 'hth':   # the fingers and the weapon keep the armed grip
            g = loc(pick('{t}_run', t, t2), 0); fr = [[g[i] if i in GRIP else x for i, x in enumerate(m)] for m in fr]
        o = []
        for m in fr: X = rig.world([local(*x) for x in m]); o.append(np.concatenate([rig.inv @ X, X[ix['R_weapon_attach']][None]]))
        clips[f'c_{w}_{key}'] = np.array(o, np.float32)
np.savez(O+'clips.npz', **clips); print(c, 'height', round(world(pick('hth_townneutral', '', ''), 0)[ix[HEAD]][3, 1], 2), '; '.join(dict.fromkeys(info)))
