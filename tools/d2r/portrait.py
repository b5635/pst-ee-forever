# SPDX-License-Identifier: GPL-2.0-or-later
"""Paperdolls (every look with this weapon) and, from the fist scene, the faces. blender -b work/CLASS/X_hi.blend --python tools/portrait.py -- CLASS LETTER"""
import bpy, sys, math
from mathutils import Vector
who, w = sys.argv[sys.argv.index('--')+1:][:2]; s = bpy.context.scene; arm = bpy.data.objects['Hero']; out = f'D:/d2r-classes/work/{who}/p/'
arm.scale = (1, 1, 1); s.view_layers[0].material_override = None
for m in bpy.data.materials:   # the weapon in its own colours here
    if m.name.startswith('weapon_'):
        b = m.node_tree.nodes['Principled BSDF']; tex = next(n for n in m.node_tree.nodes if n.type == 'TEX_IMAGE' and n.image.name.endswith('_alb.png')); m.node_tree.links.new(tex.outputs['Color'], b.inputs['Base Color'])
        for k, v in (('Metallic', .35), ('Specular IOR Level', .5)):
            for l in list(b.inputs[k].links): m.node_tree.links.remove(l)
            b.inputs[k].default_value = v
for o in list(bpy.data.objects):
    if o.type == 'LIGHT': bpy.data.objects.remove(o)
def sun(rot, e, col, ang=6):
    l = bpy.data.lights.new('sun', 'SUN'); l.energy = e; l.color = col; l.angle = math.radians(ang); o = bpy.data.objects.new('sun', l); o.rotation_euler = [math.radians(x) for x in rot]; s.collection.objects.link(o)
sun((52, 0, -38), 5.5, (1, .93, .84)); sun((70, 0, 65), 1.3, (.75, .85, 1)); sun((115, 0, 200), 3, (1, .8, .6))
s.world.node_tree.nodes['Background'].inputs[1].default_value = .25; s.eevee.taa_render_samples = 64
cam = s.camera; cam.data.type = 'PERSP'; cam.data.shift_y = 0
def shoot(name, at, dist, lens, size, yaw, frame, act='STD', up=0):
    arm.animation_data.action = bpy.data.actions[act]; arm.animation_data.action_slot = arm.animation_data.action.slots[0]; arm.rotation_euler = (0, 0, math.radians(yaw)); s.frame_set(frame)
    p = Vector(at); cam.location = p+Vector((0, -dist, up)); cam.rotation_euler = (p-cam.location).to_track_quat('-Z', 'Y').to_euler(); cam.data.lens = lens
    s.render.resolution_x, s.render.resolution_y = size; s.render.filepath = f'{out}{name}.png'; bpy.ops.render.render(write_still=True)
def head():   # the middle and the crown of the skull: what hangs on the head bone and is no hair (the Amazon's topknot)
    bpy.context.view_layer.update(); dg = bpy.context.evaluated_depsgraph_get(); q = []
    for o in bpy.data.collections['body'].objects:
        if any(n.type == 'MIX' for m in o.data.materials for n in m.node_tree.nodes): continue
        gi = {g.index for g in o.vertex_groups if g.name in ('head', 'head_bind_jnt', 'head_M_JNT')}; on = [v.index for v in o.data.vertices if sum(g.weight for g in v.groups if g.group in gi) > .9]
        e = o.evaluated_get(dg); me = e.to_mesh(); q += [e.matrix_world @ me.vertices[i].co for i in on]; e.to_mesh_clear()
    return sum(v.x for v in q)/len(q), sum(v.y for v in q)/len(q), max(v.z for v in q)
if w == 'D':   # held the other way round, or the blade hides behind the arm
    from mathutils import Matrix
    for o in bpy.data.objects:
        if o.type == 'MESH' and 'WEAPON' in o.vertex_groups: o.data.transform(Matrix.Rotation(math.pi, 4, 'X'))
for L, c in (('L', 'lit'), ('C', 'med'), ('P', 'hvy')):
    for k in ('lit', 'med', 'hvy'):
        for o in bpy.data.collections[k].objects: o.hide_render = k != c
    shoot(f'doll_{L}{w}', (0, 0, 3.75), 40, 130, (701, 956), 0, 1)
    if w == 'F':
        x, y, t = head(); print('HEAD', round(x, 2), round(y, 2), round(t, 2)); shoot(f'rec_{L}', (x+.1, y, t-.75), 12, 135, (600, 600), 18, 1)
        if L == 'L':
            for i in range(16):
                a = 2*math.pi*i/16; shoot(f'face_{i:02d}', (x, y, t-.7), 12, 150, (520, 408), 14+13*math.sin(a), 1, up=.5*math.sin(2*a))
print('DONE', w)
