# SPDX-License-Identifier: GPL-2.0-or-later
"""The shots of tests/ingame/fx_glow.lua, measured: python -I tools/hires/glow_check.py [--sheet OUT.png] [--limit R]
One line per frame and look: how much of the picture is burnt out (every channel over 235) and how bright its brightest tenth
is, next to the original's. Exit 1 when look 'mod' has more than R times the original's burnt pixels (plus a small allowance)."""
import argparse, glob, os, re, sys
import numpy as np
from PIL import Image, ImageDraw

LOGS = r"C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\logs"


def burnt(rgb): return int((rgb.min(-1) > 235).sum())


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("--dir", default=LOGS); ap.add_argument("--sheet"); ap.add_argument("--limit", type=float, default=1.3)
  ap.add_argument("--size", default="700x560", help="the middle of the view that is looked at"); ap.add_argument("--only", default="")
  a = ap.parse_args()
  w, h = map(int, a.size.split("x"))
  shots = {}
  for p in sorted(glob.glob(os.path.join(a.dir, "glow_*.bmp")), key=os.path.getmtime):
    res, n, look = re.match(r"glow_(\w+?)_(\d+)_(\w+)\.bmp", os.path.basename(p)).groups()
    if a.only and not re.search(a.only, res): continue
    im = Image.open(p).convert("RGB")
    x, y = (im.width - w) // 2, (im.height - h) // 2
    shots.setdefault((res, n), {})[look] = np.asarray(im.crop((x, y, x + w, y + h)))
  if not shots: sys.exit("no shots: run tests/ingame/fx_glow.lua first")
  bad = 0
  for (res, n), looks in shots.items():
    b0 = burnt(looks["original"])
    for look, v in looks.items():
      b = burnt(v)
      over = look == "mod" and b > a.limit * b0 + 0.002 * w * h
      bad += over
      print(f"{res} {n} {look:10} burnt {b:6d} px, brightest tenth {np.sort(v.mean(-1).ravel())[-w * h // 10:].mean():5.1f}" + ("  BLOWN OUT" if over else ""))
  if a.sheet:
    cols = max(len(v) for v in shots.values())
    s = Image.new("RGB", (cols * (w + 6), len(shots) * (h + 6)))
    for j, (k, looks) in enumerate(shots.items()):
      for i, (look, v) in enumerate(looks.items()):
        c = Image.fromarray(v)
        ImageDraw.Draw(c).text((6, 4), f"{k[0]} {k[1]} {look}", fill=(255, 255, 0))
        s.paste(c, (i * (w + 6), j * (h + 6)))
    s.save(a.sheet)
  return 1 if bad else 0


if __name__ == "__main__": sys.exit(main())
