# SPDX-License-Identifier: GPL-2.0-or-later
"""Granny curves sampled, bones posed: Rig(skeleton file), Clips(animations file).pose(name, seconds) -> world matrices (row vectors)."""
import os, sys, numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gr2 import Gr2
_q = 1.4142135
_S = [_q, _q/2, _q/4, _q/4, _q/4, _q/8, _q/8, _q/8]; _S += [-x for x in _S]
_O = [-_q/2, -_q/4, -.53033006, -_q/8, _q/8, -_q/8, -_q/16, 0]; _O += [-x for x in _O]
class Curve:
    def __init__(self, ref, dim):
        self.k = None; r = ref.get() if ref and ref.n else None
        if r is None: self.c = None; return
        h = next(iter(r)); t = h.split('_')[1]; self.deg = r[h]['Degree']; u = np.uint8 if '8u' in t else np.uint16
        arr = lambda key, dt: np.frombuffer(r[key].raw(), dt).astype(np.float64)
        trunc = lambda: float(np.array([r['OneOverKnotScaleTrunc'] << 16], np.uint32).view(np.float32)[0])
        if t == 'DaIdentity': self.c = None
        elif 'Constant32f' in t: c = r['Controls']; self.c = (np.array(c, float) if isinstance(c, list) else arr('Controls', np.float32))[None]
        elif t == 'DaKeyframes32f': raise NotImplementedError(t)
        elif t == 'DaK32fC32f': self.k = arr('Knots', np.float32); self.c = arr('Controls', np.float32).reshape(len(self.k), -1)
        elif t.startswith('D4nK'):
            raw = np.frombuffer(r['KnotsControls'].raw(), u).astype(int); n = len(raw)//4; self.k = raw[:n]/r['OneOverKnotScale']
            m = 0x7F if u is np.uint8 else 0x7FFF; top = m+1; e = r['ScaleOffsetTableEntries']
            sc = [_S[e >> 4*i & 15]/m for i in range(4)]; of = [_O[e >> 4*i & 15] for i in range(4)]
            self.c = np.zeros((n, 4))
            for i in range(n):
                a, b, c = raw[n+3*i:n+3*i+3]; w = (2 if b & top else 0) | (1 if c & top else 0); v = [0]*4; ss = 0
                for j, x in enumerate((a, b, c)): z = (w+1+j) & 3; v[z] = (x & m)*sc[z]+of[z]; ss += v[z]**2
                v[w] = max(0, 1-ss)**.5 * (-1 if a & top else 1); self.c[i] = v
        else:
            raw = np.frombuffer(r['KnotsControls'].raw(), u).astype(float) if 'KnotsControls' in r else None
            if t == 'D3I1K32fC32f': raise NotImplementedError(t)
            if t.startswith('Da'):
                so = arr('ControlScaleOffsets', np.float32); d = len(so)//2; sc, of = so[:d], so[d:]
            else:
                one = lambda v: np.atleast_1d(np.array(v, float))
                sc, of = one(r.get('ControlScales', r.get('ControlScale'))), one(r.get('ControlOffsets', r.get('ControlOffset'))); d = 1 if 'I1' in t else 3
            n = len(raw)//(d+1); self.k = raw[:n]/trunc(); self.c = raw[n:].reshape(n, d)*sc+of
            if t.startswith('D9'): v = self.c*np.ones(3); self.c = np.zeros((n, 9)); self.c[:, [0, 4, 8]] = v
        if self.c is not None and dim == 4:
            self.c = self.c.copy()
            for i in range(1, len(self.c)):
                if self.c[i] @ self.c[i-1] < 0: self.c[i] *= -1
    def at(self, t, default):
        if self.c is None: return np.array(default, float)
        if self.k is None or len(self.k) == 1: return self.c[0]
        k, c, n = self.k, self.c, len(self.k); i = int(np.searchsorted(k, t, side='right'))
        if i == 0: return c[0]
        if i >= n: return c[-1]
        K = lambda j: k[min(max(j, 0), n-1)]; C = lambda j: c[min(max(j, 0), n-1)]; f = lambda a, b: 0 if b <= a else min(max((t-a)/(b-a), 0), 1)
        if self.deg == 0: return c[i-1]
        L = f(K(i-1), K(i))
        if self.deg == 1: return C(i-1)*(1-L)+C(i)*L
        a, b = f(K(i-2), K(i)), f(K(i-1), K(i+1))
        return (C(i-2)*(1-a)+C(i-1)*a)*(1-L)+(C(i-1)*(1-b)+C(i)*b)*L
def local(pos, q, s):
    x, y, z, w = np.array(q)/np.linalg.norm(q); m = np.eye(4)
    r = np.array([[1-2*(y*y+z*z), 2*(x*y-z*w), 2*(x*z+y*w)], [2*(x*y+z*w), 1-2*(x*x+z*z), 2*(y*z-x*w)], [2*(x*z-y*w), 2*(y*z+x*w), 1-2*(x*x+y*y)]])
    m[:3, :3] = np.array(s).reshape(3, 3) @ r.T; m[3, :3] = pos; return m
