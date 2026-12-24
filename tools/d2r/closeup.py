# SPDX-License-Identifier: GPL-2.0-or-later
"""The faces alone, framed, lit and acted as Torment's: the head fills the picture, one hard light, deep shadows. a = well, b = poisoned (hangs the
head, heaves), c = hurt (bowed, teeth bared), d = held (thrown back, shoulders drawn up), f = asleep (chin on the chest), e = stone (recoils, an arm thrown up, all of it rock); xB = the idle's shut eyes.
blender -b work/CLASS/F_hi.blend --python tools/closeup.py -- CLASS [NAME,NAME..]     only these pictures (rec, a00, aB, b07, d ..). Needs work/CLASS/rig.json (rigs.py)."""
import bpy, sys, math, re
from mathutils import Vector
a = sys.argv[sys.argv.index('--')+1:]; who = a[0]; ONLY = a[1].split(',') if len(a) > 1 else None
s = bpy.context.scene; arm = bpy.data.objects['Hero']; out = f'D:/d2r-classes/work/{who}/p/'
arm.scale = (1, 1, 1); s.view_layers[0].material_override = None
for o in list(bpy.data.objects):
    if o.type == 'LIGHT': bpy.data.objects.remove(o)
def sun(rot, e, col, ang):
    l = bpy.data.lights.new('sun', 'SUN'); l.energy = e; l.color = col; l.angle = math.radians(ang); o = bpy.data.objects.new('sun', l); o.rotation_euler = [math.radians(x) for x in rot]; s.collection.objects.link(o)
LIFT = {'paladin': 1.7, 'warlock': 1.15, 'necromancer': .8}.get(who, 1)   # dark and pale skins
DARK = {'paladin': 1.3, 'druid': 1.3, 'necromancer': 1.4, 'warlock': 1.35, 'sorceress': 1.15}.get(who, 1)   # who drowns in the hurt state's shadows
LIGHT = {'a': [((52, 0, -66), 7.5*LIFT, (1, .95, .88), 2), ((75, 0, 50), .45*LIFT, (.8, .85, 1), 10), ((105, 0, 150), 6, (1, .5, .16), 4)],   # the fire behind
         'b': [((26, 0, -30), 6.5*LIFT, (.86, 1, .46), 3), ((80, 0, -40), .9*LIFT, (.55, .8, .4), 12), ((110, 0, 140), 1.5, (.6, .9, .3), 6)],   # from above, green
         'c': [((56, 0, -60), 5.6*LIFT*DARK, (1, .93, .85), 1), ((82, 0, 92), 2.6*LIFT*DARK, (1, .18, .08), 4), ((80, 0, 10), .22*LIFT*DARK, (1, .5, .4), 15)],   # one hard edge, a red rim, the rest black as Torment's
         'd': [((50, 0, -42), 5*LIFT, (.8, .95, 1), 2), ((75, 0, 55), 1.3*LIFT, (.35, .6, 1), 8), ((100, 0, 150), 2, (.4, .7, 1), 5)],
         'e': [((46, 0, -62), 7, (1, .98, .94), 1.5), ((80, 0, 60), .5, (.9, .95, 1), 10)],   # the same for all: they are one kind of rock
         'f': [((30, 0, 48), 6*LIFT, (1, .94, .84), 2), ((75, 0, -50), .5*LIFT, (.6, .7, 1), 10)]}
def light(k):
    for o in list(bpy.data.objects):
        if o.type == 'LIGHT': bpy.data.objects.remove(o)
    for l in LIGHT[k]: sun(*l)
    s.world.node_tree.nodes['Background'].inputs[1].default_value = (.03 if k == 'c' else .12)*LIFT
s.eevee.taa_render_samples = 48
for c in ('lit', 'med', 'hvy'):
    for o in bpy.data.collections[c].objects: o.hide_render = c != 'lit'
