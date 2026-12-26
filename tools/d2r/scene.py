# SPDX-License-Identifier: GPL-2.0-or-later
"""Builds work/CLASS/<weapon>_<hi|lo>.blend for the spriter: rig, meshes, materials, one action per move, PST's camera and light.
blender -b --factory-startup --python tools/scene.py -- CLASS WEAPON_LETTER hi|lo"""
import bpy, sys, json, math, numpy as np
from mathutils import Matrix
ROOT = 'D:/d2r-classes/'; sys.path.insert(0, ROOT+'tools'); from clips import *
who, wl, lod = sys.argv[sys.argv.index('--')+1:][:3]; weapon = WEAPONS[wl][0]
bpy.ops.wm.read_factory_settings(use_empty=True); sc = bpy.context.scene
M = np.load(f'{ROOT}work/{who}/mesh_{lod}.npz'); C = np.load(f'{ROOT}work/{who}/clips.npz'); MATS = json.loads(str(M['mats'])); names = json.loads(str(C['names']))+['WEAPON']; meta = json.loads(str(M['meta']))
AX = np.array([[1, 0, 0, 0], [0, 0, -1, 0], [0, 1, 0, 0], [0, 0, 0, 1]], float)   # Y up -> Z up
HAIR = {('barbarian', 'hair_shader'): (1.6, .95, .55), 'necromancer': (.62, .6, .57)}   # tints over the hair texture
def img(n, color):
    i = bpy.data.images.load(n, check_existing=True); i.colorspace_settings.name = 'sRGB' if color else 'Non-Color'; return i
import os
def material(name, tex):
    if tex: d = {k: f'D:/d2r-barbarian/png/{tex}_{k}.png' for k in ('alb', 'orm', 'nrm')}; d['cut'] = 0
    else: d = {k: f'{ROOT}png/{who}/{v}.png' if k in ('alb', 'orm', 'nrm') else v for k, v in MATS[name].items()}
    tex = tex or name.replace(':', '_')
    if tex in bpy.data.materials: return bpy.data.materials[tex]
    m = bpy.data.materials.new(tex); m.use_nodes = True; t = m.node_tree; b = t.nodes['Principled BSDF']; ln = t.links.new; hair = d.get('hair')
    a = t.nodes.new('ShaderNodeTexImage'); a.image = img(d['alb'], True)
    if hair:
        mix = t.nodes.new('ShaderNodeMix'); mix.data_type = 'RGBA'; mix.blend_type = 'MULTIPLY'; mix.inputs['Factor'].default_value = 1; mix.inputs['B'].default_value = (*HAIR.get((who, name), HAIR.get(who, (1, 1, 1))), 1); ln(a.outputs['Color'], mix.inputs['A']); ln(mix.outputs['Result'], b.inputs['Base Color'])
    else: ln(a.outputs['Color'], b.inputs['Base Color'])
    if d['cut']:
        c = t.nodes.new('ShaderNodeMath'); c.operation = 'GREATER_THAN'; c.inputs[1].default_value = d['cut']; ln(a.outputs['Alpha'], c.inputs[0]); ln(c.outputs[0], b.inputs['Alpha'])
    if 'orm' in d and os.path.exists(d['orm']):
        o = t.nodes.new('ShaderNodeTexImage'); o.image = img(d['orm'], False); s = t.nodes.new('ShaderNodeSeparateColor'); ln(o.outputs['Color'], s.inputs[0]); ln(s.outputs['Green'], b.inputs['Roughness'])
        k = t.nodes.new('ShaderNodeMath'); k.operation = 'MULTIPLY'; k.inputs[1].default_value = .6; ln(s.outputs['Blue'], k.inputs[0]); ln(k.outputs[0], b.inputs['Metallic'])
    else: b.inputs['Roughness'].default_value = .7
    if 'nrm' in d and os.path.exists(d['nrm']):
        n = t.nodes.new('ShaderNodeTexImage'); n.image = img(d['nrm'], False); k = t.nodes.new('ShaderNodeNormalMap'); ln(n.outputs['Color'], k.inputs['Color']); ln(k.outputs[0], b.inputs['Normal'])
    if tex.startswith('weapon_'):
        at = t.nodes.new('ShaderNodeAttribute'); at.attribute_name = 'blade'; f = t.nodes.new('ShaderNodeMath'); f.operation = 'MULTIPLY'; st = t.nodes.new('ShaderNodeMath'); st.operation = 'GREATER_THAN'; st.inputs[1].default_value = .5; ln(at.outputs['Fac'], st.inputs[0]); ln(st.outputs[0], f.inputs[0])
        if 'club' in tex: f.inputs[1].default_value = 1
        else: g = t.nodes.new('ShaderNodeMath'); g.operation = 'GREATER_THAN'; g.inputs[1].default_value = .5; ln(s.outputs['Blue'], g.inputs[0]); ln(g.outputs[0], f.inputs[1])
        bw = t.nodes.new('ShaderNodeRGBToBW'); ln(a.outputs['Color'], bw.inputs[0]); rng = t.nodes.new('ShaderNodeMapRange'); rng.inputs[1].default_value = .02; rng.inputs[2].default_value = .35; rng.inputs[3].default_value = .15; rng.inputs[4].default_value = .95; ln(bw.outputs[0], rng.inputs[0])
        cy = t.nodes.new('ShaderNodeCombineColor'); ln(rng.outputs[0], cy.inputs['Green']); ln(rng.outputs[0], cy.inputs['Blue']); mx = t.nodes.new('ShaderNodeMix'); mx.data_type = 'RGBA'
        ln(f.outputs[0], mx.inputs['Factor']); ln(a.outputs['Color'], mx.inputs['A']); ln(cy.outputs[0], mx.inputs['B']); ln(mx.outputs['Result'], b.inputs['Base Color'])
        iv = t.nodes.new('ShaderNodeMath'); iv.operation = 'SUBTRACT'; iv.inputs[0].default_value = 1; ln(f.outputs[0], iv.inputs[1]); kk = t.nodes.new('ShaderNodeMath'); kk.operation = 'MULTIPLY'; ln(iv.outputs[0], kk.inputs[0]); ln(k.outputs[0], kk.inputs[1]) if False else None; kk.inputs[1].default_value = 0; ln(kk.outputs[0], b.inputs['Metallic'])
        sp = t.nodes.new('ShaderNodeMath'); sp.operation = 'MULTIPLY'; sp.inputs[1].default_value = .5; ln(iv.outputs[0], sp.inputs[0]); ln(sp.outputs[0], b.inputs['Specular IOR Level'])
    m.use_backface_culling = False; return m
