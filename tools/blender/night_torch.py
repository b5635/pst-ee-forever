# SPDX-License-Identifier: GPL-2.0-or-later
"""The standing torch of Sigil's nights (tools/night_lamps.py packs it): modelled here, rendered as the game's areas were.

  blender -b --factory-startup --python tools/blender/night_torch.py -- OUTDIR [samples]

Writes torch.png (all of it, no shadow baked in) and torch_front.png (only what stands in front of the flames).
1 unit = 1 area px on the screen. The camera is the engine's: a circle on the floor is 3/4 as high as wide, so it looks down at 48.6 deg.
The foot is at 0,0,0, the flames start 62 px above it on the screen. Cell: 44 x 106 px, the foot 10 px above its lower edge.
Lit by its own fire and a little cold light from the sky.
"""
import math, os, random, sys

import bpy
from mathutils import Vector

args = sys.argv[sys.argv.index("--") + 1:]
OUT, SAMPLES = args[0], int(args[1]) if len(args) > 1 else 200
CELL_W, CELL_H, FOOT, SCALE = 44, 106, 10, 6
E = math.asin(0.75)
UP = Vector((0, math.sin(E), math.cos(E)))
TOP = 62 / math.cos(E)  # height of the flames' foot
random.seed(7)
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene


def metal(name, base, rust, share, rough, bump, scale):
  """Corroded metal: two colours in patches, pits, dark grime."""
  m = bpy.data.materials.new(name)
  m.use_nodes = True
  n, l = m.node_tree.nodes, m.node_tree.links
  b = n["Principled BSDF"]
  co = n.new("ShaderNodeTexCoord")
  def noise(sc, detail):
    t = n.new("ShaderNodeTexNoise")
    t.inputs["Scale"].default_value, t.inputs["Detail"].default_value, t.inputs["Roughness"].default_value = sc, detail, 0.7
    l.new(co.outputs["Object"], t.inputs["Vector"])
    return t.outputs["Fac"]
  def ramp(fac, stops):
    r = n.new("ShaderNodeValToRGB")
    while len(r.color_ramp.elements) < len(stops): r.color_ramp.elements.new(0.5)
    for e, (p, c) in zip(r.color_ramp.elements, stops): e.position, e.color = p, (*c, 1)
    l.new(fac, r.inputs["Fac"])
    return r.outputs["Color"]
  patches = ramp(noise(scale, 8), [(share - 0.06, base), (share + 0.05, rust)])
  grime = ramp(noise(scale * 3.1, 6), [(0.40, (0.05, 0.045, 0.04)), (0.56, (1, 1, 1))])
  mix = n.new("ShaderNodeMixRGB")
  mix.blend_type, mix.inputs["Fac"].default_value = "MULTIPLY", 0.95
  l.new(patches, mix.inputs["Color1"]); l.new(grime, mix.inputs["Color2"]); l.new(mix.outputs["Color"], b.inputs["Base Color"])
  l.new(ramp(noise(scale, 8), [(share - 0.06, (0.75,) * 3), (share + 0.05, (0.15,) * 3)]), b.inputs["Metallic"])
  b.inputs["Roughness"].default_value = rough
  bp = n.new("ShaderNodeBump")
  bp.inputs["Strength"].default_value, bp.inputs["Distance"].default_value = bump, 1.0
  l.new(noise(scale * 2.2, 10), bp.inputs["Height"]); l.new(bp.outputs["Normal"], b.inputs["Normal"])
  return m


STEEL = metal("steel", (0.22, 0.26, 0.29), (0.20, 0.085, 0.03), 0.52, 0.42, 1.0, 0.16)
RUST = metal("rust", (0.30, 0.13, 0.045), (0.13, 0.05, 0.02), 0.50, 0.65, 1.0, 0.22)
COPPER = metal("copper", (0.50, 0.23, 0.10), (0.10, 0.13, 0.11), 0.55, 0.40, 1.0, 0.18)
HORN = metal("horn", (0.36, 0.27, 0.17), (0.16, 0.085, 0.04), 0.50, 0.50, 0.8, 0.25)


