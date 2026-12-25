# SPDX-License-Identifier: GPL-2.0-or-later
"""Blender side of cardset.py: load(NAME) puts the preset into the open scene (Y up -> Z up) under an empty and returns it."""
import bpy, json, os, numpy as np
from mathutils import Matrix, Quaternion, Vector
C = 'D:/d2r-classes/cards/'; AX = Matrix(((1, 0, 0, 0), (0, 0, -1, 0), (0, 1, 0, 0), (0, 0, 0, 1)))
def material(n, d):
    if n in bpy.data.materials: return bpy.data.materials[n]
    m = bpy.data.materials.new(n); m.use_nodes = True; t = m.node_tree; b = t.nodes['Principled BSDF']; ln = t.links.new; b.inputs['Roughness'].default_value = .8
    def tex(k, color):
        i = t.nodes.new('ShaderNodeTexImage'); i.image = bpy.data.images.load(f'{C}tex/{d[k]}.png', check_existing=True); i.image.colorspace_settings.name = 'sRGB' if color else 'Non-Color'; return i
    if 'alb' in d:
        a = tex('alb', True); ln(a.outputs['Color'], b.inputs['Base Color'])
        if d['cut']: c = t.nodes.new('ShaderNodeMath'); c.operation = 'GREATER_THAN'; c.inputs[1].default_value = d['cut']; ln(a.outputs['Alpha'], c.inputs[0]); ln(c.outputs[0], b.inputs['Alpha'])
    if 'orm' in d: s = t.nodes.new('ShaderNodeSeparateColor'); ln(tex('orm', False).outputs['Color'], s.inputs[0]); ln(s.outputs['Green'], b.inputs['Roughness']); ln(s.outputs['Blue'], b.inputs['Metallic'])
    if 'nrm' in d: k = t.nodes.new('ShaderNodeNormalMap'); ln(tex('nrm', False).outputs['Color'], k.inputs['Color']); ln(k.outputs[0], b.inputs['Normal'])
    if 'emi' in d: ln(tex('emi', True).outputs['Color'], b.inputs['Emission Color']); b.inputs['Emission Strength'].default_value = 1
    return m
def load(name, skip=lambda f: False):
    Z = np.load(f'{C}set_{name}.npz'); models, mats, places = (json.loads(str(Z[k])) for k in ('models', 'mats', 'places')); me = {}; col = bpy.data.collections.new(name); bpy.context.scene.collection.children.link(col); root = bpy.data.objects.new('set_'+name, None); col.objects.link(root)
    for f, p, q, s in places:
        if f not in models or skip(f): continue
        for i, ns in models[f]:
            if i not in me:
                v = Z[f'{i}_pos']; tri = Z[f'{i}_tri']; m = me[i] = bpy.data.meshes.new(os.path.basename(f)); m.from_pydata(v.tolist(), [], tri.tolist()); uv = Z[f'{i}_uv'].copy(); uv[:, 1] = 1-uv[:, 1]; m.uv_layers.new().data.foreach_set('uv', uv[tri.ravel()].ravel().astype(np.float32))
                mi = np.zeros(len(tri), np.int32)
                for g, a, n in Z[f'{i}_grp']: mi[a:a+n] = g
                for x in ns: m.materials.append(material(x, mats[x]))
                m.polygons.foreach_set('material_index', mi); m.polygons.foreach_set('use_smooth', np.ones(len(tri), bool)); m.update()
            o = bpy.data.objects.new(os.path.basename(f), me[i]); col.objects.link(o); o.parent = root; o.matrix_local = AX @ Matrix.LocRotScale(Vector(p), Quaternion(q), Vector(s))
    return root, col, json.loads(str(Z['lights']))
