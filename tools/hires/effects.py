# SPDX-License-Identifier: GPL-2.0-or-later
"""Spell effects x4 with SeedVR2 as video, and the .HDS files the hires module draws ([hires] effects).

  D:\\hires\\venv\\Scripts\\python.exe -I tools/hires/effects.py run    [--spell NAME,..] [--only REGEX] [--server URL] [--model 7b|3b]
  ...                                                         build  [--spell ..] [--only ..] [--out DIR] [--force]
  ...                                                         status [--spell ..] [--only ..]
  ...                                                         sheet OUT.png BAM [--frames 0,5,..] [--models 7b,3b]

run: every BAM becomes clips of its cycles on black (an effect is light; that is how the art was rendered). One `run` per ComfyUI
server; they share the work through lock files, as sprites.py does. build writes <game>\\pst_forever\\assets\\hires\\effects\\<BAM>.HDS
(version 1, src/modules/hires/sprite_file.h). sheet: x1 | each model, for picking a recipe.
Unlike creatures the palette has no shadow entry: every index but 0 is the effect, and the engine draws all of them opaque.
"""
import argparse, os, re, sys, time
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
SCALE, MARGIN = P.SCALE, P.MARGIN
# What a spell draws (the trace of tests/ingame/lighting_spellfx.lua plus the spell's own number range).
CAST = ["A003INTR"]
SPELLS = {
  "magic_missile": CAST + ["SPMAGMIS", "S002DMML", "S002FWKS", "GRNDGLOW"],
  "spiritual_hammer": CAST + ["SP24SPHM"],
  "fire_and_ice": CAST + ["S056FRBL", "S056FTRL", "S056FEXP", "S056ICBL", "S056ICBM", "S056ITRL", "S056CKLL"],
}
SMOOTH = {"GRNDGLOW"}   # stippled light: blurred, not upscaled (the model would draw the dots)


def names(a):
  out = []
  for s in (a.spell.split(",") if a.spell else SPELLS):
    out += [n for n in SPELLS[s] if n not in out and (not a.only or re.search(a.only, n, re.I))]
  return out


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


def work_file(model, name, c): return os.path.join(WORK, model, f"{name}_{c:02d}.npz")


def run(a):
  os.makedirs(os.path.join(WORK, a.model), exist_ok=True)
  os.makedirs(os.path.join(P.WORK, "tmp"), exist_ok=True)
  comfy = U.Comfy(a.server)
  say = lambda m: print(f"{time.strftime('%H:%M:%S')} {m}", flush=True)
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
        up = P.infer(comfy, f"fx{a.model}_{n}_{c:02d}", [frame_cell(bam, i, cell) for i, _ in fr], a.model)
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
    fn = work_file(model, name, c)
    if not os.path.exists(fn): return None
    z = np.load(fn)
    if tuple(z["cell"]) != cell: raise RuntimeError(f"{fn}: cell {z['cell']}, expected {cell}")
    rgb = z["rgb"]
    for j, i in enumerate(z["frame"]): out[int(i)] = rgb[j]
  return out


def hd_frame(f, up, cell):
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
  return out, P.low_pass(out)


def build_one(job):
  name, dst, force, model = job
  bam, raw = S.load_bam(name)
  cell = cell_of(bam)
  files = [work_file(model, name, c) for c in range(len(clips(bam, cell)))] if name not in SMOOTH else [__file__]
  if not all(map(os.path.exists, files)): return name, "missing"
  if not force and os.path.exists(dst) and os.path.getmtime(dst) >= max(map(os.path.getmtime, files)): return name, ""
  hd = upscaled(name, bam, cell, model)
  frames = [hd_frame(f, hd[i], cell) + (None,) if i in hd else None for i, f in enumerate(bam.frames)]
  size = P.write_hds(dst, bam, raw, frames, False)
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


def status(a):
  for n in names(a):
    bam, _ = S.load_bam(n)
    cell = cell_of(bam)
    k = len(clips(bam, cell))
    done = k if n in SMOOTH else sum(os.path.exists(work_file(a.model, n, c)) for c in range(k))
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
    else: rows.append([hd[i] for i in pick])
  Image.fromarray(np.vstack([np.hstack(r) for r in rows])).save(a.args[0])


if __name__ == "__main__":
  ap = argparse.ArgumentParser()
  ap.add_argument("cmd", choices=["run", "build", "status", "sheet"])
  ap.add_argument("args", nargs="*")
  ap.add_argument("--spell", default="", help="comma list of " + ", ".join(SPELLS))
  ap.add_argument("--only", default="")
  ap.add_argument("--server", default="http://127.0.0.1:8188")
  ap.add_argument("--model", default="7b", choices=U.MODELS)
  ap.add_argument("--out", default=OUT)
  ap.add_argument("--force", action="store_true")
  ap.add_argument("--jobs", type=int, default=4)
  ap.add_argument("--frames", default="")
  ap.add_argument("--models", default="7b,3b")
  a = ap.parse_args()
  {"run": run, "build": build, "status": status, "sheet": sheet}[a.cmd](a)
