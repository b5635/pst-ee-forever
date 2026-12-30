# SPDX-License-Identifier: GPL-2.0-or-later
"""Spell effects x4 with SeedVR2, and the .HDS files the hires module draws ([hires] effects).

  D:\\hires\\venv\\Scripts\\python.exe -I tools/hires/farm.py --kinds effects ...    upscales (all PCs) and builds
  D:\\hires\\venv\\Scripts\\python.exe -I tools/hires/effects.py list   -> effect_bams.txt (after a mod added effects)
  ...                                                         build  [--spell NAME,..] [--only REGEX] [--out DIR] [--force]
  ...                                                         motion [--spell ..] [--only ..] [--force]
  ...                                                         status [--spell ..] [--only ..]
  ...                                                         sheet OUT.png BAM [--frames 0,5,..]

Without --spell: every BAM in effect_bams.txt. Every BAM becomes clips of its cycles on black (an effect is light; that is how
the art was rendered), upscaled like the creatures (sprites.infer_each: one latent per frame, or bursts ghost).
build writes <game>\\pst_forever\\assets\\hires\\effects\\<BAM>.HDS (version 1, src/modules/hires/sprite_file.h).
motion (after the upscaling, on this PC's GPU): <BAM>.HDM, how the light moves from each picture to the next ([smooth] effects,
src/modules/hires/effect_motion.h), taken from FILM, the in-between model in ComfyUI. sheet: x1 above x4.
Unlike creatures the palette has no shadow entry: every index but 0 is the effect, and the engine draws all of them opaque.
"""
import argparse, math, os, re, struct, sys, time, zlib
from concurrent.futures import ProcessPoolExecutor, as_completed

os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")  # else numpy reserves 1.5 GB per process
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402
from scipy import ndimage as ndi  # noqa: E402

sys.path.insert(0, os.path.dirname(HERE))
import packing  # noqa: E402
import sprites as P  # noqa: E402
S = P.S

WORK = r"D:\hires\work\effects\each"
OUT = os.path.join(os.path.dirname(P.OUT), "effects")
SCALE, MARGIN = P.SCALE, 8   # the glow outside the outline needs the room (8 = the most the loader takes)
# What a spell draws (the trace of tests/ingame/lighting_spellfx.lua plus the spell's own number range).
CAST = ["A003INTR"]
SPELLS = {
  "magic_missile": CAST + ["SPMAGMIS", "S002DMML", "S002FWKS", "GRNDGLOW"],
  "spiritual_hammer": CAST + ["SP24SPHM"],
  "fire_and_ice": CAST + ["S056FRBL", "S056FTRL", "S056FEXP", "S056ICBL", "S056ICBM", "S056ITRL", "S056CKLL"],
}
LIST = os.path.join(HERE, "effect_bams.txt")
# Named by the exe or by effect data but not something the world shows: cursors, counters, HUD markers, one-off screens.
NOT_WORLD = re.compile(r"^(CURS(2X|ARW|ICON|ORS?)|MOUSE|NUMBER2?|LOCATER|E001PAUS|FOGOWAR|IFIST|WMC|AMG|GDMBODY|PF|II\d|SP\d{3}$|SPL\d|TRAVEL|FIST)")
# Nothing names these in full (the exe puts some names together): the world art among the BAMs no data refers to. The rest of
# them (D001BLST, S055HEAD, ..) still has its green key colour painted in: leftovers the game never shows.
UNNAMED = ["S006OPWR", "S013FLSH", "S034GDAM", "S064CLOD", "SE11SMKY", "T_FBLD01", "T_FBLD03", "T_FBLD04", "T_FIRE01", "T_SMOKE",
           "NDMAROE", "T_FBLD02", "T_FDARTS", "FRBLYLLO"]  # these four are item pictures too
