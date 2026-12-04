# SPDX-License-Identifier: GPL-2.0-or-later
"""Sheet of the tests/ingame/hires_weapon_colour.lua shots: python -I tools/hires/weapon_shots.py OUT.png [--box L,T,R,B] [--zoom K]
One row per weapon colour: three moments, each the engine's sprites | the HD ones (the same animation frame). --box in shares of the shot."""
import argparse, os
from PIL import Image

LOGS = r"C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\logs"
ap = argparse.ArgumentParser()
ap.add_argument("out"); ap.add_argument("--box", default="0.36,0.3,0.64,0.62"); ap.add_argument("--zoom", type=int, default=1)
a = ap.parse_args()
b, rows = list(map(float, a.box.split(","))), []
for n in (1, 2, 3):
  r = []
  for t, v in [(t, v) for t in (10, 14, 18) for v in ("sd", "hd")]:
    im = Image.open(os.path.join(LOGS, f"wcol_{n}_{t}_{v}.bmp")).convert("RGB")
    im = im.crop((int(b[0] * im.width), int(b[1] * im.height), int(b[2] * im.width), int(b[3] * im.height)))
    r.append(im.resize((im.width * a.zoom, im.height * a.zoom), Image.NEAREST))
  rows.append(r)
w, h = rows[0][0].size
o = Image.new("RGB", (6 * (w + 6), len(rows) * (h + 6)))
for i, r in enumerate(rows):
  for j, im in enumerate(r): o.paste(im, (j * (w + 6), i * (h + 6)))
o.save(a.out)
