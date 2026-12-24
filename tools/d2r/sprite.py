# SPDX-License-Identifier: GPL-2.0-or-later
"""One armour look of one weapon's scene through IE AutoSpriter (type F000): the picture and, with him squashed flat onto the floor, PST's painted shadow.
blender -b work/CLASS/A_lo.blend --python tools/sprite.py -- LOOK_LETTER OUT [MOVES,..]"""
import bpy, sys, time
sys.path.insert(0, 'D:/d2r-classes/tools'); from clips import *
a = sys.argv[sys.argv.index('--')+1:]; L, out = a[0], a[1]; only = a[2].split(',') if len(a) > 2 else None
s = bpy.context.scene; p = s.IEAS_properties; arm = bpy.data.objects['Hero']
for k, c in LOOKS.items():
    for o in bpy.data.collections[c].objects: o.hide_render = k != L
for o in s.objects:
    if o.type == 'MESH': o.hide_viewport = True   # only the renders need the bodies: stepping a frame need not bend them once more
P = dict(AT1='Attack1', AT2='Attack2', HIT='Get_Hit', RUN='Run', WLK='Walk', SP1='Spell1', SP2='Spell2', GUP='Get_Up', DFB1='Death1', TK1='Talk1', STD='Stand', STDF1='StandF1', STDF2='StandF2', STC='Stance', STCF1='StanceF1', STCtoSTD='Stance_to_Stand', STDtoSTC='Stand_to_Stance')
five = ['Use_SO', 'Use_SW', 'Use_WE', 'Use_NW', 'Use_NO']; nine = five+['Use_SSW', 'Use_WSW', 'Use_WNW', 'Use_NNW']
p.Object_List = arm; p.Type = 'F000'; p.Every_X_Frame = 1; p.Prefix, p.Resref = '', 'B'; bpy.context.view_layer.objects.active = arm; t = time.time()
# The Barbarian is as tall as the Nameless One. The women are drawn taller than Diablo has them: PST's women stand 77-79 px to a man's 81
# (pst-ee-forever tools/sprite_sizes.py list).
K = .945*dict(amazon=1.07, assassin=1.12, sorceress=1.11).get(out.replace('\\', '/').split('/')[-3], 1)
for flat in (0, 1):
    arm.scale = (K, K, .001 if flat else K); s.eevee.taa_render_samples = 4 if flat else 16
    s.eevee.use_shadows = not flat
    if flat: s.view_layers[0].material_override = bpy.data.materials.new('shadow')
    for dirs in (five, nine):
        for n in p.bl_rna.properties.keys():
            if n.startswith('Use_') and p.bl_rna.properties[n].type == 'BOOLEAN': setattr(p, n, n in dirs)
        n = 0
        for key, code, _, _ in MOVES:
            if (key in NINE) == (dirs is nine) and (not only or code in only): setattr(p, 'PST_'+P[key], code); setattr(p, 'Use_'+key, True); n += 1
        p.Save_at = f'{out}/{"shadow" if flat else "pic"}'
        if n: assert bpy.ops.ieas.final() == {'FINISHED'}
print('DONE', L, out, round(time.time()-t), 's')
