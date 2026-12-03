# SPDX-License-Identifier: GPL-2.0-or-later
"""Spell effects x4 with SeedVR2 as video, and the .HDS files the hires module draws ([hires] effects).

  D:\\hires\\venv\\Scripts\\python.exe -I tools/hires/effects.py run    [--spell NAME,..] [--only REGEX] [--server URL] [--model 7b|3b]
  ...                                                         build  [--spell ..] [--only ..] [--out DIR] [--force]
  ...                                                         motion [--spell ..] [--only ..] [--force]
  ...                                                         status [--spell ..] [--only ..]
  ...                                                         sheet OUT.png BAM [--frames 0,5,..] [--models 7b,3b]

run: every BAM becomes clips of its cycles on black (an effect is light; that is how the art was rendered). One `run` per ComfyUI
server; they share the work through lock files, as sprites.py does. build writes <game>\\pst_forever\\assets\\hires\\effects\\<BAM>.HDS
(version 1, src/modules/hires/sprite_file.h). motion (after run, on this PC's GPU): <BAM>.HDM, how the light moves from each picture
to the next ([smooth] effects, src/modules/hires/effect_motion.h), taken from FILM, the in-between model in ComfyUI.
sheet: x1 | each model, for picking a recipe.
Unlike creatures the palette has no shadow entry: every index but 0 is the effect, and the engine draws all of them opaque.
"""
import argparse, math, os, re, struct, sys, time, zlib
from concurrent.futures import ProcessPoolExecutor, as_completed

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402
from scipy import ndimage as ndi  # noqa: E402

import sprites as P  # noqa: E402
import batch as B  # noqa: E402
import upscale as U  # noqa: E402
S = P.S

WORK = r"D:\hires\work\effects"
OUT = os.path.join(os.path.dirname(P.OUT), "effects")
SCALE, MARGIN = P.SCALE, 8   # the glow outside the outline needs the room (8 = the most the loader takes)
# What a spell draws (the trace of tests/ingame/lighting_spellfx.lua plus the spell's own number range).
CAST = ["A003INTR"]
SPELLS = {
  "magic_missile": CAST + ["SPMAGMIS", "S002DMML", "S002FWKS", "GRNDGLOW"],
  "spiritual_hammer": CAST + ["SP24SPHM"],
  "fire_and_ice": CAST + ["S056FRBL", "S056FTRL", "S056FEXP", "S056ICBL", "S056ICBM", "S056ITRL", "S056CKLL"],
}
GHOST = 0.08            # drift of a clip's worst frame that sends its frames through one by one
RIM = 24 * SCALE
GLOW = 3.5 * SCALE      # sigma of the light that spills over the outline
STRENGTH = 1.0          # of that light
EDGE = 5 * SCALE        # depth over which a bright edge rises to full
SOLID = {"S056ITRL"}    # things, not light: their outline stays crisp (with the glow 0 rows of data/vfxglow.tsv)
SMOOTH = {"GRNDGLOW"}   # stippled light: blurred, not upscaled (the model would draw the dots)


def names(a):
  out = []
  for s in (a.spell.split(",") if a.spell else SPELLS):
    out += [n for n in SPELLS[s] if n not in out and (not a.only or re.search(a.only, n, re.I))]
  return out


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


def infer(comfy, tag, frames, mode):
  """mode: 7b / 3b = the clip as it is. The video model squeezes four frames into one, so a burst that changes fast ghosts
  (old sparks stay, new ones are missing). 7b-hold: every frame is held for four; 7b-still: every frame on its own."""
  model, _, how = mode.partition("-")
  if how == "still": return np.concatenate([P.infer(comfy, f"{tag}_{j:03d}", [f], model) for j, f in enumerate(frames)])
  if how == "hold": return P.infer(comfy, tag, [frames[0]] + [f for f in frames[1:] for _ in range(4)], model)[np.r_[0, 3:4 * len(frames) - 3:4]]
  return P.infer(comfy, tag, frames, model)


def work_file(model, name, c): return os.path.join(WORK, model, f"{name}_{c:02d}.npz")


def drift(x1, up):
  """How far an upscaled frame's light is from the x1 one's, both blurred over a pixel (0 = same, 1 = all of it)."""
  h, w = x1.shape[:2]
  g = lambda v: ndi.gaussian_filter(v, (P.BLUR, P.BLUR, 0))
  x = g(x1.astype(np.float32))
  return float(np.abs(g(up.astype(np.float32).reshape(h, SCALE, w, SCALE, 3).mean((1, 3))) - x).sum() / max(x.sum(), 1.0))


def clip_drift(fn, bam, cell):
  z = np.load(fn)
  rgb = z["rgb"]
  return max(drift(frame_cell(bam, int(i), cell), rgb[j]) for j, i in enumerate(z["frame"]))


def chosen(name, c, bam, cell):
  """The clip file auto uses: the video one, or, where that ghosts, the frames upscaled one by one. None = still to do."""
  video, still = work_file("7b", name, c), work_file("7b-still", name, c)
  if os.path.exists(still): return still
  return video if os.path.exists(video) and clip_drift(video, bam, cell) <= GHOST else None


