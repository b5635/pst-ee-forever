# SPDX-License-Identifier: GPL-2.0-or-later
"""The main menu's title with FOREVER under TORMENT ([menu] title).

    python -I tools/make_menu_title.py [--preview OUT.png]

The menu background is STARTBG.MOS (3840x2160, blocks of MOS0628..0636.PVRZ). This takes the game's own picture, fills the
"Enhanced Edition" ornament with metal from the same plate, and lays FOREVER over it with TORMENT's violet glow and shadow. Only
the changed rectangle (RECT) goes onto a page of ours: the new STARTBG.MOS points at the game's own pages for everything else.

  graphics/forever_title.png   the letters, x4 (an image model's edit of the menu picture, upscaled with SeedVR2 7B)
  data/menu/STARTBG.MOS, MOS9500.PVRZ   deployed to pst_forever/assets/menu, an engine override folder
"""
import argparse, io, os, struct, sys, zlib

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "hires"))
import mos  # noqa: E402

import numpy as np  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402
from scipy import ndimage as ndi  # noqa: E402

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
OUT = os.path.join(ROOT, "data", "menu")
ART = os.path.join(ROOT, "graphics", "forever_title.png")
PAGE = 9500                     # MOS9500.PVRZ: the game ends at MOS1072, the HD portraits start at MOS9600
PAD = 4                         # the engine filters linearly: a border of the neighbouring pixels
RECT = (1440, 432, 2576, 704)   # what changes, 4K picture px
EDIT = 3840 / 1672              # the edited picture was 1672 px wide, its letters sit at (608, 176) in it
AT = ((608 - 7.5) * EDIT, (176 + 1.0) * EDIT)  # 7.5 px left: centred under the game's own TORMENT
# The ornament and its shadow, and plate without letters, rivets or rim to fill it from (4K picture px)
HOLE = [(1596, 496), (1780, 492), (1790, 484), (1850, 487), (1960, 504), (2040, 494), (2126, 484), (2140, 500), (2330, 482), (2334, 520),
        (2280, 580), (2080, 606), (2030, 640), (1985, 648), (1958, 662), (1930, 648), (1870, 636), (1840, 602), (1690, 590), (1620, 540)]
METAL = [[(1180, 468), (1560, 480), (1588, 560), (1660, 606), (1640, 622), (1560, 628), (1545, 585), (1480, 585), (1440, 610), (1350, 608),
          (1335, 570), (1250, 580), (1235, 555), (1180, 540)],
         [(2345, 490), (2700, 480), (2690, 560), (2600, 560), (2580, 605), (2440, 618), (2395, 580), (2325, 580), (2300, 600), (2180, 605)]]


def polygon(size, pts):
  im = Image.new("L", size)
  for p in pts: ImageDraw.Draw(im).polygon(p, fill=255)
  return np.asarray(im) > 0


def fill_metal(rgb, hole, metal, size=56, lap=20):
  """Fills the hole with overlapping pieces of the metal: of 600 random pieces the one that fits best what is there already."""
  rng = np.random.default_rng(7)
  out, known = rgb.copy(), ~hole
  fits = ndi.minimum_filter(metal, size)  # centre of a piece that is metal all over
  cy, cx = np.nonzero(fits)
  ramp = np.minimum(np.arange(1, size + 1), np.arange(size, 0, -1)) / lap
  ramp = np.minimum(1, np.outer(np.minimum(ramp, 1), np.minimum(ramp, 1)))[..., None]
  ys, xs = np.nonzero(hole)
  for y in range(ys.min() - lap, ys.max() + 1, size - lap):
    for x in range(xs.min() - lap, xs.max() + 1, size - lap):
      s = np.s_[y:y + size, x:x + size]
      todo = hole[s] & ~known[s]
      if not todo.any(): continue
      here = known[s]
      best = None
      for k in rng.integers(0, len(cy), 600):
        a, b = cy[k] - size // 2, cx[k] - size // 2
        p = rgb[a:a + size, b:b + size]
        if p.shape[:2] != (size, size): continue
        e = np.abs(p - out[s])[here].mean() if here.any() else 0
        if best is None or e < best[0]: best = (e, p)
      w = np.where(here[..., None], ramp, 1.0)  # fades in over what is there, all of it where nothing is
      w = np.where(hole[s][..., None], w, 0)
      out[s] = out[s] * (1 - w) + best[1] * w
      known[s] = True
  soft = ndi.gaussian_filter(hole.astype(np.float32), 3)[..., None]  # the hole's own outline
  soft = np.clip(soft * 2, 0, 1) * hole[..., None]
  return rgb * (1 - soft) + out * soft


