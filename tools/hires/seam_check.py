# SPDX-License-Identifier: GPL-2.0-or-later
"""Look for visible stitch lines between the upscaled pieces of every finished area (reads done.json + the x4 master).

  python -I tools/hires/seam_check.py [--only AR0502,..] [--work D:\\hires\\work] [--top 12] [--crops DIR]

Each cut is measured in 256 px (x4) stretches, luma, two ways:
  jump = mean step across the cut / the median step across the lines 4..40 px beside it (1 = like any other line)
  tone = brightness change between the 24 px bands left and right of the cut, minus the same in the x1 picture
         (a piece that came out lighter or darker than its neighbour)
A stretch is flagged when the step is both large (> 8) and more than 2.5x its surroundings, or tone > 6.
--crops writes the --top worst stretches as PNGs (600 px, the cut in the middle), to judge by eye.
"""
import argparse, glob, json, os, sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import upscale  # noqa: E402

Image.MAX_IMAGE_PIXELS = None
SCALE, SEG, SIDE, BAND = 4, 256, 48, 24


def stretches(strip, strip_x1):
  """strip: luma, rows along the cut, 2*SIDE columns with the cut in the middle. -> [(row, step, ratio, tone)]"""
  out = []
  d = np.abs(np.diff(strip, axis=1))  # d[:, SIDE-1] = the step across the cut
  side = [SIDE - 1 + s * k for s in (-1, 1) for k in range(4, 41)]
  for r in range(0, strip.shape[0] - SEG + 1, SEG):
    step = d[r:r + SEG, SIDE - 1].mean()
    ref = np.median(d[r:r + SEG][:, side].mean(axis=0))
    def tone(s):
      return (s[r:r + SEG, SIDE:SIDE + BAND].mean() - s[r:r + SEG, SIDE - BAND:SIDE].mean())
    out.append((r, float(step), float(step / max(ref, 0.5)), float(tone(strip) - tone(strip_x1))))
  return out


def master_path(work, area):
  p = os.path.join(work, area, f"{area}-master-x4.png")
  return p if os.path.exists(p) else os.path.join(work, area, f"{area}-x4.png")  # the first builds (AR0302)


def check(area, work):
  rec = json.load(open(os.path.join(work, area, "done.json")))
  cols, rows = rec["grid"]
  if cols * rows == 1: return None
  master = Image.open(master_path(work, area)).convert("L")
  x1 = Image.open(os.path.join(work, area, f"{area}-x1.png")).convert("L")
  res = []
  for vertical, n, length in ((True, cols, x1.width), (False, rows, x1.height)):
    for c in upscale.bounds(length, n)[1:-1]:
      c4 = c * SCALE
      box = (c4 - SIDE, 0, c4 + SIDE, master.height) if vertical else (0, c4 - SIDE, master.width, c4 + SIDE)
      s = master.crop(box)
      o = x1.resize(s.size, Image.BICUBIC, box=tuple(v / SCALE for v in box))
      s, o = np.asarray(s, np.float32), np.asarray(o, np.float32)
      if not vertical: s, o = s.T, o.T
      for r, step, ratio, tone in stretches(s, o):
        x, y = (c4, r + SEG // 2) if vertical else (r + SEG // 2, c4)
        res.append({"area": area, "x": x, "y": y, "v": vertical, "step": step, "ratio": ratio, "tone": tone,
                    "bad": (step > 8 and ratio > 2.5) or abs(tone) > 6})
  return res


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("--only", default="")
  ap.add_argument("--work", default=r"D:\hires\work")
  ap.add_argument("--top", type=int, default=12)
  ap.add_argument("--crops", default="")
  a = ap.parse_args()
  every = []
  for f in sorted(glob.glob(os.path.join(a.work, "*", "done.json"))):
    area = os.path.basename(os.path.dirname(f))
    if a.only and area not in a.only.upper().split(","): continue
    r = check(area, a.work)
    if not r: continue
    every += r
    print(f"{area}: {len(r)} stretches, {sum(s['bad'] for s in r)} flagged, step ratio median "
          f"{np.median([s['ratio'] for s in r]):.2f} max {max(s['ratio'] for s in r):.2f}, "
          f"tone max {max(abs(s['tone']) for s in r):.1f}", flush=True)
  worst = sorted(every, key=lambda s: -max(s["ratio"] / 2.5 if s["step"] > 8 else 0, abs(s["tone"]) / 6))[:a.top]
  print(f"total: {len(every)} stretches, {sum(s['bad'] for s in every)} flagged; worst:")
  for i, s in enumerate(worst):
    print(f"  {i:2d} {s['area']} {'|' if s['v'] else '-'} x4 {s['x']},{s['y']} step {s['step']:.1f} "
          f"ratio {s['ratio']:.2f} tone {s['tone']:+.1f}")
    if a.crops:
      os.makedirs(a.crops, exist_ok=True)
      m = Image.open(master_path(a.work, s["area"]))
      m.crop((s["x"] - 300, s["y"] - 300, s["x"] + 300, s["y"] + 300)).convert("RGB").save(
        os.path.join(a.crops, f"{i:02d}_{s['area']}_{'v' if s['v'] else 'h'}.png"))
  return 0


if __name__ == "__main__":
  sys.exit(main())
