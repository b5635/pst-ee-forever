# SPDX-License-Identifier: GPL-2.0-or-later
"""One hero for the turn cards: stands him in a crypt lit like the hall the game's companions have their pictures taken in (Annah, Dak'kon, Vhailor, the Nameless One: a hard white
light from the upper right, teal stone on the left, rust-coloured things low down, black on the right), built here from Diablo's own catacombs, crypt and graveyard.
blender -b work/CLASS/F_hi.blend --python tools/card.py -- CLASS [samples [POSE yaw=20 x=0 ..: a trial of cardpose.py's]]   -> cards/r/CLASS_{hero,hall}.png (632 x 984). Needs cardset.py and cardpose.py first."""
import bpy, sys, math, json, numpy as np
from mathutils import Matrix, Vector
sys.path.insert(0, 'D:/d2r-classes/tools'); import cardworld
C = 'D:/d2r-classes/cards/'; AX = np.array([[1, 0, 0, 0], [0, 0, -1, 0], [0, 1, 0, 0], [0, 0, 0, 1]], float)
def clear():
    for o in list(bpy.data.objects):
        if o.type in ('LIGHT', 'CAMERA'): bpy.data.objects.remove(o)
    bpy.context.scene.view_layers[0].material_override = None
    for k in ('lit', 'med', 'hvy'):
        for o in bpy.data.collections[k].objects: o.hide_render = k != 'lit'
def pose(name):
    """the hero of the open scene takes the pose; what he holds hangs on him"""
    Z = np.load(f'{C}pose_{name}.npz'); arm = bpy.data.objects['Hero']; arm.animation_data_clear(); arm.scale = (1, 1, 1); arm.location = (0, 0, 0); arm.rotation_euler = (0, 0, 0)
    D = AX @ Z['pose'].transpose(0, 2, 1) @ AX.T
    for n, m in zip(json.loads(str(Z['names'])), D):
        if n in arm.pose.bones: arm.pose.bones[n].matrix_basis = Matrix(m)
    for o in [o for o in bpy.data.objects if o.name.startswith('held_')]: bpy.data.objects.remove(o)
    mats = json.loads(str(Z['mats'])); out = []
    for i, (n, bone, ns) in enumerate(json.loads(str(Z['held']))):
        tri = Z[f'{i}_tri']; me = bpy.data.meshes.new('held_'+n); me.from_pydata(Z[f'{i}_pos'].tolist(), [], tri.tolist()); uv = Z[f'{i}_uv'].copy(); uv[:, 1] = 1-uv[:, 1]; me.uv_layers.new().data.foreach_set('uv', uv[tri.ravel()].ravel().astype(np.float32)); mi = np.zeros(len(tri), np.int32)
        for g, a, k in Z[f'{i}_grp']: mi[a:a+k] = g
        for x in ns: me.materials.append(cardworld.material(x, mats[x]))
        me.polygons.foreach_set('material_index', mi); me.polygons.foreach_set('use_smooth', np.ones(len(tri), bool)); me.update(); o = bpy.data.objects.new('held_'+n, me); bpy.context.scene.collection.objects.link(o); o.parent = arm; o.matrix_parent_inverse = Matrix(); o.matrix_local = Matrix(AX @ Z[f'{i}_at'].T); out.append(o)
    bpy.context.view_layer.update(); return arm, out

KIT = {}
def put(coll, name, at, turn=0, size=1, tilt=0):
    """one model of a preset, on its own"""
    if coll not in KIT:
        Z = np.load(f'{C}set_{coll}.npz'); KIT[coll] = Z, json.loads(str(Z['models'])), json.loads(str(Z['mats']))
    Z, models, mats = KIT[coll]; f = next(k for k in models if k.endswith('/'+name+'.model')); out = []
    for i, ns in models[f]:
        if not all(mats[x].get('alb') for x in ns): continue   # its bit of ground, which has no picture of its own
        v = Z[f'{i}_pos']; tri = Z[f'{i}_tri']; me = bpy.data.meshes.new(name); me.from_pydata(v.tolist(), [], tri.tolist()); uv = Z[f'{i}_uv'].copy(); uv[:, 1] = 1-uv[:, 1]; me.uv_layers.new().data.foreach_set('uv', uv[tri.ravel()].ravel().astype(np.float32)); mi = np.zeros(len(tri), np.int32)
        for g, a, n in Z[f'{i}_grp']: mi[a:a+n] = g
        for x in ns: me.materials.append(cardworld.material(x, mats[x]))
        me.polygons.foreach_set('material_index', mi); me.polygons.foreach_set('use_smooth', np.ones(len(tri), bool)); me.update(); o = bpy.data.objects.new(name, me); HALL.objects.link(o)
        o.matrix_world = Matrix.LocRotScale(Vector(at), Matrix.Rotation(math.radians(turn), 3, 'Z') @ Matrix.Rotation(math.radians(tilt), 3, 'X'), Vector((size,)*3)) @ cardworld.AX; out.append(o)
    return out