def letters():
  """(RGB, alpha 0..1) of FOREVER, x4: the burning orange, cut from the plate behind it."""
  a = np.asarray(Image.open(ART).convert("RGB")).astype(np.float32)
  r, g, b = a[..., 0], a[..., 1], a[..., 2]
  m = (r > 140) & (r - g > 62) & (r - b > 50)
  # stray scratches beside the V, and the plate's rim above the tail
  m &= ~polygon(m.shape[::-1], [[(1252, 345), (1262, 328), (1372, 322), (1372, 372), (1500, 425), (1500, 434), (1420, 443), (1350, 438),
                                 (1290, 416), (1254, 380)]])
  lab, n = ndi.label(m, np.ones((3, 3)))
  ids = np.arange(1, n + 1)
  area = ndi.sum_labels(m, lab, ids)
  mid = np.array(ndi.center_of_mass(m, lab, ids))
  m = np.isin(lab, ids[(area > 5000) & (mid[:, 0] > 150)])  # TORMENT's own feet stick in from above
  m = ndi.binary_closing(np.pad(m, 8), iterations=3)[8:-8, 8:-8]
  holes, n = ndi.label(~m)
  size = ndi.sum_labels(~m, holes, np.arange(1, n + 1))
  m |= np.isin(holes, 1 + np.flatnonzero(size < 500))  # the burnt pits belong to the letter
  alpha = np.clip((ndi.gaussian_filter(m.astype(np.float32), 1.6) - 0.5) * 2.2 + 0.5, 0, 1)
  iy, ix = ndi.distance_transform_edt(~ndi.binary_erosion(m, iterations=2), return_distances=False, return_indices=True)
  return np.where(m[..., None], a, a[iy, ix]), alpha


def place(img, size):
  """The x4 picture into the 4K one: average of the texels each pixel covers, then the exact spot."""
  k = 4 / EDIT
  out = []
  yy, xx = np.mgrid[:size[1], :size[0]].astype(np.float32)
  at = [(yy + 0.5 - AT[1]) * k - 0.5, (xx + 0.5 - AT[0]) * k - 0.5]
  for c in np.atleast_3d(img).transpose(2, 0, 1):
    out.append(ndi.map_coordinates(ndi.gaussian_filter(c, 0.45), at, order=1, mode="constant"))
  return np.stack(out, -1)


