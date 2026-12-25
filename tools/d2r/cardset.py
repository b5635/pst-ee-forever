# SPDX-License-Identifier: GPL-2.0-or-later
"""A piece of Diablo's world for Blender: cardset.py PRESET .. (act1/crypt/cryptcountess1, ui/charactercreate ..) takes every model the preset places, with its
textures, straight from the installed game: cards/raw (as extracted), cards/tex (PNG, 1024 at most), cards/set_<name>.npz (meshes, materials, places)."""
import json, os, re, sys, numpy as np
R = 'D:/d2r-classes/'; sys.path.insert(0, R+'tools'); import casc, texture; from anim import meshes; from PIL import Image
C = R+'cards/'; os.makedirs(C+'tex', exist_ok=True); N = casc.names(); LOW = {k.lower(): k for k in N}; TEX = {}
for k in N:
    if k.endswith('.texture') and '/hd/' in k and '.lowend' not in k: TEX.setdefault(os.path.basename(k)[:-8].lower(), []).append(k)
get = lambda x: x.get() if hasattr(x, 'n') and x.n else (None if hasattr(x, 'n') else x)
def fetch(k):
    o = C+'raw/'+k.replace(':', '/')
    if not os.path.exists(o): os.makedirs(os.path.dirname(o), exist_ok=True); open(o, 'wb').write(casc.read(N[k]))
    return o
def png(name, near):
    c = TEX.get(name)
    if not c: return None
    k = max(c, key=lambda q: len(os.path.commonprefix([q.replace('/texture/', '/model/'), near]))); o = f'{C}tex/{name}.png'
    if not os.path.exists(o):
        im = texture.load(fetch(k)); im = im.resize((min(im.width, 1024), min(im.height, 1024)), Image.BOX) if max(im.size) > 1024 else im
        if name.endswith('_nrm'): a = np.asarray(im).astype(float)/127.5-1; x, y = a[..., 3], -a[..., 1]; im = Image.fromarray(((np.dstack([x, y, np.sqrt(np.clip(1-x*x-y*y, 0, 1))])+1)*127.5).astype('uint8'))
        im.save(o)
    return name
def material(q, near):
    m = {}; e = get(q['ExtendedData']) or {}
    for z in q['Maps'] or []:
        w = get(z['Map']); f = os.path.basename(str((get(w['ExtendedData']) or {}).get('fileTextureName', '')).replace('\\', '/')).lower().rsplit('.', 1)[0]; k = {'AlbedoTexture': 'alb', 'ORMTexture': 'orm', 'NormalTexture': 'nrm', 'EmissiveTexture': 'emi'}.get(z['Usage'])
        try:
            if k and f and png(f, near): m[k] = f
        except Exception as x: print('  texture', f, repr(x)[:80])
    m['cut'] = .4 if e.get('PrimaryAlphaThresholdEnabled') or 'foliage' in near else 0; return m
def bake(preset):
    name = os.path.basename(preset); j = json.load(open(fetch(LOW[f'data:data/hd/env/preset/{preset}.json']), encoding='utf-8')); out, models, mats, places, bad = {}, {}, {}, [], set()
    for e in j['entities']:
        t = next((k for k in e['components'] if k['type'] == 'TransformDefinitionComponent'), None)
        for k in e['components']:
            if k['type'] != 'ModelDefinitionComponent' or not t: continue
            f = k['filename'].lower()
            if f in bad: continue
            if f not in models:
                key = next((LOW[x] for x in ('data:'+f.replace('.model', '_lod1.model'), 'data:'+f.replace('.model', '_lod0.model'), 'data:'+f) if x in LOW), None)
                try: ms = meshes(fetch(key))[0]; g = __import__('gr2').Gr2(fetch(key)); r = g.read(g.root_type, g.root)
                except Exception as x: bad.add(f); print('  model', f, repr(x)[:80]); continue
                by = {get(b['Material'])['Name']: get(b['Material']) for m in r['Meshes'] for b in m['MaterialBindings']}; models[f] = []
                for m in ms:
                    if m['uv'] is None: continue
                    i = len(out)//4; s = m['ext']['VertexScale'] if m['ptype'] == 17 else 1; out[f'{i}_pos'] = (m['pos']/32767*s if m['ptype'] == 17 else m['pos']).astype(np.float32); out[f'{i}_uv'] = m['uv'].astype(np.float32); out[f'{i}_tri'] = m['tri'].astype(np.int32); out[f'{i}_grp'] = np.array(m['groups'], np.int32); ns = []
                    for x in m['mats']:
                        q = material(by[x], key); n = q.get('alb') or f'{name}_{x}'; mats[n] = q; ns.append(n)
                    models[f].append((i, ns))
            p, q, s = t['position'], t['orientation'], t['scale']; places.append((f, [p['x'], p['y'], p['z']], [q['w'], q['x'], q['y'], q['z']], [s['x'], s['y'], s['z']]))
    lights = [(k['type'][:5], [t[c] for c in 'xyz'], {a: b for a, b in k.items() if isinstance(b, (int, float, dict))}) for e in j['entities'] for t in [next((k for k in e['components'] if k['type'] == 'TransformDefinitionComponent'), {}).get('position')] if t for k in e['components'] if 'LightDefinition' in k['type']]
    np.savez(f'{C}set_{name}.npz', models=json.dumps(models), mats=json.dumps(mats), places=json.dumps(places), lights=json.dumps(lights), **out); print(name, len(models), 'models', len(places), 'places', len(mats), 'materials', len(bad), 'bad', len(lights), 'lights')
if __name__ == "__main__":
    for p in sys.argv[1:]: bake(p)