arm.animation_data.action = bpy.data.actions['STD']; arm.animation_data.action_slot = arm.animation_data.action.slots[0]
cam = s.camera; cam.data.type = 'PERSP'; cam.data.shift_y = 0; s.frame_set(1); arm.rotation_euler = (0, 0, 0); bpy.context.view_layer.update()
def head():   # the box of the skull and face: what hangs on the head bone and is no hair
    dg = bpy.context.evaluated_depsgraph_get(); q = []
    for o in bpy.data.collections['body'].objects:
        if any(n.type == 'MIX' for m in o.data.materials for n in m.node_tree.nodes): continue
        gi = {g.index for g in o.vertex_groups if g.name in ('head', 'head_bind_jnt', 'head_M_JNT')}; on = [v.index for v in o.data.vertices if sum(g.weight for g in v.groups if g.group in gi) > .9]
        e = o.evaluated_get(dg); me = e.to_mesh(); q += [e.matrix_world @ me.vertices[i].co for i in on]; e.to_mesh_clear()
    return Vector((sum(v.x for v in q)/len(q), sum(v.y for v in q)/len(q), max(v.z for v in q)))
c = head(); print('HEAD', [round(x, 2) for x in c])
def shoot(name, c, size, tall, drop, side, yaw, up):   # tall = height of the picture in rig units, drop = its middle under the crown
    # the hero turns, the head stays where it is: put the camera at the turned head
    r = math.radians(yaw); arm.rotation_euler = (0, 0, r); bpy.context.view_layer.update()
    p = Vector((c.x*math.cos(r)-c.y*math.sin(r)+side, c.x*math.sin(r)+c.y*math.cos(r), c.z-drop)); d = 9
    cam.location = p+Vector((0, -d, up)); cam.rotation_euler = (p-cam.location).to_track_quat('-Z', 'Y').to_euler()
    w, h = size; cam.data.sensor_fit = 'VERTICAL'; cam.data.sensor_height = 24; cam.data.lens = 24*d/tall
    s.render.resolution_x, s.render.resolution_y = size; s.render.filepath = f'{out}near_{name}.png'; bpy.ops.render.render(write_still=True)
TALL = {'amazon': .12, 'druid': .08, 'sorceress': .06}.get(who, 0)   # hair and helmets above the skull
def lids():   # the upper lids turn about the eyeballs down to the lower ones: Torment's idle is this one picture, all else still
    out = []; ms = [o for o in bpy.data.collections['body'].objects if o.type == 'MESH']; side = lambda n: 'L' if re.search(r'(^|_)L(_|$)', n) else 'R'
    for sd in 'LR':
        ball, up, low = [], [], []
        for o in ms:
            g = {x.index: x.name for x in o.vertex_groups if re.search(r'eye|lid', x.name, re.I) and 'brow' not in x.name and side(x.name) == sd}
            for v in o.data.vertices:
                w = [0, 0, 0]
                for k in v.groups:
                    n = g.get(k.group)
                    if n: w[0 if 'lid' not in n else 2 if re.search('low|lwr', n, re.I) else 1] += k.weight
                if w[0] > .9: ball.append(v.co.copy())
                elif w[1] > .05 and w[1] >= w[2]: up.append((v, w[1], len(o.data.materials) and 'hair' in o.data.materials[0].name))
                elif w[2] > .3: low.append((v, w[2]))
        e = Vector([(min(q[i] for q in ball)+max(q[i] for q in ball))/2 for i in range(3)]); R = (max(q.x for q in ball)-min(q.x for q in ball))/2
        ang = lambda q: math.atan2(q.z-e.z, e.y-q.y)
        bins = [(-.9+.2*i)*R for i in range(10)]; near = lambda L, x: [ang(v.co) for v, w, *_ in L if w > .4 and abs(v.co.x-e.x-x) < .16*R and (v.co-e).length < 1.35*R]
        gap = [(x, min(near(up, x)), max(near(low, x))) for x in bins if near(up, x) and near(low, x)]
        print('LIDS', who, sd, 'R', round(R, 3), [(round(x/R, 1), round(math.degrees(a)), round(math.degrees(b))) for x, a, b in gap])
        for v, w, hair in up:
            x, a, b = min(gap, key=lambda k: abs(k[0]-(v.co.x-e.x))); q = v.co-e; f = ang(v.co); r = math.hypot(q.y, q.z); f2 = f-max(a-b, 0)*min(w*1.4, 1)*max(0, 1-max(f-a, 0)/1.3)
            r = max(r, math.sqrt(max((R*1.05)**2-q.x**2, 0))) if f2 < f else r; out.append((v, v.co.copy(), e+Vector((q.x, -r*math.cos(f2), r*math.sin(f2)))))
    return out, ms
