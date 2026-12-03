# SPDX-License-Identifier: GPL-2.0-or-later
"""Contact sheet of the hires_effects.lua shots: python -I tools/hires/effect_shots.py OUT.png [--only RES] [--when night|day]
[--ticks 30,40,..] [--box L,T,R,B] [--zoom K]. One row per tick: the engine's effect left, the HD one right."""
import argparse, glob, os, re
from PIL import Image, ImageDraw

LOGS = r"C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\logs"
ap = argparse.ArgumentParser()
ap.add_argument("out"); ap.add_argument("--only", default=""); ap.add_argument("--when", default=""); ap.add_argument("--ticks", default="")
ap.add_argument("--box", help="shot pixels; default: the middle 700x500"); ap.add_argument("--zoom", type=float, default=1)
a = ap.parse_args()
rows = []
for hd in sorted(glob.glob(os.path.join(LOGS, "hfx_*_hd.bmp"))):
  res, when, tick = re.match(r"hfx_(\w+?)_(night|day)_(\d+)_hd", os.path.basename(hd)).groups()
  sd = hd.replace("_hd.bmp", "_sd.bmp")
  if (a.only and res != a.only) or (a.when and when != a.when) or (a.ticks and int(tick) not in map(int, a.ticks.split(","))): continue
  if not os.path.exists(sd): continue
  ims = [Image.open(p).convert("RGB") for p in (sd, hd)]
  w, h = ims[0].size
  box = tuple(map(int, a.box.split(","))) if a.box else (w // 2 - 350, h // 2 - 250, w // 2 + 350, h // 2 + 250)
  cut = [i.crop(box) for i in ims]
  cut = [c.resize((int(c.width * a.zoom), int(c.height * a.zoom)), Image.NEAREST) for c in cut]
  ImageDraw.Draw(cut[0]).text((6, 4), f"{res} {when} {tick}", fill=(255, 255, 0))
  rows.append(cut)
if not rows: raise SystemExit("no shots")
cw, ch = rows[0][0].size
s = Image.new("RGB", (2 * cw + 8, len(rows) * (ch + 8)))
for j, r in enumerate(rows):
  for i, c in enumerate(r): s.paste(c, (i * (cw + 8), j * (ch + 8)))
s.save(a.out)