def lamp(kind, at, to, e, col, size=1, angle=60, blend=.6, coll=None):
    l = bpy.data.lights.new(kind, kind); l.energy = e; l.color = col; o = bpy.data.objects.new(kind, l); (coll or bpy.context.scene.collection).objects.link(o); o.location = at; o.rotation_euler = (Vector(to)-Vector(at)).to_track_quat('-Z', 'Y').to_euler()
    if kind == 'SPOT': l.spot_size = math.radians(angle); l.spot_blend = blend; l.shadow_soft_size = size
    elif kind == 'SUN': l.angle = math.radians(size)
    else: l.shadow_soft_size = size
    return o
def floor():
    me = bpy.data.meshes.new('floor'); s = 60; me.from_pydata([(-s, -s, 0), (s, -s, 0), (s, s, 0), (-s, s, 0)], [], [(0, 1, 2, 3)]); u = me.uv_layers.new(); k = 2*s/9
    for i, c in enumerate(((0, 0), (k, 0), (k, k), (0, k))): u.data[i].uv = c
    n = 'act1_catacomb_stonefloor01'; me.materials.append(cardworld.material('floor', dict(alb=n+'_alb', nrm=n+'_nrm', orm=n+'_orm', cut=0))); o = bpy.data.objects.new('floor', me); o.rotation_euler = (0, 0, .5); HALL.objects.link(o)
def hall(own):
    global HALL
    HALL = bpy.data.collections.new('hall'); bpy.context.scene.collection.children.link(HALL); floor()
    put('andy3', 'wall_casket03', (-2.3, 13.4, 0), -90, .74); put('andy3', 'wall_rubblesmall04', (6.4, 13.4, 0), -90, .74); put('cryptnsew', 'pillar_outer01', (2.5, 11.6, 0), 0, .78); put('andy3', 'corner_column01', (-6, 12, 0), 0, 1.3)
    put('gravey', 'fence01', (-2.4, 13, 0), 0, .54); put('gravey', 'pillar_broken02', (-.9, 8.9, 0), 8, .82); put('andy3', 'skull_pile_large01', (-1.7, 9.9, 4.2), 40, .3)
    for a in own: put(*a)
    lamp('SPOT', (-7, -2, 13), (-3.4, 13, 7.5), 8500, (.5, 1, .74), .25, 34, .9, HALL); lamp('POINT', (-3.6, 10.2, 6), (0, 0, 0), 110, (1, .72, .25), .2, coll=HALL)
    lamp('SPOT', (-3, 1, 5), (-2.6, 11, 2.6), 2500, (1, .36, .1), .2, 60, .9, HALL); lamp('POINT', (4.5, 8.2, 1.2), (0, 0, 0), 18, (1, .4, .13), .4, coll=HALL)
# class: his height standing (so that a crouching one isn't drawn bigger), turn, figure's middle right of the picture's (heights), room over his skull (pictures: as little as the companions have, a plume needs more), how much of him shows (see, heights), key light x, what of his own stands behind him
HERO = {
    'amazon': dict(over=.1, tall=6.4, yaw=20, x=.03, slide=-4.3, key=1.1, own=[('fortress', 'weapon_rack01', (-2.3, 8.0, .6), 20, .55)]),
    'assassin': dict(over=.052, tall=6.17, yaw=24, x=.045, own=[('cryptcountess1', 'curtain02', (-2.7, 9.4, 2.4), -80, 1.1)]),
    'barbarian': dict(tall=7.43, yaw=36, x=-.02, key=.85, own=[('fortress', 'great_axe01', (-2.3, 8.3, 1.9), 80, 1.0, 12)]),
    'druid': dict(tall=7.04, yaw=15, x=.02, key=1.15, own=[('gravey', 'act3_roots_hanging01', (-2.0, 9.6, 6.6), 90, .8)]),
    'necromancer': dict(tall=7.14, yaw=24, x=0, key=.7, own=[('andy3', 'spine01', (-2.4, 9.4, 4.1), 160, .5)]),
    'paladin': dict(tall=7.35, yaw=-14, x=.015, key=1.5, own=[('cathy3', 'church_statue01', (-2.3, 9.2, 0), 10, 1.35)]),
    'sorceress': dict(tall=6.39, yaw=20, x=.01, slide=-1.6, key=1.2, own=[('harem2', 'candlestand01', (-2.0, 8.6, 0), 0, 1.15)]),
    'warlock': dict(tall=7.15, yaw=-10, x=0, key=1.35, own=[('fortress', 'column_garg01', (-2.5, 9.6, -.9), 20, .46)]),
}
def slide(held, by):
    """what he holds, moved through his hands along its length: a spear's blade and a staff's head must be in the picture"""
    for o in held if by else ():
        v = np.array([x.co for x in o.data.vertices]); a = int(np.argmax(np.ptp(v, 0))); v[:, a] += by; o.data.vertices.foreach_set('co', v.ravel()); o.data.update()