# --- acting: the rig's bones have no parents in Blender, so the pose is worked out here on matrices (rest mesh -> posed) ---
import json, numpy as np
rig = json.load(open(f'D:/d2r-classes/work/{who}/rig.json')); NM = rig['names']; IX = {n: i for i, n in enumerate(NM)}; PA = rig['parent']; N = len(NM)
AX = np.array([[1, 0, 0, 0], [0, 0, -1, 0], [0, 1, 0, 0], [0, 0, 0, 1]], float); REST = np.array(rig['rest'])@AX[:3, :3].T; STD = np.array([AX@np.array(m).T@AX.T for m in rig['std']])
for b in arm.pose.bones: assert b.name not in IX or np.abs(np.array(b.matrix)-STD[IX[b.name]]).max() < 2e-3, b.name
def up(i):
    while i >= 0: yield i; i = PA[i]
for i, n in enumerate(NM):   # the Barbarian's and the Sorceress's lower lips hang on the skull
    if 'jaw' in IX and re.search('mouth_low|chin|mouthcorner_low', n): PA[i] = IX['jaw']
KIDS = [[] for _ in range(N)]
for i in range(N):
    for j in up(i): KIDS[j].append(i)
first = lambda *n: next(IX[x] for x in n if x in IX)
HEAD = first('head_M_JNT', 'head_bind_jnt', 'head'); NECK = [IX[x] for x in ('neck', 'neck_bind_jnt', 'neck_01_M_JNT', 'neck_02_M_JNT') if x in IX]; JAW = first('jaw', 'jaw_bind_jnt', 'jaw_M_JNT'); CHEST = first('chest', 'spine_04_bind_jnt', 'spine_03_M_JNT')
ARM = {S: (first(f'{S}_Clavicle', f'{S}_shoulder_bind_jnt', f'clavicle_{S}_JNT'), first(f'{S}_UpperArm', f'{S}_upr_arm_bind_jnt', f'shoulder_{S}_JNT'), first(f'{S}_ForeArm', f'{S}_lwr_arm_bind_jnt', f'elbow_{S}_JNT'), first(f'{S}_Wrist', f'{S}_hand_bind_jnt', f'wrist_{S}_JNT')) for S in 'LR'}
unit = lambda v: np.asarray(v, float)/np.linalg.norm(v)
def turn(axis, deg): a = unit(axis); r = math.radians(deg); K = np.array([[0, -a[2], a[1]], [a[2], 0, -a[0]], [-a[1], a[0], 0]]); return np.eye(3)+math.sin(r)*K+(1-math.cos(r))*K@K
def between(a, b):
    a, b = unit(a), unit(b); v = np.cross(a, b); n = np.linalg.norm(v); return np.eye(3) if n < 1e-6 else turn(v, math.degrees(math.atan2(n, a@b)))
