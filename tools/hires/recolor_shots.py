# SPDX-License-Identifier: GPL-2.0-or-later
"""Sheet of the tests/ingame/hires_recolor.lua shots: python -I tools/hires/recolor_shots.py OUT.png [--box L,T,R,B] [--zoom K]
Standing, walking, walking towards the camera: the engine's sprites above the HD ones (a tick apart). --box in shares of the shot. Whether the colours
are right to the number: tools/hires/recolor_sim.py (no animation between its two pictures)."""
import argparse, os
from PIL import Image

LOGS = r"C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\logs"
ap = argparse.ArgumentParser()
ap.add_argument("out"); ap.add_argument("--box", default="0.27,0.5,0.7,0.72"); ap.add_argument("--zoom", type=int, default=1)
a = ap.parse_args()
b, rows = list(map(float, a.box.split(","))), []
for n in ("stand", "walk", "front"):
  for v in ("sd", "hd"):
    im = Image.open(os.path.join(LOGS, f"hds_{n}_{v}.bmp")).convert("RGB")
    im = im.crop((int(b[0] * im.width), int(b[1] * im.height), int(b[2] * im.width), int(b[3] * im.height)))
    rows.append(im.resize((im.width * a.zoom, im.height * a.zoom), Image.NEAREST))
o = Image.new("RGB", (rows[0].width, sum(r.height + 6 for r in rows)))
for i, r in enumerate(rows): o.paste(r, (0, i * (r.height + 6)))
o.save(a.out)
