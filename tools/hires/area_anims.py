# SPDX-License-Identifier: GPL-2.0-or-later
"""Area animations x4 (fires, portals, machines, signs) with SeedVR2, and the .HDS files the hires module draws ([hires] animations).

  D:\\hires\\venv\\Scripts\\python.exe -I tools/hires/farm.py --kinds anims ...            upscales (all PCs) and builds
  D:\\hires\\venv\\Scripts\\python.exe -I tools/hires/area_anims.py list                    every BAM: where it stands, frames, size
  ...                                                              build  [--only REGEX] [--out DIR] [--force]
  ...                                                              motion [--only REGEX] [--force]     in-between maps, as effects.py motion
  ...                                                              sheet OUT.png BAM [--frames 0,5,..]  x1 in its map above x4

They are painted to fit the map around them, so the model sees every frame in its place on the x1 map (with the animations next to
it), and what is cut out fits the x4 map. A BAM used in several places is made where it stands first. Upscaled with
sprites.infer_each (one latent per frame). Files: <game>\\pst_forever\\assets\\hires\\anims\\<BAM>.HDS and .HDM, drawn like the effects:
the engine draws them the same way (one cell on the FX surface, then one blit).
"""
import argparse, os, re, struct, sys
from functools import lru_cache

os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402
from scipy import ndimage as ndi  # noqa: E402

import sprites as P  # noqa: E402
S = P.S
Image.MAX_IMAGE_PIXELS = None

WORK = r"D:\hires\work\anims"
MAPS = r"D:\hires\work"
OUT = os.path.join(os.path.dirname(P.OUT), "anims")
SCALE, MARGIN, PAD = P.SCALE, 2, 24
LEAVE = {"POSSHAD": "the Pillar's floor shadow: soft and dark, nothing to sharpen"}


@lru_cache(None)
def placed():
  """{BAM: [(WED, x, y, cycle), ...]}, in area order."""
  out, I = {}, S.ieres
  for n, e in sorted(I.load_key()):
    if e != "ARE": continue
    d = I.read(n, e)
    wed = d[8:16].split(b"\0")[0].decode("latin1").upper()
    c, o = struct.unpack_from("<II", d, 0xAC)
    for i in range(c):
      q = o + i * 76
      b = d[q + 0x28:q + 0x30].split(b"\0")[0].decode("latin1").upper()
      x, y = struct.unpack_from("<HH", d, q + 0x20)  # the height word moves nothing (drawn at y + height - height)
      if b: out.setdefault(b, []).append((wed, x, y, struct.unpack_from("<H", d, q + 0x30)[0]))
  return out


def names(only=""): return [n for n in sorted(placed()) if n not in LEAVE and (not only or re.search(only, n, re.I))]


@lru_cache(4)
def area(wed): return np.asarray(Image.open(os.path.join(MAPS, wed, f"{wed}-x1.png")).convert("RGB"))


@lru_cache(64)
def load(name): return S.load_bam(name)[0]