def run(a):
  if a.model != "auto": return run_model(a)
  a.model = "7b"
  run_model(a)
  bad = []
  for n in names(a):
    if n in SMOOTH: continue
    bam, _ = S.load_bam(n)
    cell = cell_of(bam)
    bad += [(n, c) for c in range(len(clips(bam, cell))) if os.path.exists(work_file("7b", n, c)) and not chosen(n, c, bam, cell)]
  print(f"{len(bad)} clips ghost: their frames one by one", flush=True)
  a.model = "7b-still"
  run_model(a, bad)


def run_model(a, jobs=None):
  os.makedirs(os.path.join(WORK, a.model), exist_ok=True)
  os.makedirs(os.path.join(P.WORK, "tmp"), exist_ok=True)
  comfy = U.Comfy(a.server)
  say = lambda m: print(f"{time.strftime('%H:%M:%S')} {m}", flush=True)
  if jobs is None:
    jobs = []
    for n in names(a):
      if n in SMOOTH: continue
      bam, _ = S.load_bam(n)
      jobs += [(n, c) for c in range(len(clips(bam, cell_of(bam))))]
  say(f"{len(jobs)} clips for {a.server}, {a.model}")
  bad = {}
  while True:
    B.wait_for(comfy, say)
    worked = busy = 0
    for n, c in jobs:
      done = work_file(a.model, n, c)
      if os.path.exists(done) or bad.get((n, c), 0) >= 2: continue
      try: fd = os.open(done + ".lock", os.O_CREAT | os.O_EXCL | os.O_WRONLY)
      except FileExistsError:  # another worker has it (a lock left by a killed run: delete it)
        busy += 1
        continue
      os.close(fd)
      t0 = time.time()
      try:
        if os.path.exists(done): continue
        bam, _ = S.load_bam(n)
        cell = cell_of(bam)
        fr = clips(bam, cell)[c]
        up = infer(comfy, f"fx{a.model}_{n}_{c:02d}", [frame_cell(bam, i, cell) for i, _ in fr], a.model)
        if up.shape[1:] != (cell[1] * SCALE, cell[0] * SCALE, 3): raise RuntimeError(f"{n}: {up.shape}, cell {cell}")
        keep = [j for j, (_, k) in enumerate(fr) if k]
        np.savez_compressed(done + ".part.npz", rgb=up[keep], frame=np.array([fr[j][0] for j in keep]), cell=np.array(cell))
        os.replace(done + ".part.npz", done)
        worked += 1
        say(f"{n} clip {c}: {len(fr)} frames of {cell[0]}x{cell[1]} in {time.time() - t0:.0f} s")
      except Exception as e:
        lost = B.lost_server(e)
        if not lost: bad[n, c] = bad.get((n, c), 0) + 1
        say(f"{n} clip {c}: FAILED {str(e)[-400:]}")
        if lost: B.wait_for(comfy, say)
      finally:
        os.remove(done + ".lock")
    if not worked:
      if not busy: break
      time.sleep(20)
  say(f"run: done, failed {sorted(bad)}")


def upscaled(name, bam, cell, model):
  """{frame entry: RGB x4 cell}, None = a clip is missing."""
  out = {}
  if name in SMOOTH:
    for i, f in enumerate(bam.frames):
      if not f.idx.any(): continue
      x = np.repeat(np.repeat(frame_cell(bam, i, cell), SCALE, 0), SCALE, 1).astype(np.float32)
      out[i] = np.clip(ndi.gaussian_filter(x, (2.0 * SCALE, 2.0 * SCALE, 0)), 0, 255).astype(np.uint8)
    return out
  for c in range(len(clips(bam, cell))):
    fn = chosen(name, c, bam, cell) if model == "auto" else work_file(model, name, c)
    if not fn or not os.path.exists(fn): return None
    z = np.load(fn)
    if tuple(z["cell"]) != cell: raise RuntimeError(f"{fn}: cell {z['cell']}, expected {cell}")
    rgb = z["rgb"]
    for j, i in enumerate(z["frame"]): out[int(i)] = rgb[j]
  return out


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


def build_one(job):
  name, dst, force, model = job
  bam, raw = S.load_bam(name)
  cell = cell_of(bam)
  files = [__file__]
  if name not in SMOOTH:
    files = [chosen(name, c, bam, cell) if model == "auto" else work_file(model, name, c) for c in range(len(clips(bam, cell)))]
  if not all(f and os.path.exists(f) for f in files): return name, "missing"
  if not force and os.path.exists(dst) and os.path.getmtime(dst) >= max(map(os.path.getmtime, files)): return name, ""
  hd = upscaled(name, bam, cell, model)
  crisp, spill = solid(name), emits(name)
  frames = [hd_frame(f, hd[i], cell, crisp, spill) + (None,) if i in hd else None for i, f in enumerate(bam.frames)]
  size = P.write_hds(dst, bam, raw, frames, False, MARGIN)
  return name, f"{name}: {len(hd)}/{len(bam.frames)} frames, {size / 1048576:.1f} MB"


