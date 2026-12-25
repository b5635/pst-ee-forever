# SPDX-License-Identifier: GPL-2.0-or-later
"""What the rain goes by in an area (BuildSurface in src/modules/atmosphere/atmosphere_logic.cpp): its WED wall polygons over the
area picture, green = no baseline (a roof or the top of an arch), red = a wall with one, yellow = that baseline. A second picture,
OUT_h.png, shows the height map.

  python -I tools/rain_surface.py OUT.png AR0400 [--scale 0.4]
  python -I tools/rain_surface.py polys AR0400        the polygons: flags, box, how high
"""
import os, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)  # appended: tools/re.py would shadow the stdlib re
sys.path.append(os.path.join(HERE, "hires"))
import numpy as np
from PIL import Image, ImageDraw
import ieres, ie, packing

CELL = 4
WALL_LOW, ROOF, SHELTER = 6, 255, 90


def polygons(wed):
  d = ieres.read(wed, "WED")
  so = struct.unpack_from("<I", d, 0x14)[0]
  n, po, vo, _go, _lo = struct.unpack_from("<5I", d, so)
  out = []
  for i in range(n):
    first, cnt, flags, _h = struct.unpack_from("<IIBb", d, po + i * 18)
    out.append((flags, [struct.unpack_from("<2H", d, vo + 4 * (first + k)) for k in range(cnt)]))
  return out


def heights(wed):
  p = os.path.join(ieres.GAME, "pst_forever", "assets", "lighting", wed, "height.bin")
  d = packing.unpack(open(p, "rb").read())
  assert d[:4] == b"GLH1", d[:16]
  return d


def main(a):
  if a[0] == "polys":
    for f, v in polygons(a[1].upper()):
      if not v: continue
      xs, ys = [p[0] for p in v], [p[1] for p in v]
      print(f"{f:02X} n={len(v)} x {min(xs)}..{max(xs)} y {min(ys)}..{max(ys)} line {v[0]} {v[1]}")
    return
  out, wed = a[0], a[1].upper()
  scale = float(a[a.index("--scale") + 1]) if "--scale" in a else 0.4
  img = ie.render(wed)[0].convert("RGB")
  raw = heights(wed)
  _m, _v, w, hh, texel, unit = struct.unpack_from("<4sIIIIf", raw)
  h = np.frombuffer(raw, "<u2", offset=32, count=w * hh).reshape(hh, w) * unit
  print(wed, img.size, "heights", w, hh, texel, unit, "share under 6 px %.2f, over 90 %.2f" % ((h < 6).mean(), (h > 90).mean()))
  g = np.clip(h / 256.0, 0, 1) ** 0.5 * 255
  Image.fromarray(g.astype(np.uint8)).resize((int(img.width * scale), int(img.height * scale))).save(out.replace(".png", "_h.png"))
  o = Image.new("RGBA", img.size)
  dr = ImageDraw.Draw(o)
  for f, v in polygons(wed):
    if f & 2 or len(v) < 3: continue
    pts = v[2:] if f & 4 else v
    if len(pts) < 3: continue
    dr.polygon(pts, fill=(0, 255, 0, 110) if not f & 1 else (255, 0, 0, 90), outline=(255, 255, 255, 255))
    if f & 1: dr.line([v[0], v[1]], fill=(255, 255, 0, 255), width=5)
  img = Image.alpha_composite(img.convert("RGBA"), o).convert("RGB")
  img.resize((int(img.width * scale), int(img.height * scale)), Image.LANCZOS).save(out)


if __name__ == "__main__": main(sys.argv[1:])
