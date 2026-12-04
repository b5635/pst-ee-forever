# SPDX-License-Identifier: GPL-2.0-or-later
"""A look at every creature before a big sprite batch: one direction of two animations each, upscaled and cut out exactly
as tools/hires/sprites.py does it, as sheets of the old art over the new. Upscale: farm.py --kinds sample.

  D:\\hires\\venv\\Scripts\\python.exe -I tools/hires/sample.py list
  ...                                                        sheets OUTDIR [--only REGEX] [--per 6]
  ...                                                        check [--only REGEX]                  numbers: what looks odd, worst first
"""
import argparse, os, re, sys

os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")  # else numpy reserves 1.5 GB per process
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import numpy as np  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402

import sprites as P  # noqa: E402
S = P.S
WORK = r"D:\hires\work\sample\each"
WANT = (("walk", "stand", "stance", "run", "talk1"), ("attack1", "stance", "spell1", "gethit", "attack2", "stand"))
MAX = 13  # frames a clip
FLOOR = (70, 74, 82)  # not the brown the model saw: leftovers of that show


def creatures(only=""):
  """[(creature, [BAM, BAM])]"""
  by = {}
  for line in open(os.path.join(HERE, "..", "sprite_depth", "character_bams.txt"), encoding="utf-8"):
    if line[0] == "#" or "\t" not in line: continue
    name, src = line.rstrip("\n").split("\t")[:2]
    who, _, act = src.removeprefix("RESDATA ").rpartition(" ")
    by.setdefault(who or src, {}).setdefault(act.lower(), name)
  out = []
  for who, acts in sorted(by.items()):
    if only and not re.search(only, who, re.I): continue
    pick = []
    for want in WANT:
      b = next((acts[w] for w in want if w in acts and acts[w] not in pick), None)
      if b: pick.append(b)
    out.append((who, pick or list(acts.values())[:2]))
  return out


def frames_of(bam):
  """One direction: the first cycle with a picture, at most MAX of its frames."""
  for c in range(len(bam.cycles)):
    s = list(dict.fromkeys(i for i in bam.cycle_frames(c) if 0 <= i < len(bam.frames) and P.body(bam.frames[i].idx).any()))
    if s: return s[:MAX]
  return []


def names(only=""): return [n for _, l in creatures(only) for n in l]
def clip_file(n, c=0): return os.path.join(WORK, f"{n}.npz")
def build_job(n): return n, ""


def jobs(n):
  bam, _ = S.load_bam(n)
  cell = P.cell_of(bam)
  return [(0, len(frames_of(bam)) * cell[0] * cell[1])]


def make(comfy, n, c):
  bam, _ = S.load_bam(n)
  cell, fr = P.cell_of(bam), frames_of(bam)
  up = P.infer_each(comfy, f"s_{n}", [P.frame_cell(bam, i, cell) for i in fr])
  P.save_clip(clip_file(n), up, [(i, True) for i in fr], cell)
  return f"{len(fr)} frames of {cell[0]}x{cell[1]}"


def pictures(n, picks=(0, 0.5)):
  """[(old x4 RGB, new x4 RGB)] of some frames of the sample, on FLOOR, cut to the same box; None = not upscaled."""
  fn = clip_file(n)
  if not os.path.exists(fn): return None
  z, (bam, _) = np.load(fn), S.load_bam(n)
  cell, pal, reg = tuple(int(v) for v in z["cell"]), P.guide_palette(bam), P.used_regions(bam)
  out = []
  for p in picks:
    j = int(p * (len(z["frame"]) - 1) + 0.5)
    i = int(z["frame"][j])
    f, m = bam.frames[i], P.MARGIN
    rgba = P.hd_frame(f, z["rgb"][j], cell, pal, reg)[0].astype(np.float32)
    al = rgba[..., 3:] / 255
    new = rgba[..., :3] * al + np.array(FLOOR) * (1 - al)
    b = P.body(f.idx)
    old = np.where(b[..., None], pal[f.idx], np.array(FLOOR))
    old = np.pad(old, ((m, m), (m, m), (0, 0)), mode="edge")
    old[:m] = old[-m:] = FLOOR; old[:, :m] = old[:, -m:] = FLOOR
    out.append((P.big(old.astype(np.uint8)), np.round(new).astype(np.uint8)))
  return out


def sheets(a):
  os.makedirs(a.args[0], exist_ok=True)
  tiles = []
  for who, l in creatures(a.only):
    cols = []
    for n in l:
      for old, new in pictures(n) or []: cols.append(np.vstack([old, np.full((6, old.shape[1], 3), 255, np.uint8), new]))
    if not cols: continue
    h = max(c.shape[0] for c in cols) + 22
    im = Image.new("RGB", (sum(c.shape[1] + 6 for c in cols), h), FLOOR)
    x = 0
    for c in cols:
      im.paste(Image.fromarray(c), (x, 22)); x += c.shape[1] + 6
    ImageDraw.Draw(im).text((4, 4), f"{who}  {' '.join(l)}", fill=(255, 255, 0))
    tiles.append(im)
  page, y, x, rowh, k, W, H = None, 0, 0, 0, 0, 2000, 2000
  def flush():
    nonlocal page, k, x, y, rowh
    if page: page.save(os.path.join(a.args[0], f"sheet_{k:02d}.png")); k += 1
    page, x, y, rowh = None, 0, 0, 0
  for t in sorted(tiles, key=lambda t: t.size[1]):
    if x + t.size[0] > W and x: x, y, rowh = 0, y + rowh + 8, 0
    if page and y + t.size[1] > H: flush()
    if not page: page = Image.new("RGB", (max(W, t.size[0]), max(H, t.size[1])), (30, 30, 30))
    page.paste(t, (x, y)); x += t.size[0] + 8; rowh = max(rowh, t.size[1])
  flush()
  print(f"{len(tiles)} creatures on {k} sheets in {a.args[0]}")


def check(a):
  """Per BAM: how far the new art is from the old at x1 (colour), how much of the outline moved, leftover floor brown at the rim."""
  rows = []
  for who, l in creatures(a.only):
    for n in l:
      pics = pictures(n, (0, 0.25, 0.5, 0.75, 1))
      if not pics: print(f"{who} {n}: nothing"); continue
      r = []
      for old, new in pics:
        bx = lambda v: v.astype(np.float32).reshape(v.shape[0] // 4, 4, v.shape[1] // 4, 4, 3).mean((1, 3))
        o, w = bx(old), bx(new)
        m = np.abs(o - np.array(FLOOR)).max(-1) > 0
        d = np.abs(o - w).mean(-1)
        r.append((d[m].mean(), (np.abs(o[m] - w[m]).mean(0)).max(), (w[m] - o[m]).mean(), d[~m].mean()))
      r = np.array(r).mean(0)
      rows.append((r[0], f"{who:34} {n} diff {r[0]:5.1f} channel {r[1]:5.1f} brighter {r[2]:+5.1f} outside {r[3]:4.1f}"))
  for _, t in sorted(rows, reverse=True): print(t)


if __name__ == "__main__":
  ap = argparse.ArgumentParser()
  ap.add_argument("cmd", choices=["list", "sheets", "check"])
  ap.add_argument("args", nargs="*")
  ap.add_argument("--only", default="")
  a = ap.parse_args()
  if a.cmd == "list":
    for w, l in creatures(a.only): print(w, *l)
  else: {"sheets": sheets, "check": check}[a.cmd](a)