def build(a):
  os.makedirs(a.out, exist_ok=True)
  missing = 0
  with ProcessPoolExecutor(a.jobs) as ex:
    for f in as_completed([ex.submit(build_one, (n, os.path.join(a.out, f"{n}.HDS"), a.force, a.model)) for n in names(a)]):
      n, msg = f.result()
      missing += msg == "missing"
      if msg: print(f"{n}: not upscaled yet" if msg == "missing" else msg, flush=True)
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
  N = net = None
  for n in names(a):
    dst = os.path.join(a.out, f"{n}.HDM")
    if n in SMOOTH or (os.path.exists(dst) and not a.force): continue
    bam, raw = S.load_bam(n)
    cell = cell_of(bam)
    hd = upscaled(n, bam, cell, a.model)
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
      x0, y0 = (max(0, at - max(c) - MARGIN) for at, c in ((cell[2], [f.cx for f in fs]), (cell[3], [f.cy for f in fs])))
      x1 = min(cell[0], cell[2] + max(f.w - f.cx for f in fs) + MARGIN)
      y1 = min(cell[1], cell[3] + max(f.h - f.cy for f in fs) + MARGIN)
      lit = ndi.maximum_filter(np.maximum(small[i], small[j]).max(-1)[::2, ::2], 5)[y0:y1, x0:x1] > 12
      m = m[y0:y1, x0:x1]
      px = max(1.0, float(np.abs(m[lit]).max()) if lit.any() else 1.0)  # the dark around it moves anywhere: clipped
      scale = min(65535, math.ceil(px * 16))
      tex = np.clip(np.round(m / (scale / 16) * 127), -127, 127).astype(np.int16) + 128
      blobs.append((i, j, x0 - cell[2], y0 - cell[3], x1 - x0, y1 - y0, scale, zlib.compress(tex.astype(np.uint8).tobytes(), 6)))
    at, table = 16 + 24 * len(blobs), b""
    for b in blobs:
      table += struct.pack("<HHhhHHHHII", *b[:7], 0, at, len(b[7]))
      at += len(b[7])
    with open(dst + ".part", "wb") as f:
      f.write(struct.pack("<4sHHII", b"HDM1", 1, len(blobs), zlib.crc32(raw), 0) + table + b"".join(b[7] for b in blobs))
    os.replace(dst + ".part", dst)
    print(f"{n}: {len(blobs)} steps, {at / 1048576:.1f} MB, {time.time() - t0:.0f} s", flush=True)


def status(a):
  for n in names(a):
    bam, _ = S.load_bam(n)
    cell = cell_of(bam)
    k = len(clips(bam, cell))
    done = k if n in SMOOTH else sum(bool(chosen(n, c, bam, cell)) if a.model == "auto" else os.path.exists(work_file(a.model, n, c)) for c in range(k))
    print(f"{n}: {done}/{k} clips, {len(bam.frames)} frames, cell {cell[0]}x{cell[1]}")


def sheet(a):
  bam, _ = S.load_bam(a.args[1])
  cell = cell_of(bam)
  full = [i for i, f in enumerate(bam.frames) if f.idx.any()]
  pick = [int(x) for x in a.frames.split(",")] if a.frames else [full[int(k)] for k in np.linspace(0, len(full) - 1, 5)]
  rows = [[np.asarray(Image.fromarray(frame_cell(bam, i, cell)).resize((cell[0] * SCALE, cell[1] * SCALE), 0)) for i in pick]]
  for m in a.models.split(","):
    hd = upscaled(a.args[1], bam, cell, m)
    if hd is None: print(f"{m}: not there yet")
    else: rows.append([hd.get(i, np.zeros((cell[1] * SCALE, cell[0] * SCALE, 3), np.uint8)) for i in pick])
  Image.fromarray(np.vstack([np.hstack(r) for r in rows])).save(a.args[0])


if __name__ == "__main__":
  ap = argparse.ArgumentParser()
  ap.add_argument("cmd", choices=["run", "build", "motion", "status", "sheet"])
  ap.add_argument("args", nargs="*")
  ap.add_argument("--spell", default="", help="comma list of " + ", ".join(SPELLS))
  ap.add_argument("--only", default="")
  ap.add_argument("--server", default="http://127.0.0.1:8188")
  ap.add_argument("--model", default="auto", choices=["auto", "7b", "3b", "7b-hold", "7b-still"])
  ap.add_argument("--out", default=OUT)
  ap.add_argument("--force", action="store_true")
  ap.add_argument("--jobs", type=int, default=4)
  ap.add_argument("--frames", default="")
  ap.add_argument("--models", default="auto")
  a = ap.parse_args()
  {"run": run, "build": build, "motion": motion, "status": status, "sheet": sheet}[a.cmd](a)
