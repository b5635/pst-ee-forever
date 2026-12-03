# SPDX-License-Identifier: GPL-2.0-or-later
"""Side by side of the hires_sprites.lua shots: python -I tools/hires/sprite_shots.py OUT.png [--at X,Y] [--size W,H] [--zoom K]
Rows walk, run, stand; left the engine's sprite, right the HD one. --at = centre in the shot (default: the middle)."""
import argparse, os
from PIL import Image

LOGS = r"C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\logs"
ap = argparse.ArgumentParser()
ap.add_argument("out"); ap.add_argument("--at"); ap.add_argument("--size", default="400,300"); ap.add_argument("--zoom", type=int, default=2)
a = ap.parse_args()
w, h = map(int, a.size.split(","))
rows = []
for n in ("walk", "run", "stand"):
  p = [os.path.join(LOGS, f"hds_{n}_{v}.bmp") for v in ("sd", "hd")]
  if all(map(os.path.exists, p)): rows.append([Image.open(x).convert("RGB") for x in p])
s = Image.new("RGB", (2 * w * a.zoom + 8, len(rows) * (h * a.zoom + 8)))
for j, r in enumerate(rows):
  for i, im in enumerate(r):
    x, y = map(int, a.at.split(",")) if a.at else (im.width // 2, im.height // 2)
    c = im.crop((x - w // 2, y - h // 2, x - w // 2 + w, y - h // 2 + h)).resize((w * a.zoom, h * a.zoom), Image.NEAREST)
    s.paste(c, (i * (w * a.zoom + 8), j * (h * a.zoom + 8)))
s.save(a.out)