class Rig:
    def __init__(self, path):
        g = Gr2(path); b = list(g.read(g.root_type, g.root)['Skeletons'].get()['Bones'])
        self.names = [x['Name'] for x in b]; self.parent = [x['ParentIndex'] for x in b]; self.idx = {n: i for i, n in enumerate(self.names)}
        self.rest = [(x['Transform']['pos'], x['Transform']['rot'], x['Transform']['scale']) for x in b]
        self.inv = np.array([x['InverseWorldTransform'] for x in b]).reshape(-1, 4, 4)
    def world(self, loc):
        w = np.zeros((len(loc), 4, 4))
        for i, m in enumerate(loc): w[i] = m if self.parent[i] < 0 else m @ w[self.parent[i]]
        return w
class Clips:
    def __init__(self, path, rig):
        self.rig = rig; self.g = Gr2(path); self.a = {x['Name'].split('/')[-1]: x for x in self.g.read(self.g.root_type, self.g.root)['Animations']}; self.cache = {}
    def tracks(self, name):
        if name not in self.cache:
            tg = max((t for t in self.a[name]['TrackGroups'] if t), key=lambda t: sum(x['Name'] in self.rig.idx for x in t['TransformTracks']))
            self.cache[name] = {x['Name']: [Curve(x[c]['CurveData'], d) for c, d in (('PositionCurve', 3), ('OrientationCurve', 4), ('ScaleShearCurve', 9))] for x in tg['TransformTracks']}
        return self.cache[name]
    def length(self, name): return self.a[name]['Duration']
    def pose(self, name, t):
        tr, loc = self.tracks(name), []
        for n, (p, q, s) in zip(self.rig.names, self.rig.rest):
            if n in tr: a, b, c = tr[n]; p, q, s = a.at(t, (0, 0, 0)), b.at(t, (0, 0, 0, 1)), c.at(t, np.eye(3).ravel())
            loc.append(local(p, q, s))
        return self.rig.world(loc)
def meshes(path):
    g = Gr2(path); out = []; r = g.read(g.root_type, g.root)
    for m in r['Meshes']:
        v = m['PrimaryVertexData'].get()['Vertices']; stride = g.size(v.t); raw = np.frombuffer(v.raw(), np.uint8).reshape(-1, stride); f = {x[0]: x for x in g.type(v.t)[:-1]}
        def col(name, dt, n): o = f[name][4]; return raw[:, o:o+n*np.dtype(dt).itemsize].copy().view(dt)
        P = f['Position']; pos = col('Position', np.float32, 3) if P[1] == 10 else col('Position', np.int16, 3).astype(float)
        topo = m['PrimaryTopology'].get(); ix = topo['Indices16'] if topo['Indices16'].n else topo['Indices']
        tri = np.frombuffer(ix.raw(), np.uint16 if ix is topo['Indices16'] else np.int32).reshape(-1, 3)
        out.append(dict(name=m['Name'], ptype=P[1], pos=pos, posw=col('Position', np.int16, 4) if P[1] == 17 else None, uv=col('TextureCoordinates0', np.float16, 2).astype(float) if 'TextureCoordinates0' in f else None,
            w=col('BoneWeights', np.uint8, 4)/255. if 'BoneWeights' in f else None, bi=col('BoneIndices', np.uint8, 4) if 'BoneIndices' in f else None, tri=tri,
            bones=[b['BoneName'] for b in m['BoneBindings']], obb=[(b['OBBMin'], b['OBBMax']) for b in m['BoneBindings']], mats=[b['Material'].get()['Name'] for b in m['MaterialBindings']],
            groups=[(x['MaterialIndex'], x['TriFirst'], x['TriCount']) for x in topo['Groups']], ext=m['ExtendedData'].get() if m['ExtendedData'] and m['ExtendedData'].n else None))
    return out, r
if __name__ == '__main__':
    rig = Rig('src/skeleton/barbarian.skeleton'); c = Clips('src/animation/combined.animations', rig)
    rw = rig.world([local(*x) for x in rig.rest]); print('rest * inverse = 1, worst', np.abs(rw @ rig.inv - np.eye(4)).max())
    for n in ('hth_neutral', 'hth_walk', 'hth_run', 'hth_death'):
        for t in (0, c.length(n)/2, c.length(n)*.999):
            w = c.pose(n, t); print(n, round(t, 2), *(f'{b}={np.round(w[rig.idx[b]][3, :3], 2)}' for b in ('cog', 'head', 'R_Foot', 'L_Foot', 'R_Wrist')))
    for p in ('torso_lit', 'head'):
        ms, r = meshes(f'src/{p}_lod0.model')
        for m in ms: print(m['name'], len(m['pos']), m['mats'], m['bones'][:5], m['ptype'], m['pos'].min(0), m['pos'].max(0), m['posw'][:2] if m['posw'] is not None else '', 'uv', m['uv'].min(0), m['uv'].max(0), m['w'].sum(1).min(), 'ext', str(m['ext'])[:300], 'obb', m['obb'][0])
        print(str(r['ExtendedData'].get())[:600] if r['ExtendedData'] and r['ExtendedData'].n else 'no ext')