def title():
  """(the game's picture, ours), RGBA."""
  old = mos.mos("STARTBG")
  full = np.asarray(old).astype(np.float32)
  rgb = fill_metal(full[..., :3], polygon(old.size, [HOLE]), polygon(old.size, METAL))
  x0, y0, x1, y1 = RECT
  col, al = letters()
  a = place(al, old.size)
  c = place(col * al[..., None], old.size) / np.maximum(a, 1e-3)
  g = lambda v, s: ndi.gaussian_filter(v, (s, s, 0))
  shadow = np.clip(g(np.roll(a, (12, 14), (0, 1)), 11) * 1.25, 0, 0.72)
  rgb = rgb * (1 - shadow)
  # TORMENT's letters have a tight violet edge that fades out over a letter stroke's width
  wide = ndi.grey_dilation(a, (7, 7, 1))
  glow = np.clip(g(wide, 2.5) * 0.5 + g(wide, 7.0) * 0.42, 0, 0.8)
  rgb = rgb * (1 - glow) + np.array([84, 68, 204], np.float32) * glow
  rim = np.clip(g(ndi.grey_dilation(a, (3, 3, 1)), 0.8), 0, 1) * 0.75
  rgb = rgb * (1 - rim) + np.array([40, 14, 34], np.float32) * rim
  c = np.clip(c + 0.9 * (c - g(c, 3)), 0, 255)  # the pits as deep as TORMENT's
  dark = np.clip((130 - c.max(-1, keepdims=True)) / 70, 0, 1)  # and black, not violet
  c = c * (1 - dark) + c.mean(-1, keepdims=True) * np.array([0.75, 0.4, 0.35], np.float32) * dark
  lee = np.clip(a - np.roll(a, (-3, -3), (0, 1)), 0, 1)  # and its dark edge on the side away from the light
  lit = np.clip(a - np.roll(a, (2, 2), (0, 1)), 0, 1)
  c = c * (1 - 0.75 * lee) + (np.array([250, 150, 60], np.float32) - c) * 0.35 * lit
  rgb = rgb * (1 - a) + c * a
  # TORMENT stays in front: its own orange and the violet at its feet
  f = full[..., :3]
  own = (f[..., 0] > 120) & (f[..., 0] - f[..., 1] > 50)
  own[500:] = False
  own = np.clip(ndi.gaussian_filter(own.astype(np.float32), 1.2) * 1.5, 0, 1)[..., None]
  rgb = rgb * (1 - own) + f * own
  edge = np.zeros(a.shape[:2], np.float32)  # nothing ends at the rectangle's edge
  edge[y0 + 8:y1 - 8, x0 + 8:x1 - 8] = 1
  edge = ndi.uniform_filter(edge, 15)[..., None]
  new = full.copy()
  new[y0:y1, x0:x1, :3] = (f * (1 - edge) + rgb * edge)[y0:y1, x0:x1]
  return old, Image.fromarray(np.clip(np.round(new), 0, 255).astype(np.uint8))


def cut(blocks, rect):
  """The blocks (page, sx, sy, w, h, dx, dy) without the part inside rect."""
  x0, y0, x1, y1 = rect
  out = []
  for p, sx, sy, w, h, dx, dy in blocks:
    l, t, r, b = max(dx, x0), max(dy, y0), min(dx + w, x1), min(dy + h, y1)
    if l >= r or t >= b:
      out.append((p, sx, sy, w, h, dx, dy))
      continue
    for a in ((dx, dy, dx + w, t), (dx, b, dx + w, dy + h), (dx, t, l, b), (r, t, dx + w, b)):
      if a[0] < a[2] and a[1] < a[3]: out.append((p, sx + a[0] - dx, sy + a[1] - dy, a[2] - a[0], a[3] - a[1], a[0], a[1]))
  return out


def build():
  old, new = title()
  x0, y0, x1, y1 = RECT
  page = np.zeros((512, 2048, 4), np.uint8)
  part = np.asarray(new)[y0 - PAD:y1 + PAD, x0 - PAD:x1 + PAD]
  page[:part.shape[0], :part.shape[1]] = part
  page[..., 3] = 255
  buf = io.BytesIO()
  Image.fromarray(page).save(buf, format="DDS", pixel_format="DXT5")
  pvr = struct.pack("<13I", mos.ie.PVR_MAGIC, 0, 11, 0, 0, 0, 512, 2048, 1, 1, 1, 1, 0) + buf.getvalue()[128:]
  b = mos.unpack(mos.vanilla("STARTBG", "MOS"))
  w, h, n, off = struct.unpack_from("<4I", b, 8)
  blocks = cut([struct.unpack_from("<7I", b, off + i * 28) for i in range(n)], RECT)
  blocks.append((PAGE, PAD, PAD, x1 - x0, y1 - y0, x0, y0))
  os.makedirs(OUT, exist_ok=True)
  with open(os.path.join(OUT, f"MOS{PAGE}.PVRZ"), "wb") as f: f.write(struct.pack("<I", len(pvr)) + zlib.compress(pvr, 9))
  with open(os.path.join(OUT, "STARTBG.MOS"), "wb") as f:
    f.write(struct.pack("<8s4I", b"MOS V2  ", w, h, len(blocks), 24) + b"".join(struct.pack("<7I", *k) for k in blocks))
  for n in sorted(os.listdir(OUT)): print(n, os.path.getsize(os.path.join(OUT, n)))
  return new


if __name__ == "__main__":
  ap = argparse.ArgumentParser()
  ap.add_argument("--preview", help="the whole new picture as PNG")
  a = ap.parse_args()
  im = build()
  if a.preview: im.convert("RGB").save(a.preview)
