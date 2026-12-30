# SPDX-License-Identifier: GPL-2.0-or-later
"""Pictures of tests/ingame/effects_front.lua: old | new for each effect, and how many pixels the map took from it.
  python -I tools/front_check.py [LOGS_DIR] [--out build/front.png]
The world runs on between the two shots, so 'none' (no effect) tells how much differs by itself."""
import argparse
import pathlib

from PIL import Image, ImageChops, ImageDraw

ap = argparse.ArgumentParser()
ap.add_argument("logs", nargs="?", default=r"C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\logs")
ap.add_argument("--out", default="build/front.png")
a = ap.parse_args()
rows = []
for who in ("Nameless", "Ignus"):
    for fx in ("none", "venom", "shock", "frost", "ward"):
        p = [pathlib.Path(a.logs) / f"front_{who}_{fx}_{w}.bmp" for w in ("off", "on")]
        if not all(q.exists() for q in p):
            continue
        im = [Image.open(q).convert("RGB") for q in p]
        w, h = im[0].size
        im = [i.crop((w // 2 - 110, h // 2 - 130, w // 2 + 110, h // 2 + 90)) for i in im]
        d = ImageChops.difference(*im).convert("L").point(lambda v: 255 if v > 24 else 0)
        rows.append((f"{who} {fx}", im, sum(v > 0 for v in d.getdata())))
        print(f"{rows[-1][0]}: {rows[-1][2]} px differ")
sheet = Image.new("RGB", (220 * 2 * 5, 236 * 2))
draw = ImageDraw.Draw(sheet)
for k, (name, im, n) in enumerate(rows):
    x, y = (k % 5) * 440, (k // 5) * 236
    draw.text((x + 4, y + 2), f"{name}: off | on, {n} px", fill="white")
    for j in (0, 1):
        sheet.paste(im[j], (x + 220 * j, y + 16))
sheet.save(a.out)