def lathe(name, profile, mat, sides=28):
  """Turned part: profile = [(radius, z), ..]."""
  v, f = [], []
  for r, z in profile:
    for i in range(sides):
      a = 2 * math.pi * i / sides
      v.append((r * math.cos(a), r * math.sin(a), z))
  for k in range(len(profile) - 1):
    for i in range(sides):
      j = (i + 1) % sides
      f.append((k * sides + i, k * sides + j, (k + 1) * sides + j, (k + 1) * sides + i))
  me = bpy.data.meshes.new(name)
  me.from_pydata(v, [], f)
  o = bpy.data.objects.new(name, me)
  scene.collection.objects.link(o)
  me.materials.append(mat)
  for p in me.polygons: p.use_smooth = True
  bpy.context.view_layer.objects.active = o
  o.modifiers.new("edge", "EDGE_SPLIT").split_angle = math.radians(35)
  return o


def horn(name, pts, r0, mat, tip=0.04):
  """A tapering, bent spike through pts."""
  c = bpy.data.curves.new(name, "CURVE")
  c.dimensions, c.bevel_depth, c.bevel_resolution, c.resolution_u, c.use_fill_caps = "3D", r0, 5, 10, True
  s = c.splines.new("NURBS")
  s.points.add(len(pts) - 1)
  s.use_endpoint_u, s.order_u = True, 4
  for i, (p, q) in enumerate(zip(s.points, pts)):
    t = i / (len(pts) - 1)
    p.co, p.radius = (*q, 1), (1 - t) ** 0.8 * (1 - tip) + tip
  o = bpy.data.objects.new(name, c)
  scene.collection.objects.link(o)
  c.materials.append(mat)
  return o


def ring(a, r, z): return (r * math.cos(a), r * math.sin(a), z)


back, front = [], []
# foot: a stepped iron plate on three claws
lathe("plate", [(0, 0), (8.6, 0), (8.8, 1.6), (7.2, 3.0), (6.6, 3.2), (6.4, 5.4), (4.4, 7.0), (3.4, 11), (0, 11)], STEEL)
for i in range(4):
  a = math.radians(45 + 90 * i)
  horn("claw", [ring(a, 3.5, 10), ring(a, 8, 11), ring(a, 12.5, 7), ring(a, 14.2, 0.2)], 1.9, RUST)
# shaft: copper pipe with stacked collars, as the spires of the Hive
prof, z = [(2.5, 9)], 9
for k in range(5):
  h = (TOP - 24) / 5
  r = 2.7 - 0.12 * k
  prof += [(r, z), (r - 0.35, z + h - 4.6), (r + 1.5, z + h - 3.6), (r + 1.7, z + h - 2.0), (r + 0.6, z + h - 1.0), (r + 0.5, z + h)]
  z += h
lathe("shaft", prof, COPPER, 20)
# a thorn that winds round the shaft
turn = [ring(0.6 + 0.80 * k, 3.5 + 0.5 * math.sin(k * 1.7), 12 + k * (TOP - 34) / 11) for k in range(12)]
horn("thorn", turn, 0.95, RUST, 0.3)
# blades under the bowl
for i in range(4):
  a = math.radians(20 + 90 * i)
  horn("blade", [ring(a, 2, TOP - 25), ring(a, 7, TOP - 24), ring(a, 9.5, TOP - 18), ring(a, 8.5, TOP - 11)], 1.3, STEEL)
# bowl
bowl = [(1.8, TOP - 16), (3.2, TOP - 14), (4.4, TOP - 12), (7.6, TOP - 6), (9.6, TOP + 0.5), (10.8, TOP + 1.2), (10.9, TOP + 3.0), (9.7, TOP + 3.2), (8.6, TOP + 0.6), (5, TOP - 2.5), (0, TOP - 3)]
lathe("bowl", bowl, STEEL, 32)
for i in range(16):
  a = 2 * math.pi * (i + 0.5) / 16
  bpy.ops.mesh.primitive_uv_sphere_add(radius=0.62, location=ring(a, 11.0, TOP + 2.1), segments=8, ring_count=6)
  bpy.context.object.data.materials.append(COPPER)