def cell_of(name):
  """(w, h, ax, ay): the piece of map the model sees, the animation's point at (ax, ay)."""
  bam, l, r, t, d = load(name), -9999, -9999, -9999, -9999
  for f in bam.frames:
    if not f.idx.any(): continue
    l, r, t, d = max(l, f.cx), max(r, f.w - f.cx), max(t, f.cy), max(d, f.h - f.cy)
  w, h = (max(96, -(-(a + b + 2 * PAD) // 16) * 16) for a, b in ((l, r), (t, d)))
  return w, h, l + (w - l - r) // 2, t + (h - t - d) // 2


def entries(name):
  bam = load(name)
  return list(dict.fromkeys(i for c in range(len(bam.cycles)) for i in bam.cycle_frames(c) if 0 <= i < len(bam.frames) and bam.frames[i].idx.any()))


def paste(img, mask, f, pal, x, y):
  """A BAM frame with its point at (x, y)."""
  ys, xs = np.nonzero(f.idx)
  c, (ys, xs) = f.idx[ys, xs], (ys + y - f.cy, xs + x - f.cx)
  k = (ys >= 0) & (xs >= 0) & (ys < mask.shape[0]) & (xs < mask.shape[1])
  img[ys[k], xs[k]] = pal[c[k]]
  mask[ys[k], xs[k]] = 1


def picture(name, i):
  """(x1 RGB of the piece of map with frame entry i in it, mask of everything animated)."""
  w, h, ax, ay = cell_of(name)
  wed, x, y, _ = placed()[name][0]
  m = area(wed)
  x0, y0 = x - ax, y - ay
  ys, xs = np.clip(np.arange(y0, y0 + h), 0, m.shape[0] - 1), np.clip(np.arange(x0, x0 + w), 0, m.shape[1] - 1)
  img, mask = m[np.ix_(ys, xs)].copy(), np.zeros((h, w), np.float32)
  k = entries(name).index(i)
  for n, l in placed().items():  # the pieces of one portal lie side by side
    for wd, px, py, cyc in l:
      if wd != wed or n == name or n in LEAVE or abs(px - x) > 600 or abs(py - y) > 600: continue
      b = load(n)
      fr = [j for j in b.cycle_frames(min(cyc, len(b.cycles) - 1)) if 0 <= j < len(b.frames)]
      if fr: paste(img, mask, b.frames[fr[k % len(fr)]], b.palette, px - x0, py - y0)
  bam = load(name)
  paste(img, mask, bam.frames[i], bam.palette, ax, ay)
  return img, mask


def clip_file(name, c): return os.path.join(WORK, f"{name}_{c:02d}.npz")


def clips(name):
  s, (w, h, _, _) = entries(name), cell_of(name)
  cap = P.clip_cap((w, h))
  ov, at, out = min(P.OVERLAP, cap // 3), 0, []
  while at < len(s):
    a = max(0, at - ov // 2) if at else 0
    b = min(len(s), a + cap)
    end = b if b == len(s) else b - ov // 2
    out.append([(s[k], at <= k < end) for k in range(a, b)])
    at = end
  return out


def jobs(name):
  w, h, _, _ = cell_of(name)
  return [(c, len(f) * w * h) for c, f in enumerate(clips(name))]


def make(comfy, name, c):
  cell, fr = cell_of(name), clips(name)[c]
  up = P.infer_each(comfy, f"an_{name}_{c:02d}", [picture(name, i)[0] for i, _ in fr])
  P.save_clip(clip_file(name, c), up, fr, cell)
  return f"{len(fr)} frames of {cell[0]}x{cell[1]}"


def upscaled(name, bam=None, cell=None):
  out = {}
  for c in range(len(clips(name))):
    if not os.path.exists(clip_file(name, c)): return None
    z = np.load(clip_file(name, c))
    if tuple(z["cell"]) != cell_of(name): raise RuntimeError(f"{name}: cell {z['cell']}, expected {cell_of(name)}")
    rgb = z["rgb"]
    for j, i in enumerate(z["frame"]): out[int(i)] = P.U.true_colours(rgb[j], picture(name, int(i))[0])
  if not P.steady_on(): return out
  bam, cell = load(name), cell_of(name)
  calm = P.Steady([bam.cycle_frames(c) for c in range(len(bam.cycles))], lambda i: picture(name, i)[0],
                  {i: (v, cell) for i, v in out.items()}, margin=None)
  return P.Pictures(calm)


def hd_frame(name, i, up):
  """(RGBA x4, low-pass x1) of one frame, MARGIN x1 px on every side. Outline = the x1 mask without its staircase; where the next
  animation goes on there is no edge. The low-pass is of the frame on its own, as the engine draws it: the shader divides by it,
  and with the neighbour in it the seam between two pieces came out dark."""
  f, (w, h, ax, ay) = load(name).frames[i], cell_of(name)
  soft = lambda m: np.clip(ndi.gaussian_filter(P.big(m.astype(np.float32)), 0.6 * SCALE) * 1.7 - 0.2, 0, 1)
  own = np.zeros((h, w), bool)
  own[ay - f.cy:ay - f.cy + f.h, ax - f.cx:ax - f.cx + f.w] = f.idx != 0
  every = picture(name, i)[1] > 0
  mine = own | (ndi.binary_dilation(own, iterations=MARGIN) & ~every)  # the glowing ones are see-through: drawn twice is a bright line
  cut = P.big(mine)
  cut[:, 1:] |= cut[:, :-1].copy()  # a texel over the seam on one side, or the two filtered edges leave a hairline
  cut[1:] |= cut[:-1].copy()
  alpha = soft(every) * cut
  y, x = ay - f.cy - MARGIN, ax - f.cx - MARGIN
  sl = (slice(y * SCALE, (y + f.h + 2 * MARGIN) * SCALE), slice(x * SCALE, (x + f.w + 2 * MARGIN) * SCALE))
  out, alone = (np.dstack([up[sl], np.round(a[sl] * 255).astype(np.uint8)]) for a in (alpha, P.big(own)))
  return out, P.low_pass(alone), None


def build_job(name, force=False, out=OUT):
  dst, files = os.path.join(out, f"{name}.HDS"), [clip_file(name, c) for c in range(len(clips(name)))]
  if not all(map(os.path.exists, files)): return name, "missing"
  if not force and os.path.exists(dst) and os.path.getmtime(dst) >= max(map(os.path.getmtime, files)): return name, ""
  os.makedirs(out, exist_ok=True)
  bam, raw = S.load_bam(name)
  hd = upscaled(name)
  size = P.write_hds(dst, bam, raw, (hd_frame(name, i, hd[i]) if i in hd else None for i in range(len(bam.frames))), False, MARGIN)
  return name, f"{name}: {len(hd)}/{len(bam.frames)} frames, {size / 1048576:.1f} MB"


if __name__ == "__main__":
  ap = argparse.ArgumentParser()
  ap.add_argument("cmd", choices=["list", "build", "motion", "sheet"])
  ap.add_argument("args", nargs="*")
  ap.add_argument("--only", default="")
  ap.add_argument("--out", default=OUT)
  ap.add_argument("--force", action="store_true")
  ap.add_argument("--frames", default="")
  a = ap.parse_args()
  if a.cmd == "list":
    for n in names(a.only): print(n, len(entries(n)), "frames", "%dx%d" % cell_of(n)[:2], len(placed()[n]), "times, first", placed()[n][0])
  elif a.cmd == "build":
    for n in names(a.only):
      msg = build_job(n, a.force, a.out)[1]
      if msg: print(f"{n}: not upscaled yet" if msg == "missing" else msg, flush=True)
  elif a.cmd == "motion":
    import effects as E
    E.motion_of(((n, load(n), cell_of(n), lambda n=n: upscaled(n)) for n in names(a.only)), a.out, MARGIN, a.force)
  else:
    n = a.args[1]
    e, hd = entries(n), upscaled(n)
    pick = [int(x) for x in a.frames.split(",")] if a.frames else [e[int(k)] for k in np.linspace(0, len(e) - 1, min(4, len(e)))]
    rows = [np.hstack([P.big(picture(n, i)[0]) for i in pick]), np.hstack([hd[i] for i in pick])]
    Image.fromarray(np.vstack(rows)).save(a.args[0])