LIDS, BODY = lids()
EYES = np.mean([REST[IX[n]] for n in NM if re.fullmatch(r'[LR]_eye(_bind_jnt)?|eyeBall_[LR]_JNT', n)], 0); R = .05
def petrify():   # every material becomes one rock: mottled grey and rough, no cracks (the user's rule); hair keeps its strands' shape. For good, so it is the last picture
    for o in [o for o in bpy.data.objects if o.type == 'MESH' and not o.hide_render]:
        at = o.data.attributes.new('rest', 'FLOAT_VECTOR', 'POINT'); at.data.foreach_set('vector', [x for v in o.data.vertices for x in v.co])
        for m in o.data.materials:
            nt = m.node_tree
            if 'rock' in nt.nodes or not any(n.type == 'BSDF_PRINCIPLED' for n in nt.nodes): continue
            b = next(n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED'); new = nt.nodes.new; link = nt.links.new
            def math_(op, a, b_=0., clamp=False):
                n = new('ShaderNodeMath'); n.operation = op; n.use_clamp = clamp
                for i, v in enumerate((a, b_)): link(v, n.inputs[i]) if hasattr(v, 'is_output') else setattr(n.inputs[i], 'default_value', v)
                return n.outputs[0]
            r = new('ShaderNodeAttribute'); r.name = 'rock'; r.attribute_name = 'rest'; r = r.outputs['Vector']
            def noise(scale, detail): n = new('ShaderNodeTexNoise'); n.inputs['Scale'].default_value = scale; n.inputs['Detail'].default_value = detail; link(r, n.inputs['Vector']); return n
            tone = math_('MULTIPLY_ADD', noise(6, 4).outputs[0], .62); tone.node.inputs[2].default_value = -.02; c = b.inputs['Base Color']
            if c.links:   # a trace of what was painted there: brows, lips, patterns
                g = new('ShaderNodeRGBToBW'); link(c.links[0].from_socket, g.inputs[0]); tone = math_('MULTIPLY', tone, math_('ADD', math_('POWER', g.outputs[0], .35), .45))
            k = new('ShaderNodeCombineColor')
            for i, f in enumerate((1, .97, .9)): link(math_('MULTIPLY', tone, f), k.inputs[i])
            link(k.outputs[0], c)
            for n, x in (('Metallic', 0), ('Roughness', .95)):
                for l in list(b.inputs[n].links): nt.links.remove(l)
                b.inputs[n].default_value = x
            bp = new('ShaderNodeBump'); bp.inputs['Strength'].default_value = .45; bp.inputs['Distance'].default_value = .03; link(noise(16, 8).outputs[0], bp.inputs['Height'])
            q = b.inputs['Normal']
            if q.links: link(q.links[0].from_socket, bp.inputs['Normal'])
            link(bp.outputs[0], q)
class Pose:
    def __init__(s): s.M = STD.copy()
    def at(s, i, p=None): return (s.M[i]@np.append(REST[i] if p is None else p, 1))[:3]
    def rot(s, i, Q):   # bone i and all that hangs on it, about its joint
        T = np.eye(4); p = s.at(i); T[:3, :3] = Q; T[:3, 3] = p-Q@p
        for j in KIDS[i]: s.M[j] = T@s.M[j]
    def frame(s): return s.M[HEAD][:3, :3]   # columns: x = her left, -y = where the face looks, z = up
    def head(s, nod, look=0, tilt=0):   # degrees: down, to the hero's left, to the hero's left shoulder
        s.rot(CHEST, turn((1, 0, 0), nod*.12))
        w = [(i, .45/len(NECK)) for i in NECK]+[(HEAD, .55)]
        for i, k in w: F = s.frame(); s.rot(i, turn(F[:, 0], nod*k)@turn((0, 0, 1), look*k)@turn(-F[:, 1], tilt*k))
        for n in NM:   # hair hangs down
            if re.fullmatch(r'(hair|ponytail|main_hair|[LR]_hair)_01(_bind_jnt)?', n): s.rot(IX[n], turn(s.frame()[:, 0], -nod*(.45 if nod > 0 else .2)))
    def face(s, jaw=0, brow=0, snarl=0, sad=0):   # degrees; 0..1: brows knit, lips off the teeth, corners of the mouth down
        F = s.frame(); s.rot(JAW, turn(F[:, 0], jaw)); mid = EYES[0]
        def push(i, x, y, z):
            for j in KIDS[i]: s.M[j][:3, 3] += F@(np.array([x, -y, z])*R)
        for i, n in enumerate(NM):
            sd = np.sign(REST[i][0]-mid); far = min(abs(REST[i][0]-mid)/(2.2*R), 1); l = n.lower()
            if 'brow' in l: push(i, -sd*.35*brow*(1-far*.6), .12*brow, (-.62+far*.75)*brow)
            elif re.search('mouthcorner|corner_lip|^[lr]_lip_', l): push(i, sd*.22*snarl, -.1*snarl, .12*snarl-.45*sad)
            elif re.search('mouth_up|upr_lip|lip_up', l): push(i, 0, .05*snarl, .38*snarl*(.5+far)-.05*sad)
            elif re.search('mouth_low|lwr_lip|lip_low', l): push(i, 0, 0, -.3*snarl)
            elif re.search('nasal|nasolabial|zyg|cheek|nostril|[lr]_nose', l): push(i, 0, .06*snarl, .26*snarl)
    def reach(s, S, target, pole, F=None, P=None, curl=0):   # hand S to a point, the elbow towards pole, fingers along F, palm facing P
        c, u, f, h = ARM[S]; a, e, w = s.at(u), s.at(f), s.at(h); g = np.asarray(target, float)
        s.rot(c, between(a-s.at(c), a-s.at(c)+.14*unit(g-a)*np.linalg.norm(a-s.at(c))+np.array([0, 0, .03]))); a, e, w = s.at(u), s.at(f), s.at(h)
        A, B = np.linalg.norm(e-a), np.linalg.norm(w-e); d = g-a; D = min(max(np.linalg.norm(d), abs(A-B)*1.05), (A+B)*.995); d = unit(d); g = a+d*D
        x = (A*A-B*B+D*D)/(2*D); q = np.asarray(pole, float); q = unit(q-d*(q@d)); E = a+d*x+q*math.sqrt(max(A*A-x*x, 0))
        s.rot(u, between(e-a, E-a)); s.rot(f, between(s.at(h)-s.at(f), g-s.at(f)))
        fin = [i for i in KIDS[h] if re.search('finger|thumb|hand_(ring|middle|index|pinky)', NM[i], re.I) and i != h]; tmb = [i for i in fin if re.search('thumb|tmb', NM[i], re.I)]; four = [i for i in fin if i not in tmb]
        roots = [i for i in four if not any(j in four for j in list(up(i))[1:])]; tips = [i for i in four if len(KIDS[i]) == 1]
        def axes():
            o = s.at(h); m = unit(np.mean([s.at(i) for i in roots], 0)-o); r = [s.at(i) for i in roots]; k = max(((r[i]-r[j]) for i in range(len(r)) for j in range(len(r))), key=np.linalg.norm); n = np.cross(m, k); n = unit(n)
            t = np.mean([s.at(i) for i in tmb], 0)-o; return m, (n if n@t > 0 else -n)
        if F is not None:
            m, n = axes(); F = unit(F); P = np.asarray(P, float); P = unit(P-F*(P@F)); Q = np.stack([F, P, np.cross(F, P)], 1)@np.stack([m, n, np.cross(m, n)], 1).T
            v = unit(s.at(h)-s.at(f)); q = np.array([Q[2, 1]-Q[1, 2], Q[0, 2]-Q[2, 0], Q[1, 0]-Q[0, 1]]); tw = 2*math.atan2(q@v, 1+np.trace(Q)); tw = (tw+math.pi) % (2*math.pi)-math.pi   # the twist belongs to the forearm
            s.rot(f, turn(v, math.degrees(tw)*.85)); m, n = axes(); s.rot(h, np.stack([F, P, np.cross(F, P)], 1)@np.stack([m, n, np.cross(m, n)], 1).T)
        for i in sorted(four, key=lambda i: len(list(up(i)))):
            m, n = axes() if i in roots else (m, n); s.rot(i, turn(np.cross(m, n), curl*(.55 if i in roots else 1)))
        for i in tmb: s.rot(i, turn(np.cross(m, n), curl*.25))
    def show(s, shut=0):
        for b in arm.pose.bones:
            if b.name in IX: b.matrix_basis = Matrix(s.M[IX[b.name]].tolist())
        for v, o, c in LIDS: v.co = o.lerp(c, shut)
        for o in BODY: o.data.update()
        bpy.context.view_layer.update()
from mathutils import Matrix
arm.animation_data.action = None
SKULL = np.linalg.inv(STD[HEAD])@np.append(np.array(c), 1)   # the crown, in the head's own space
crown = lambda P: (P.M[HEAD]@SKULL)[:3]
HAND = {'amazon': 'brow', 'sorceress': 'brow', 'warlock': 'brow', 'necromancer': 'mouth', 'paladin': 'mouth', 'assassin': 'mouth'}.get(who)   # who puts a hand to it when sick: as Annah, as Grace; the others heave as the Nameless One
SHIELD = 'L'   # the arm away from the light
CLUTCH = who in ('amazon', 'druid', 'necromancer', 'sorceress')   # and when hurt, as Grace
smooth = lambda x: (lambda q: q*q*(3-2*q))(min(max(x, 0), 1))
def hand(P, S, what, k):   # k: 0 = where it hangs, 1 = there
    F = P.frame(); x, y, z = F[:, 0], -F[:, 1], F[:, 2]; sd = x if S == 'L' else -x; e = P.at(HEAD, EYES); lo = np.array([0, 0, -1.])
    spot, fing, palm, curl, pole = {'brow': (e+z*3.6*R+y*2.4*R+sd*4.2*R, -sd+z*.22, -y-z*.25, 9, sd*.9+lo*.5+y*.3), 'mouth': (e-z*8.8*R+y*2.4*R+sd*3.4*R, -sd*.75+z*.65, -y, 26, sd*.8+lo*.8+y*.2),
        'shield': (e+z*5.5*R-y*1.5*R+sd*9*R, -sd*.6+z*.7+y*.1, y-sd*.2, 12, sd*.9-lo*.1+y*.2)}[what]
    w = P.at(ARM[S][3]); P.reach(S, w+(spot-w)*k, pole, *( (fing, palm) if k > .15 else (None, None)), curl=curl*k)
def act(k, i=0):
    """picture i of 16 (0 = the idle's) of state k -> pose, shut eyes 0..1, camera yaw, camera height, share of the head's way the camera follows"""
    P = Pose(); t = i/16; w = math.sin(4*math.pi*t); go = smooth(t/.28)*smooth((1-t)/.28); sway = math.sin(2*math.pi*t)
    if k == 'a': return P, 0, 22+14*sway, .8+.7*math.sin(4*math.pi*t), 1
    if k == 'b':
        shake = go*math.sin(2*math.pi*t*4)
        if HAND == 'brow': P.head(30-42*go+3*w, 8-10*go+4*sway, 10-14*go+2*w); P.face(4+11*go, .5+.5*go, .25*go, .7); hand(P, 'L', 'brow', go) if go > .02 else 0; return P, .45+.5*go, 8, .6, .75
        if HAND == 'mouth': P.head(30+13*go+3*shake, 6, 8); P.face(4+8*go, .7+.3*go, .2, .8); hand(P, 'R', 'mouth', go) if go > .02 else 0; return P, .5+.45*go, 6, .3, .75
        P.head(30-14*go+10*go*math.sin(6*math.pi*t+1), 6+8*sway, 8+4*go); P.face(4+go*(19+5*math.sin(6*math.pi*t)), .9, .8*go, .5); return P, .45+.4*go, 8, .4, .7
    if k == 'c':
        if CLUTCH: P.head(20-24*go+3*w, -6-8*go+4*sway, -9-6*go+2*w); P.face(5+10*go, 1, .5+.4*go, .5); hand(P, 'R', 'brow', go) if go > .02 else 0; return P, .3+.6*go, 16, .5, .75
        P.head(20+13*go+3*go*math.sin(6*math.pi*t), -6-16*go, -9-5*go); P.face(6+9*go, 1, .6+.4*go, .4); return P, .3+.5*go, 16, .5, .72
    if k == 'd':
        P.head(-19, -14, 15); P.face(15, -.45, .35, .5)
        for S in 'LR': c = ARM[S][0]; P.rot(c, turn((0, 1, 0), (-13 if S == 'L' else 13)))   # shoulders drawn up
        return P, -.25, 8, -.2, .8
    if k == 'e':
        P.head(-13, 12 if SHIELD == 'R' else -12, 8 if SHIELD == 'R' else -8); P.face(17, .7, .6, .5); hand(P, SHIELD, 'shield', 1); return P, .15, 8, .3, .8
    P.head(46, 14, 16); P.face(5, 0, 0, .3); return P, 1, -26, .9, .8   # f
def picture(name):
    k = name[0]; i = int(name[1:]) if name[1:].isdigit() else 0; P, shut, yaw, height, follow = act(k, i)
    if name.endswith('B'): shut = 1
    P.show(shut); c0 = np.array(c); q = c0+(crown(P)-c0)*follow; low = (1-P.frame()[2, 2])*.30   # a bowed head: the crown is no longer its top
    shoot(name, Vector(q), (520, 408), 1.10+TALL+(.16 if k == 'd' else .06 if k in 'bc' else 0), .47-TALL*.4-low+(.05 if k == 'd' else 0), .14 if k != 'f' else .04, yaw, height)
lit = None
for name in ONLY or ['rec']+[f'{k}{i:02d}' for k in 'abc' for i in range(16)]+['aB', 'bB', 'cB', 'd', 'f', 'e']:
    k = 'a' if name == 'rec' else name[0]
    if k != lit: light(k); lit = k; petrify() if k == 'e' else None
    if name == 'rec': Pose().show(); shoot('rec', c, (600, 600), 1.30+TALL, .50-TALL*.4, .05, 22, .9)
    else: picture(name)
print('DONE', who)