BIG = 90000             # x1 pixels of a BAM's biggest frame above which the file is x2: screen-filling light, x4 takes 100 ms to load
RIM = 24 * SCALE
GLOW = 3.5 * SCALE      # sigma of the light that spills over the outline
STRENGTH = 1.0          # of that light
EDGE = 5 * SCALE        # depth over which a bright edge rises to full
SOLID = {"S056ITRL"}    # things, not light: their outline stays crisp (with the glow 0 rows of data/vfxglow.tsv)
SMOOTH = {"GRNDGLOW"}   # stippled light: blurred, not upscaled (the model would draw the dots)


def load_bam(name):
  """S.load_bam, with the green key colour see-through in whatever entry it is (IGSPARK has a second one)."""
  bam, raw = S.load_bam(name)
  green = np.nonzero((bam.palette[1:] == (0, 255, 0)).all(1))[0] + 1
  for f in bam.frames if len(green) else (): f.idx[np.isin(f.idx, green)] = 0
  return bam, raw


def names(only="", spell=""):
  if spell: out = list(dict.fromkeys(n for s in spell.split(",") for n in SPELLS[s]))
  else:
    with open(LIST, encoding="utf-8") as f: rows = [l.split("\t") for l in f if l.strip() and l[0] != "#"]
    out = [x[0] for x in sorted(rows, key=lambda x: int(x[2]))]
  return [n for n in out if not only or re.search(only, n, re.I)]


def make_list(a):
  """effect_bams.txt: BAM, frames, x1 pixels of the biggest one, who names it."""
  import vfxscan as V
  I, key = S.ieres, S.ieres.load_key()
  cand, src, other = set(V.candidates(None)), {n: {"unnamed"} for n in UNNAMED}, set()
  res = lambda b: b.split(b"\0")[0].decode("latin1").upper()
  for m in re.finditer(rb"([A-Za-z0-9_#]{3,8})\x00", open(os.path.join(I.GAME, "Torment.exe"), "rb").read()):
    n = m.group(1).decode().upper()
    if n in cand: src.setdefault(n, set()).add("exe")
  for n, e in key:
    if e not in V.EMIT_DATA and e != "ARE": continue
    d = I.read(n, e)
    if not d: continue
    if e == "ARE":  # area animations have their own script (area_anims.py)
      c, o = struct.unpack_from("<II", d, 0xAC)
      other |= {res(d[o + i * 76 + 0x28:o + i * 76 + 0x30]) for i in range(c)}
      continue
    if e in ("ITM", "SPL"):  # icons
      other |= {res(d[o:o + 8]) for o in ((0x3A, 0x44, 0x58) if e == "ITM" else (0x3A,))}
    for t in V.TOKEN.findall(d):
      t = t.decode().upper()
      if t in cand: src.setdefault(t, set()).add(e)
  out = []
  for n in sorted(src):
    if (n in other and n not in UNNAMED) or NOT_WORLD.match(n): continue
    try: bam, _ = load_bam(n)
    except Exception: continue  # V2 (the interface), or missing
    px = [f.w * f.h for f in bam.frames if f.idx.any()]
    if px: out.append(f"{n}\t{len(px)}\t{max(px)}\t{'+'.join(sorted(src[n]))}\n")
  with open(LIST, "w", encoding="utf-8", newline="\n") as f:
    f.write("# SPDX-License-Identifier: GPL-2.0-or-later\n# Effect BAMs the game draws in the world, written by `effects.py list`.\n"
            "# BAM, frames, x1 pixels of the biggest one, what names it\n" + "".join(out))
  print(f"{len(out)} effect BAMs in {LIST}")


def solid(name):
  """Drawn as it is, no soft edge and no light of its own: SOLID and what the lighting module is told not to let glow."""
  with open(os.path.join(HERE, "..", "..", "data", "vfxglow.tsv"), encoding="utf-8") as f:
    rows = [l.split() for l in f if l.strip() and not l.startswith("#")]
  hit = [r[1] for r in rows if re.fullmatch(re.escape(r[0]).replace(r"\?", "."), name, re.I)]
  return name in SOLID or (bool(hit) and hit[0] == "0")