# crown: horns that lean out and close over the fire
for i in range(6):
  a = math.radians(60 * i)
  k = 1.0 + (0.14 if i % 2 else -0.10)
  o = horn("crown", [ring(a, 8.5, TOP - 5), ring(a, 13.5, TOP - 1), ring(a, 15.8, TOP + 9 * k), ring(a, 13.5, TOP + 18 * k), ring(a - 0.12, 8.8, TOP + 26 * k)], 1.95, HORN)
  (front if math.sin(a) < -0.1 else back).append(o)
# coals
coal = bpy.data.materials.new("coal")
coal.use_nodes = True
cn, cl = coal.node_tree.nodes, coal.node_tree.links
t = cn.new("ShaderNodeTexNoise"); t.inputs["Scale"].default_value = 0.6
r = cn.new("ShaderNodeValToRGB")
r.color_ramp.elements[0].position, r.color_ramp.elements[0].color = 0.42, (0.01, 0.004, 0.002, 1)
r.color_ramp.elements[1].position, r.color_ramp.elements[1].color = 0.62, (1.0, 0.22, 0.03, 1)
co = cn.new("ShaderNodeTexCoord"); cl.new(co.outputs["Object"], t.inputs["Vector"]); cl.new(t.outputs["Fac"], r.inputs["Fac"])
cl.new(r.outputs["Color"], cn["Principled BSDF"].inputs["Emission Color"]); cn["Principled BSDF"].inputs["Emission Strength"].default_value = 3.0
cn["Principled BSDF"].inputs["Base Color"].default_value = (0.02, 0.015, 0.012, 1)
for i in range(26):
  a, q = random.uniform(0, 6.283), 7.2 * math.sqrt(random.random())
  bpy.ops.mesh.primitive_ico_sphere_add(radius=random.uniform(1.4, 2.4), location=ring(a, q, TOP - 1.2 + random.uniform(0, 1.4) - q * 0.05), subdivisions=1,
                                        rotation=(random.random() * 3, random.random() * 3, 0))
  bpy.context.object.data.materials.append(coal)


def light(kind, loc, energy, colour, size):
  d = bpy.data.lights.new("l", kind)
  d.energy, d.color = energy, colour
  if kind == "SUN": d.angle = size
  else: d.shadow_soft_size = size
  o = bpy.data.objects.new("l", d)
  o.location = loc
  scene.collection.objects.link(o)
  return o


light("POINT", (0, 0, TOP + 15), 17000, (1.0, 0.50, 0.17), 4.5)
light("POINT", (-9, -34, TOP + 26), 30000, (1.0, 0.55, 0.22), 9)   # the fire's light thrown back by the floor and walls in front
sky = light("SUN", (0, 0, 0), 0.8, (0.60, 0.70, 1.0), 0.1)
sky.rotation_euler = (math.radians(38), math.radians(-42), 0)
w = bpy.data.worlds.new("w"); scene.world = w
w.use_nodes = True
w.node_tree.nodes["Background"].inputs[0].default_value = (0.05, 0.06, 0.09, 1)

cam = bpy.data.cameras.new("cam")
cam.type, cam.ortho_scale, cam.clip_end = "ORTHO", CELL_H, 2000
co = bpy.data.objects.new("cam", cam)
co.rotation_euler = (math.pi / 2 - E, 0, 0)
co.location = UP * (CELL_H / 2 - FOOT) + Vector((0, -math.cos(E), math.sin(E))) * 500
scene.collection.objects.link(co)
scene.camera = co
scene.render.engine = "CYCLES"
scene.cycles.device = "CPU"
scene.cycles.samples, scene.cycles.use_denoising = SAMPLES, False
scene.cycles.sample_clamp_indirect = 4
scene.render.threads_mode, scene.render.threads = "FIXED", 8
scene.render.film_transparent = True
scene.render.resolution_x, scene.render.resolution_y, scene.render.resolution_percentage = CELL_W * SCALE, CELL_H * SCALE, 100
scene.view_settings.view_transform = "Standard"
scene.render.image_settings.file_format, scene.render.image_settings.color_mode = "PNG", "RGBA"


def render(name):
  scene.render.filepath = os.path.join(OUT, name)
  bpy.ops.render.render(write_still=True)


render("torch.png")
for o in scene.objects:
  if o.type in ("MESH", "CURVE") and o not in front: o.visible_camera = False
render("torch_front.png")
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, "torch.blend"))
