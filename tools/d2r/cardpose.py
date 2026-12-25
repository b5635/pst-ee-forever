# SPDX-License-Identifier: GPL-2.0-or-later
"""The turn cards' heroes, posed: one moment of one of Diablo's own clips each, and what they hold. cardpose.py [CLASS ..] [--try CLASS CLIP:TIME ..] [--floor]
-> cards/pose_<class>.npz (bones, and the weapons' meshes with their places). Everything a hero looks like on his card is in HERO."""
import json, os, sys, numpy as np
R = 'D:/d2r-classes/'; sys.path.insert(0, R+'tools'); import casc, cardset; from anim import Rig, Clips, local
C = R+'cards/'; P = R+'raw/data/data/hd/character/player/'
RH, LH, SH = 'R_weapon_attach', 'L_weapon_attach', 'shield_attach'
HERO = {   # clip, second, what is in which hand
    'amazon': ('hth_fe_neutral_selected', 1, [('weapon/spear/maiden_spear', RH)]),
    'assassin': ('ht2_neutral', .4, [('weapon/h2h/claws', RH), ('weapon/h2h/claws', LH)]),
    'barbarian': ('1ss_townneutral', .5, [('weapon/axe/war_axe', RH), ('weapon/axe/war_axe', LH)]),
    'druid': ('1hs_attack2', .2, [('weapon/club/spiked_club', RH)]),
    'necromancer': ('1hs_townneutral', .5, [('weapon/wand/bone_wand', RH), ('armor/voodoo_head/demon_head', SH)]),
    'paladin': ('1hs_townneutral', .5, [('weapon/scepter/war_scepter', RH), ('armor/shield/crown_shield', SH)]),
    'sorceress': ('stf_townneutral', .5, [('weapon/staff/_monsters/fe_sorceress_staff', RH)]),
    'warlock': ('hth_cast', .2, []),
}
def pose(c, clip, t):
    rig = Rig(f'{P}{c}/skeleton/{c}.skeleton'); k = Clips(f'{P}{c}/animation/combined.animations', rig); tr = k.tracks(clip); m = []
    for b, (p, q, s) in zip(rig.names, rig.rest):
        z = tr.get(b)
        if z: p, q, s = z[0].at(t, (0, 0, 0)), z[1].at(t, (0, 0, 0, 1)), z[2].at(t, np.eye(3).ravel())
        m.append(local(np.array(p, float), np.array(q, float), np.array(s, float).ravel()))
    X = rig.world(m); return rig, X, rig.inv @ X
def bake(c, clip, t, held, name=None):
    rig, X, D = pose(c, clip, t); out = {'names': json.dumps(rig.names), 'pose': D}; w = []; mats = {}
    for path, bone in held:
        n = path.split('/')[-1]; keys = [k for k in cardset.N if k.endswith(f'hd/items/{path}/{n}_lod0.model')]; key = keys[0]; f = cardset.fetch(key)
        import gr2; g = gr2.Gr2(f); r = g.read(g.root_type, g.root); by = {cardset.get(b['Material'])['Name']: cardset.get(b['Material']) for m in r['Meshes'] for b in m['MaterialBindings']}
        for m in cardset.meshes(f)[0]:
            i = len(w); s = m['ext']['VertexScale'] if m['ptype'] == 17 else 1; out[f'{i}_pos'] = m['pos']/32767*s if m['ptype'] == 17 else m['pos']; out[f'{i}_uv'] = m['uv']; out[f'{i}_tri'] = m['tri']; out[f'{i}_grp'] = np.array(m['groups'], np.int32); ns = []
            for x in m['mats']: q = cardset.material(by[x], key); a = q.get('alb') or f'{n}_{x}'; mats[a] = q; ns.append(a)
            w.append((n, bone, ns)); out[f'{i}_at'] = X[rig.idx[bone]]
    np.savez(f'{C}pose_{name or c}.npz', held=json.dumps(w), mats=json.dumps(mats), **out); print(name or c, clip, t, [(x[0], x[1], x[2]) for x in w])
if __name__ == '__main__':
    a = sys.argv[1:]
    if '--try' in a:
        c = a[1]
        for i, s in enumerate(a[2:]): clip, t = s.split(':'); bake(c, clip, float(t), HERO[c][2], f'{c}_{i}')
    elif '--floor' not in a:
        for c in a or HERO: bake(c, *HERO[c])
    if '--floor' in a:   # the floor of the hall
        for n in ('act1_catacomb_stonefloor01_alb', 'act1_catacomb_stonefloor01_nrm', 'act1_catacomb_stonefloor01_orm'): print('floor', cardset.png(n, 'terrain/act1'))
