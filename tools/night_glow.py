# SPDX-License-Identifier: GPL-2.0-or-later
"""Doorways, windows and grilles that shine at night: data/nightglow.tsv -> <game>\\pst_forever\\assets\\lighting\\<WED>\\glow.bin.

  python -I tools/night_glow.py AREA [--art X1.png] [--game DIR] [--preview OUT.png]

A row is an outline round an opening in the area's art (area px) and a colour. Inside it only the dark pixels shine: those are the
opening, and the bars, frames and plants in front of it stay dark. So the art itself is never touched. The light is strongest at the
row's hot spot. A negative `dark` turns it round: the panes brighter than that shine (skylights), about half of them, as
if some rooms were empty. A soft halo is added round it. File: 32 byte header as height.bin (magic GLW1), then rgb, one texel per 2 area px, zstd.
"""
import argparse, os, struct, sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from scipy import ndimage

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import packing

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEXEL = 2


def rows(area, path=os.path.join(ROOT, "data", "nightglow.tsv")):
  for line in open(path, encoding="utf-8"):
    f = line.split("#")[0].split()
    if not f or f[0].upper() != area: continue
    r, g, b, strength, dark, hx, hy, reach = map(float, f[1:9])
    pts = [tuple(map(float, p.split(","))) for p in f[9:]]
    if len(pts) < 3: raise SystemExit(f"nightglow.tsv: fewer than 3 points: {line.strip()}")
    yield (r, g, b), strength, dark, (hx, hy), reach, pts


def glow(area, art):
  """Float rgb 0..1, one texel per TEXEL area px."""
  w, h = art.width // TEXEL, art.height // TEXEL
  small = np.asarray(art.convert("RGB").resize((w, h), Image.BOX), np.float32) / 255
  luma = small.max(axis=2)
  yy, xx = np.mgrid[0:h, 0:w].astype(np.float32) * TEXEL + TEXEL / 2
  out = np.zeros((h, w, 3), np.float32)
  for colour, strength, dark, (hx, hy), reach, pts in rows(area):
    m = Image.new("L", (w, h))
    ImageDraw.Draw(m).polygon([(x / TEXEL, y / TEXEL) for x, y in pts], fill=255)
    m = np.asarray(m.filter(ImageFilter.GaussianBlur(1.2)), np.float32) / 255
    if dark >= 0:
      opening = np.clip((dark - luma) / (dark * 0.5), 0, 1) * m
    else:
      panes, n = ndimage.label(ndimage.binary_opening((luma > -dark) & (m > 0.5), iterations=2))
      size = np.bincount(panes.ravel(), minlength=n + 1)
      lit = np.array([k > 0 and 40 <= size[k] <= 600 and (k * 2654435761 >> 7) % 100 < 50 for k in range(n + 1)])
      soft = Image.fromarray((lit[panes] * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(0.6))
      opening = np.asarray(soft, np.float32) / 255 * np.clip(luma * 1.6 - 0.1, 0.2, 1)  # the pane's own dirt shows
    d = np.hypot(xx - hx, (yy - hy)) / reach
    core = opening * strength * (0.06 + 0.94 * np.exp(-2.2 * d * d))
    halo = Image.fromarray((np.clip(core, 0, 1) * 255).astype(np.uint8))
    halo = np.asarray(halo.filter(ImageFilter.GaussianBlur(14)), np.float32) / 255 * 0.5
    lum = np.clip(core + halo, 0, 1)[..., None]
    light = lum ** np.array([1.0, 1.25, 1.6], np.float32) * np.array(colour, np.float32)  # hot in the middle, embers at the rim
    out = 1 - (1 - out) * (1 - np.clip(light, 0, 1))
  return out


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("area")
  ap.add_argument("--art")
  ap.add_argument("--game", default=packing.GAME)
  ap.add_argument("--preview")
  a = ap.parse_args()
  area = a.area.upper()
  art = Image.open(a.art or rf"D:\hires\work\{area}\{area}-x1.png").convert("RGB")
  g = glow(area, art)
  px = (np.clip(g, 0, 1) * 255 + 0.5).astype(np.uint8)
  if not px.any(): raise SystemExit(f"{area}: nothing shines (no rows in data/nightglow.tsv, or no dark pixels in them)")
  raw = b"GLW1" + struct.pack("<IIIIf8x", 1, px.shape[1], px.shape[0], TEXEL, 1.0) + px.tobytes()
  out = os.path.join(a.game, "pst_forever", "assets", "lighting", area, "glow.bin")
  with open(out, "wb") as f: f.write(packing.pack(raw))
  print(f"{out}: {os.path.getsize(out)} bytes, {np.count_nonzero(px.max(axis=2) > 8)} texels shine")
  if a.preview:
    night = np.asarray(art.resize((px.shape[1], px.shape[0]), Image.BOX), np.float32) / 255 * np.array([0.36, 0.40, 0.52])
    Image.fromarray(((1 - (1 - night) * (1 - g)) * 255).astype(np.uint8)).save(a.preview)


if __name__ == "__main__":
  main()