arm = bpy.data.objects.new('Hero', bpy.data.armatures.new('Hero')); sc.collection.objects.link(arm); bpy.context.view_layer.objects.active = arm; arm.select_set(True)
used = {b for m in meta for b in m['bones']} | {'WEAPON'}
bpy.ops.object.mode_set(mode='EDIT')
for n in names:
    if n in used: e = arm.data.edit_bones.new(n); e.head = (0, 0, 0); e.tail = (0, 1, 0); e.roll = 0
bpy.ops.object.mode_set(mode='OBJECT')
assert max(abs(x) for b in arm.data.bones for r in (b.matrix_local-Matrix.Identity(4)) for x in r) < 1e-6
BLADE = {'club': lambda z: z > .65, 'hammer': lambda z: z > 1.5, 'axe': lambda z: z > 1.15, 'dagger': lambda z: z < -.55}
GROW = {'axe': 1.4, 'club': 1.35, 'hammer': 1.35, 'dagger': .95}
colls = {}
for m in meta:
    if m['coll'].startswith('w_') and m['coll'] != f'w_{weapon}': continue
    if m['coll'] not in colls: colls[m['coll']] = bpy.data.collections.new(m['coll']); sc.collection.children.link(colls[m['coll']])
    k = m['key']; v = M[k+'_pos'] @ AX[:3, :3].T; v = v*GROW[weapon] if m['bone'] else v; tri = M[k+'_tri']; me = bpy.data.meshes.new(m['name']); me.from_pydata(v.tolist(), [], tri.tolist())
    uv = M[k+'_uv'].copy(); uv[:, 1] = 1-uv[:, 1]; me.uv_layers.new().data.foreach_set('uv', uv[tri.ravel()].ravel().astype(np.float32))
    mi = np.zeros(len(tri), np.int32)
    for g, first, n in m['groups']: mi[first:first+n] = g
    for x in m['mats']: me.materials.append(material(x, m['tex']))
    me.polygons.foreach_set('material_index', mi); me.polygons.foreach_set('use_smooth', np.ones(len(tri), bool)); me.update()
    o = bpy.data.objects.new(m['name'], me); colls[m['coll']].objects.link(o); o.parent = arm
    if m['bone']:
        at = me.attributes.new('blade', 'FLOAT', 'POINT'); at.data.foreach_set('value', BLADE[weapon](v[:, 2]/GROW[weapon]).astype(np.float32))
    if m['bone']: o.vertex_groups.new(name='WEAPON').add(list(range(len(v))), 1, 'REPLACE')
    else:
        w, bi = M[k+'_w'], M[k+'_bi']
        gs = [o.vertex_groups.new(name=b) for b in m['bones']]
        if not len(w): gs[0].add(list(range(len(v))), 1, 'REPLACE')
        for j in range(w.shape[1] if len(w) else 0):
            for q in np.nonzero(w[:, j] > 0)[0]: gs[bi[q, j]].add([int(q)], float(w[q, j]), 'ADD')
    o.modifiers.new('rig', 'ARMATURE').object = arm