def emits(name):
  """Whether the lighting module counts the BAM as a light (tools/vfxscan.py leaves out smoke and shadows): only light spills."""
  fn = os.path.join(os.path.dirname(os.path.dirname(OUT)), "vfx", "vfxemit.txt")
  with open(fn, encoding="utf-8") as f: return name.upper() in {l.split()[0].upper() for l in f if l.strip() and l[0] != "#"}


def cell_of(bam):
  """(w, h, ax, ay) of the x1 cell every frame fits in; sides are multiples of 16 and at least 64."""
  l = r = t = d = 1
  for f in bam.frames:
    ys, xs = np.nonzero(f.idx)
    if not len(xs): continue
    l, r = max(l, f.cx - xs.min()), max(r, xs.max() + 1 - f.cx)
    t, d = max(t, f.cy - ys.min()), max(d, ys.max() + 1 - f.cy)
  w, h = (max(64, int(-(-(a + b + 8) // 16) * 16)) for a, b in ((l, r), (t, d)))
  return w, h, int(l + (w - l - r) // 2), int(t + (h - t - d) // 2)


def clips(bam, cell):
  """Lists of (frame entry, keep): one cycle per clip (other cycles are other pictures), long ones cut with overlap."""
  cap, seen, out = P.clip_cap(cell), set(), []
  for c in range(len(bam.cycles)):
    s = []
    for i in bam.cycle_frames(c):
      if 0 <= i < len(bam.frames) and i not in seen and bam.frames[i].idx.any():
        seen.add(i)
        s.append(i)
    ov, at = min(P.OVERLAP, cap // 3), 0
    while at < len(s):
      a = max(0, at - ov // 2) if at else 0
      b = min(len(s), a + cap)
      end = b if b == len(s) else b - ov // 2
      out.append([(s[k], at <= k < end) for k in range(a, b)])
      at = end
  return out


def put(f, cell, a, v):
  ys, xs = np.nonzero(f.idx)
  a[ys - f.cy + cell[3], xs - f.cx + cell[2]] = v[ys, xs]
  return a


def frame_cell(bam, i, cell):
  f = bam.frames[i]
  return put(f, cell, np.zeros((cell[1], cell[0], 3), np.uint8), bam.palette[f.idx])


def clip_file(name, c): return os.path.join(WORK, f"{name}_{c:02d}.npz")


def jobs(name):
  if name in SMOOTH: return []
  bam, _ = load_bam(name)
  cell = cell_of(bam)
  return [(c, len(f) * cell[0] * cell[1]) for c, f in enumerate(clips(bam, cell))]


def make(comfy, name, c):
  bam, _ = load_bam(name)
  cell = cell_of(bam)
  fr = clips(bam, cell)[c]
  up = P.infer_each(comfy, f"fx_{name}_{c:02d}", [frame_cell(bam, i, cell) for i, _ in fr])
  P.save_clip(clip_file(name, c), up, fr, cell)
  return f"{len(fr)} frames of {cell[0]}x{cell[1]}"


def upscaled(name, bam, cell):
  """{frame entry: RGB x4 cell}, None = a clip is missing."""
  out = {}
  if name in SMOOTH:
    for i, f in enumerate(bam.frames):
      if not f.idx.any(): continue
      x = np.repeat(np.repeat(frame_cell(bam, i, cell), SCALE, 0), SCALE, 1).astype(np.float32)
      out[i] = np.clip(ndi.gaussian_filter(x, (2.0 * SCALE, 2.0 * SCALE, 0)), 0, 255).astype(np.uint8)
    return out
  for c in range(len(clips(bam, cell))):
    fn = clip_file(name, c)
    if not os.path.exists(fn): return None
    z = np.load(fn)
    if tuple(z["cell"]) != cell: raise RuntimeError(f"{fn}: cell {z['cell']}, expected {cell}")
    rgb = z["rgb"]
    for j, i in enumerate(z["frame"]): out[int(i)] = P.U.true_colours(rgb[j], frame_cell(bam, int(i), cell))
  if not P.steady_on(): return out
  calm = P.Steady([bam.cycle_frames(c) for c in range(len(bam.cycles))], lambda i: frame_cell(bam, i, cell),
                  {i: (v, cell) for i, v in out.items()}, margin=None, fill=0)
  return P.Pictures(calm)


def soft_rim(rgb, alpha):
  """The old art cuts its glows off at a dim level (a ragged disc round a fireball): dim light fades out towards the outline,
  over up to RIM texels and at most half as deep as the patch is thick. Bright edges (flames, ice) stay as they are.
  Returns the new alpha. The colour must stay: the opacity comes from the brightness, so a dimmed colour is darker than
  the floor before it is transparent, and the glow gets a dark ring (S056ICBM)."""
  inside = alpha > 0.5
  depth = ndi.distance_transform_edt(inside)
  lab, n = ndi.label(inside)
  if not n: return alpha
  thick = np.concatenate([[1.0], ndi.maximum(depth, lab, range(1, n + 1))])[lab]
  x = np.clip(depth / np.clip(0.5 * thick, 1, RIM), 0, 1)
  top = ndi.gaussian_filter(rgb.max(-1).astype(np.float32), 4)  # not luma: pure red is a bright flame
  k = 1 - np.clip((top - 110) / 60, 0, 1)
  # A dim thin part on a thick one (the shaft between an arrow's glows) has no disc to fade: it would be gone altogether.
  # It is a line brighter than what is beside it that leaves the thick part; it stays whole, the stretch inside the glow too.
  r = int(2.5 * SCALE)
  far = ndi.distance_transform_edt(depth <= r)
  out = inside & (far > r + 3 * SCALE) & (thick > r)
  if out.any():
    v = ndi.gaussian_filter(np.where(inside, rgb.max(-1), 0).astype(np.float32), 1)
    line = inside & (v > 1.2 * ndi.grey_opening(v, size=(2 * r + 1, 2 * r + 1)) + 4)
    lab, n = ndi.label(line | out)
    hit = np.unique(lab[out])
    k = k * (1 - np.clip(ndi.gaussian_filter(ndi.binary_dilation(np.isin(lab, hit[hit > 0]), iterations=2).astype(np.float32), 1.5), 0, 1))
  return alpha * (1 - k * (1 - x * x * (3 - 2 * x)))


def glow_edge(rgb, alpha):
  """A bright edge ends in light instead of at a line: the art fades towards its outline over EDGE texels (thin parts keep their
  middle) into its own blurred light, which goes on past the outline. Further in the art stays as it is. The same file is
  drawn with a light blend (adds c * alpha) and the normal one (c at opacity mean(c) * alpha): the glow keeps the colour of the
  bright texels near it, so it is neither stronger than the art in the first nor darker than the floor in the second."""
  g = lambda v, s: ndi.gaussian_filter(v, (s, s, 0))
  inside = alpha > 0.5
  if not inside.any(): return rgb, alpha
  depth = ndi.distance_transform_edt(inside)
  thick = np.maximum(ndi.maximum_filter(depth, 2 * EDGE + 1), 1)  # of the part it is in: a thin spike on a big body is thin
  x = np.clip(depth / np.clip(0.6 * thick, 1, EDGE), 0, 1)
  f = (np.clip(alpha * 2, 0, 1) * (0.1 + 0.9 * x * x * (3 - 2 * x)))[..., None]
  c1, a1 = rgb.astype(np.float32) / 255, alpha[..., None].astype(np.float32)
  top = c1.max(-1, keepdims=True)
  w = a1 * top * top + 1e-5 * a1
  near = g(c1 * w, GLOW / 2) / np.maximum(g(w, GLOW / 2), 1e-7)
  far = g(c1 * w, GLOW) / np.maximum(g(w, GLOW), 1e-7)
  mix = np.clip(g(a1, GLOW / 2) * 4, 0, 1)
  c2 = near * mix + far * (1 - mix)
  h, wd = alpha.shape
  rim = np.minimum.outer(np.minimum(np.arange(h), np.arange(h)[::-1]), np.minimum(np.arange(wd), np.arange(wd)[::-1]))
  light = 0.6 * g(a1 * top, GLOW / 2) + 0.4 * g(a1 * top, GLOW)
  a2 = np.clip(STRENGTH * light / np.maximum(c2.max(-1, keepdims=True), 0.05), 0, 1) * np.clip(rim / (4 * SCALE), 0, 1)[..., None]
  a = a1 * f + a2 * (1 - f)
  c = (c1 * a1 * f + c2 * a2 * (1 - f)) / np.maximum(a, 1e-5)
  return np.clip(np.round(c * 255), 0, 255).astype(np.uint8), np.clip(a[..., 0], 0, 1)


def hd_frame(f, up, cell, crisp=False, spill=True):
  """One BAM frame -> (RGBA x4, low-pass x1), MARGIN x1 px on every side. The alpha is the x1 outline without its
  staircase; sparks of a pixel or two keep theirs (blurred, then raised)."""
  w, h, ax, ay = cell
  m = put(f, cell, np.zeros((h, w), np.float32), np.ones(f.idx.shape, np.float32))
  alpha = np.clip(ndi.gaussian_filter(P.big(m), 0.6 * SCALE) * 1.7 - 0.2, 0, 1)
  x0, y0 = ax - f.cx - MARGIN, ay - f.cy - MARGIN
  fw, fh = f.w + 2 * MARGIN, f.h + 2 * MARGIN
  out = np.zeros((fh * SCALE, fw * SCALE, 4), np.uint8)
  sx0, sy0, sx1, sy1 = max(x0, 0), max(y0, 0), min(x0 + fw, w), min(y0 + fh, h)
  if sx1 > sx0 and sy1 > sy0:
    dst = (slice((sy0 - y0) * SCALE, (sy1 - y0) * SCALE), slice((sx0 - x0) * SCALE, (sx1 - x0) * SCALE))
    src = (slice(sy0 * SCALE, sy1 * SCALE), slice(sx0 * SCALE, sx1 * SCALE))
    out[dst + (slice(0, 3),)] = up[src]
    out[dst + (3,)] = np.round(alpha[src] * 255)
  low = P.low_pass(out)  # before the rim is softened: the shader divides by it, so it must still match the x1 art
  if not crisp:
    a = soft_rim(out[..., :3], out[..., 3] / 255.0)
    if spill: out[..., :3], a = glow_edge(out[..., :3], a)
    out[..., 3] = np.round(a * 255)
  return out, low


def half(rgba):
  """x4 -> x2, colour weighted by opacity."""
  v = rgba.astype(np.float32).reshape(rgba.shape[0] // 2, 2, rgba.shape[1] // 2, 2, 4)
  a = v[..., 3:].mean((1, 3))
  c = np.where(a > 0, (v[..., :3] * v[..., 3:]).mean((1, 3)) / np.maximum(a, 1e-6), v[..., :3].mean((1, 3)))
  return np.round(np.concatenate([c, a], -1)).clip(0, 255).astype(np.uint8)


def build_one(job):
  name, dst, force = job
  bam, raw = load_bam(name)
  cell = cell_of(bam)
  files = [__file__] if name in SMOOTH else [clip_file(name, c) for c, _ in jobs(name)]
  if not all(os.path.exists(f) for f in files): return name, "missing"
  if not force and os.path.exists(dst) and os.path.getmtime(dst) >= max(map(os.path.getmtime, files)): return name, ""
  hd = upscaled(name, bam, cell)
  crisp, spill = solid(name), emits(name)
  big = max(f.w * f.h for f in bam.frames) > BIG
  done = (hd_frame(f, hd[i], cell, crisp, spill) if i in hd else None for i, f in enumerate(bam.frames))
  frames = [f and (half(f[0]) if big else f[0], f[1], None) for f in done]
  size = P.write_hds(dst, bam, raw, frames, False, MARGIN, SCALE // 2 if big else SCALE)
  return name, f"{name}: {len(hd)}/{len(bam.frames)} frames, {size / 1048576:.1f} MB"


def build_job(name, force=False): return build_one((name, os.path.join(OUT, f"{name}.HDS"), force))


def build(a):
  os.makedirs(a.out, exist_ok=True)
  missing = 0
  with ProcessPoolExecutor(a.jobs) as ex:
    for f in as_completed([ex.submit(build_one, (n, os.path.join(a.out, f"{n}.HDS"), a.force)) for n in names(a.only, a.spell)]):
      n, msg = f.result()
      missing += msg == "missing"
      if msg and msg != "missing": print(msg, flush=True)
  print(f"build: {missing} BAMs not upscaled yet")
  return missing


def film_net():
  """FILM's network, for the motion it works out between two pictures (its own in-between pictures are no better than warping
  with that motion: leave-one-out in docs/HIRES_PLAN.md)."""
  sys.path.insert(0, r"D:\hires\ComfyUI")
  keep, sys.argv = sys.argv, sys.argv[:1]  # ComfyUI reads the command line
  import comfy.utils
  from comfy_extras.frame_interpolation_models import film_net as N
  sys.argv = keep
  net = N.FILMNet()
  net.load_state_dict(comfy.utils.load_torch_file(r"D:\hires\ComfyUI\models\frame_interpolation\film_net_fp16.safetensors"))
  return N, net.float().cuda().eval()


def flow_between(N, net, a, b):
  """Two pictures x2 (RGB) -> per x1 pixel of the cell: the way to a's light at t = 1 and to b's at t = 0 (x1 px)."""
  import torch
  import torch.nn.functional as F
  h, w = a.shape[:2]
  t = [F.pad(torch.from_numpy(v.astype(np.float32) / 255).permute(2, 0, 1)[None].cuda(), (0, -w % 128, 0, -h % 128)) for v in (a, b)]
  with torch.no_grad():
    net._build_warp_grids(t[0].shape[2], t[0].shape[3], t[0].device)
    f0, f1 = (net.extract_features(v)[1] for v in t)
    to_b = N.flow_pyramid_synthesis(net.predict_flow(f0, f1, net.warp))[0]
    to_a = N.flow_pyramid_synthesis(net.predict_flow(f1, f0, net.warp))[0]
    m = F.avg_pool2d(torch.cat([to_a, to_b], 1), 2)[0] / 2
  return m.permute(1, 2, 0)[: h // 2, : w // 2].cpu().numpy()


def steps(bam, small):
  """Pairs of frame entries that follow each other. The last and the first of a cycle too, where that step is no bigger than the
  others (a loop); a burst ends."""
  out = set()
  diff = lambda i, j: float(np.abs(small[i].astype(int) - small[j]).sum())
  for c in range(len(bam.cycles)):
    s = [i for i in bam.cycle_frames(c)]
    p = [(i, j) for i, j in zip(s, s[1:]) if i != j and i in small and j in small]
    out.update(p)
    if len(p) > 2 and s[0] != s[-1] and s[0] in small and s[-1] in small and diff(s[-1], s[0]) <= 1.5 * max(diff(*q) for q in p):
      out.add((s[-1], s[0]))
  return sorted(out)


def motion(a):
  def todo():
    for n in names(a.only, a.spell):
      if n in SMOOTH: continue
      bam, _ = load_bam(n)
      yield n, bam, cell_of(bam), lambda: upscaled(n, bam, cell_of(bam))
  motion_of(todo(), a.out, MARGIN, a.force)


def motion_of(todo, out, margin, force):
  """<BAM>.HDM for every (name, bam, cell, a function that gives its x4 pictures) with an .HDS newer than it."""
  N = net = None
  for n, bam, cell, load in todo:
    dst, src = (os.path.join(out, f"{n}.{e}") for e in ("HDM", "HDS"))
    if not os.path.exists(src) or (os.path.exists(dst) and os.path.getmtime(dst) >= os.path.getmtime(src) and not force): continue
    hd, raw = load(), load_bam(n)[1]
    if hd is None:
      print(f"{n}: not upscaled yet")
      continue
    small = {i: np.asarray(Image.fromarray(v).resize((cell[0] * 2, cell[1] * 2), Image.BOX)) for i, v in hd.items()}
    pairs, blobs, t0 = steps(bam, small), [], time.time()
    if not pairs: continue
    if net is None: N, net = film_net()
    for i, j in pairs:
      m = flow_between(N, net, small[i], small[j])
      fs = [bam.frames[i], bam.frames[j]]
      x0, y0 = (max(0, at - max(c) - margin) for at, c in ((cell[2], [f.cx for f in fs]), (cell[3], [f.cy for f in fs])))
      x1 = min(cell[0], cell[2] + max(f.w - f.cx for f in fs) + margin)
      y1 = min(cell[1], cell[3] + max(f.h - f.cy for f in fs) + margin)
      lit = ndi.maximum_filter(np.maximum(small[i], small[j]).max(-1)[::2, ::2], 5)[y0:y1, x0:x1] > 12
      m = m[y0:y1, x0:x1]
      px = max(1.0, float(np.abs(m[lit]).max()) if lit.any() else 1.0)  # the dark around it moves anywhere: clipped
      scale = min(65535, math.ceil(px * 16))
      tex = np.clip(np.round(m / (scale / 16) * 127), -127, 127).astype(np.int16) + 128
      blobs.append((i, j, x0 - cell[2], y0 - cell[3], x1 - x0, y1 - y0, scale, packing.pack(tex.astype(np.uint8).tobytes())))
    at, table = 16 + 24 * len(blobs), b""
    for b in blobs:
      table += struct.pack("<HHhhHHHHII", *b[:7], 0, at, len(b[7]))
      at += len(b[7])
    with open(dst + ".part", "wb") as f:
      f.write(struct.pack("<4sHHII", b"HDM1", 1, len(blobs), zlib.crc32(raw), 0) + table + b"".join(b[7] for b in blobs))
    os.replace(dst + ".part", dst)
    print(f"{n}: {len(blobs)} steps, {at / 1048576:.1f} MB, {time.time() - t0:.0f} s", flush=True)


def status(a):
  for n in names(a.only, a.spell):
    j = jobs(n)
    print(f"{n}: {sum(os.path.exists(clip_file(n, c)) for c, _ in j)}/{len(j)} clips")


def sheet(a):
  bam, _ = load_bam(a.args[1])
  cell = cell_of(bam)
  full = [i for i, f in enumerate(bam.frames) if f.idx.any()]
  pick = [int(x) for x in a.frames.split(",")] if a.frames else [full[int(k)] for k in np.linspace(0, len(full) - 1, 5)]
  hd = upscaled(a.args[1], bam, cell)
  Image.fromarray(np.vstack([np.hstack([P.big(frame_cell(bam, i, cell)) for i in pick]), np.hstack([hd[i] for i in pick])])).save(a.args[0])


if __name__ == "__main__":
  ap = argparse.ArgumentParser()
  ap.add_argument("cmd", choices=["list", "build", "motion", "status", "sheet"])
  ap.add_argument("args", nargs="*")
  ap.add_argument("--spell", default="", help="comma list of " + ", ".join(SPELLS))
  ap.add_argument("--only", default="")
  ap.add_argument("--out", default=OUT)
  ap.add_argument("--force", action="store_true")
  ap.add_argument("--jobs", type=int, default=4)
  ap.add_argument("--frames", default="")
  a = ap.parse_args()
  {"list": make_list, "build": build, "motion": motion, "status": status, "sheet": sheet}[a.cmd](a)