def crown():
    """the top of the skull: what hangs on the head bone and is no hair"""
    dg = bpy.context.evaluated_depsgraph_get(); q = []
    for o in bpy.data.collections['body'].objects:
        if any(n.type == 'MIX' for m in o.data.materials for n in m.node_tree.nodes): continue
        gi = {g.index for g in o.vertex_groups if g.name in ('head', 'head_bind_jnt', 'head_M_JNT')}; on = [v.index for v in o.data.vertices if sum(g.weight for g in v.groups if g.group in gi) > .9]; e = o.evaluated_get(dg); me = e.to_mesh(); q += [e.matrix_world @ me.vertices[i].co for i in on]; e.to_mesh_clear()
    return Vector((sum(v.x for v in q)/len(q), sum(v.y for v in q)/len(q), max(v.z for v in q)))
def main(who, samples=96, trial=None, **new):
    s = bpy.context.scene; clear(); h = {**HERO[who], **new}; arm, held = pose(trial or who); out = trial or who; slide(held, h.get('slide', 0)); arm.rotation_euler = (0, 0, math.radians(h['yaw'])); bpy.context.view_layer.update(); top = crown(); arm.location -= Vector((top.x*.5, top.y, 0)); bpy.context.view_layer.update(); top = crown(); H = h['tall']; print('CROWN', who, [round(x, 2) for x in top])
    hall(h['own']); s.world.node_tree.nodes['Background'].inputs[0].default_value = (.35, .6, .55, 1); s.world.node_tree.nodes['Background'].inputs[1].default_value = .05
    u = H/6.8; P = lambda *a: tuple(x*u for x in a)   # lights grow with the hero
    men = [o for o in bpy.data.objects if o.type == 'MESH' and o.name not in HALL.objects]; figure = bpy.data.collections.new('figure'); s.collection.children.link(figure)
    for o in men:
        if not o.hide_render: figure.objects.link(o)
    L = [lamp('SPOT', P(7.5, -10, 13), P(0, 0, 4.6), 15000*u*u*h.get('key', 1), (.95, 1, .95), .12, 45, .3), lamp('SPOT', P(-9, -7, 5), P(0, 0, 4), 650*u*u, (.45, .85, .8), 1.5, 60, .5),
         lamp('SPOT', P(-6, 7.5, 9), P(0, 0, 5), 3200*u*u, (.5, 1, .85), .4, 60, .5), lamp('SPOT', P(-2.5, -7, .6), P(0, 0, 2.2), 420*u*u, (1, .42, .14), .6, 70, .8)]
    for l in L: l.light_linking.receiver_collection = figure   # they light him alone, the hall has its own
    cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); s.collection.objects.link(cam); s.camera = cam; W, T = 632, 984
    see = H*h.get('see', .7); dist = H*2.7; mid = top.z+h.get('over', .04)*see-see/2; cam.location = (-h['x']*H, -dist, mid-.02*H); cam.rotation_euler = (math.pi/2, 0, 0); cam.data.sensor_fit = 'VERTICAL'; cam.data.sensor_height = 24; cam.data.lens = 24*dist/see; cam.data.clip_end = 300; cam.data.shift_y = .02*H/see
    r = s.render; r.engine = 'CYCLES'; s.cycles.samples = samples; s.cycles.use_denoising = True; s.cycles.max_bounces = 4; p = bpy.context.preferences.addons['cycles'].preferences; p.compute_device_type = 'OPTIX'; p.get_devices(); on = [d for d in p.devices if '4060' in d.name and d.type == 'OPTIX']
    for d in p.devices: d.use = d in on
    s.cycles.device = 'GPU' if on else 'CPU'; r.resolution_x, r.resolution_y, r.resolution_percentage = W, T, 100; r.image_settings.color_mode = 'RGBA'; s.view_settings.view_transform = 'Standard'; r.film_transparent = True; r.filter_size = 1.2
    for name, hide in (('hero', HALL), ('hall', figure)):
        for c in (HALL, figure): c.hide_render = c is hide
        for o in men: o.hide_render = hide is figure or o.name not in figure.objects
        r.filepath = f'{C}r/{out}_{name}.png'; bpy.ops.render.render(write_still=True)
    print('CARD', who)
if __name__ == '__main__' and '--' in sys.argv and '/card.py' in ' '.join(sys.argv).replace(chr(92), '/'):
    a = sys.argv[sys.argv.index('--')+1:]; main(a[0], int(a[1]) if len(a) > 1 else 96, *a[2:3], **{k: float(v) for k, v in (x.split('=') for x in a[3:])})