arm.rotation_mode = 'XYZ'; arm.animation_data_create()
for b in arm.pose.bones: b.rotation_mode = 'QUATERNION'
low = 0
for key, code, n, r in MOVES:
    P = C[f'c_{wl}_{key}'].astype(float); n = len(P); D = AX @ P.transpose(0, 1, 3, 2) @ AX.T; act = bpy.data.actions.new(code); act.use_fake_user = True; slot = act.slots.new(id_type='OBJECT', name=arm.name); arm.animation_data.action = act; arm.animation_data.action_slot = slot
    for i, b in enumerate(names):
        if b not in used: continue
        dec = [Matrix(D[f, i]).decompose() for f in range(n)]
        for path, ix, cnt in (('location', 0, 3), ('rotation_quaternion', 1, 4), ('scale', 2, 3)):
            for a in range(cnt):
                fc = act.fcurves.new(f'pose.bones["{b}"].{path}', index=a); fc.keyframe_points.add(n)
                fc.keyframe_points.foreach_set('co', np.array([(f+1, dec[f][ix][a]) for f in range(n)], np.float32).ravel()); fc.keyframe_points.foreach_set('interpolation', [0]*n)
    act.use_frame_range = True; act.frame_start = 1; act.frame_end = n
ELEV = math.radians(33); SIZE = 256; PX = 81*1.075; HEIGHT = 7.55*1.0   # px he stands tall; his height in D2R units (measured below)
cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); sc.collection.objects.link(cam); sc.camera = cam; cam.data.type = 'ORTHO'; cam.data.ortho_scale = 17.6*SIZE/224; cam.data.clip_end = 200
d = 60; cam.location = (0, -d*math.cos(ELEV), d*math.sin(ELEV)); cam.rotation_euler = (math.pi/2-ELEV, 0, 0); cam.data.shift_y = 30/SIZE   # the floor point under him sits 30 px below the middle
def sun(rot, e, col, ang=8, shadow=True):
    l = bpy.data.lights.new('sun', 'SUN'); l.energy = e; l.color = col; l.angle = math.radians(ang); l.use_shadow = shadow; o = bpy.data.objects.new('sun', l); o.rotation_euler = [math.radians(x) for x in rot]; sc.collection.objects.link(o)
sun((38, 0, 14), 5.5, (1, .97, .92)); sun((62, 0, -55), 1, (.85, .9, 1), shadow=False)
w = bpy.data.worlds.new('w'); sc.world = w; w.use_nodes = True; w.node_tree.nodes['Background'].inputs[0].default_value = (.55, .57, .62, 1); w.node_tree.nodes['Background'].inputs[1].default_value = .3
r = sc.render; r.engine = 'BLENDER_EEVEE_NEXT'; r.resolution_x = r.resolution_y = SIZE; r.resolution_percentage = 100; r.film_transparent = True; r.image_settings.file_format = 'PNG'; r.image_settings.color_mode = 'RGBA'; r.filter_size = 1.0
sc.eevee.taa_render_samples = 16; sc.view_settings.view_transform = 'Standard'; sc.view_settings.look = 'None'; sc.frame_start = 1
bpy.ops.wm.save_as_mainfile(filepath=f'{ROOT}work/{who}/{wl}_{lod}.blend'); print('SAVED', who, wl, lod, len(bpy.data.objects), 'objects', len(bpy.data.actions), 'actions')
