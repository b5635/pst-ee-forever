# SPDX-License-Identifier: GPL-2.0-or-later
"""The character maker's screens (src/modules/chargen/chargen_screens.h): Icewind Dale's layout in Torment's own metal and stone.

  python -P tools/make_chargen_ui.py [--preview DIR]

Every piece is cut from the game's files (tools/ui_art.py): the pipe frame and the ribbed violet metal of OPTPOP1.MOS, the dark
stone box of OPTPOP4.MOS, NORMBUTT, SLDRSTAR, CHECKBUT, CGPLUS / CGMINUS; the title plaque and the picture's bezel come from
data/ui/options_ui.png (tools/make_options_ui.py says where from). Boxes are given in UI px (1024 x 768), drawn at twice that.

Writes data/chargen/ui/PFCG*.MOS and .BAM with their pages MOS9400.PVRZ on; deployed to pst_forever/assets/chargen_ui, an
engine override folder. The same boxes are kScreens in chargen_screens.h (tests/tools/test_chargen_ui.py compares the sizes).
"""
import argparse, io, os, re, struct, sys, zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from scipy import ndimage as ndi

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import ui_art  # noqa: E402
from make_options_ui import trim_box  # noqa: E402

ROOT = os.path.dirname(HERE)
OUT = os.path.join(ROOT, "data", "chargen", "ui")
FIRST_PAGE = 9400  # the menu title is 9500, the HD portraits 9600 on, the heroes 9700 on
K = 2              # texels per UI px
POP = K * 905 / 2423  # OPTPOP1's own px -> ours

# name: size, title plaque, stone boxes, framed picture (or None); x, y, w, h in UI px
SCREENS = {
    "PFCGHUB": ((1024, 768), (166, 24, 692, 56), [(30, 160, 366, 414), (414, 160, 318, 456)], (762, 160, 236, 352)),
    "PFCGLIST": ((860, 708), (60, 34, 740, 52), [(24, 102, 344, 512), (374, 102, 462, 512)], None),
    "PFCGABIL": ((860, 708), (180, 28, 500, 52), [(24, 96, 280, 376), (310, 96, 118, 376), (434, 96, 402, 518)], None),
    "PFCGSPEL": ((860, 708), (60, 34, 740, 52), [(24, 102, 402, 432), (24, 540, 402, 60), (434, 102, 402, 512)], None),
    "PFCGNAME": ((460, 270), (70, 28, 320, 48), [(40, 92, 380, 76)], None),
}
TILE = Image.Resampling.LANCZOS


def pic(a): return Image.fromarray(np.ascontiguousarray(a), "RGBA")
def scale(im, k): return im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), TILE)


def mirror_fill(src, w, h):
  """src repeated over w x h, every other copy mirrored so that no seam shows."""
  out = Image.new("RGBA", (w, h))
  for j in range(-(-h // src.height)):
    for i in range(-(-w // src.width)):
      t = src
      if i % 2: t = t.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
      if j % 2: t = t.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
      out.paste(t, (i * src.width, j * src.height))
  return out


def slices(src, w, h, l, t, r=None, b=None):
  """9-slice: corners as they are, edges and middle by mirrored copies."""
  r, b = l if r is None else r, t if b is None else b
  W, H = src.size
  out = Image.new("RGBA", (w, h))
  xs, ys = [(0, l, 0, l), (l, W - r, l, w - r), (W - r, W, w - r, w)], [(0, t, 0, t), (t, H - b, t, h - b), (H - b, H, h - b, h)]
  for a0, a1, x0, x1 in xs:
    for b0, b1, y0, y1 in ys:
      if x1 > x0 and y1 > y0 and a1 > a0 and b1 > b0:
        out.paste(mirror_fill(src.crop((a0, b0, a1, b1)), x1 - x0, y1 - y0), (x0, y0))
  return out


def even(im, edge=16):
  """The same brightness and colour all over, the grain kept: a copy beside another one shows no step. The rust edge stays."""
  a = np.asarray(im).astype(np.float32)
  e = edge
  mid = np.pad(a[e:-e, e:-e, :3], ((99, 99), (99, 99), (0, 0)), mode="reflect")
  soft = ndi.gaussian_filter(mid, (33, 33, 0))
  a[e:-e, e:-e, :3] *= (mid.mean((0, 1)) / np.maximum(soft, 1))[99:-99, 99:-99]
  return Image.fromarray(a.clip(0, 255).astype(np.uint8), "RGBA")


class Art:
  def __init__(self):
    p = scale(pic(ui_art.mos("OPTPOP1")), POP)
    W, H = p.size
    self.W, self.H = W, H
    c = 150  # corner, big enough for the bend of the pipe and its clamps
    tr = p.crop((W - c, round(H * 0.06), W, round(H * 0.06) + c))
    self.corner = {"tr": tr, "tl": tr.transpose(Image.Transpose.FLIP_LEFT_RIGHT),
                   "br": p.crop((W - c, H - c, W, H)), "bl": p.crop((round(W * 0.055), H - c, round(W * 0.055) + c, H))}
    self.p = p
    self.stone = even(scale(pic(trim_box(ui_art.mos("OPTPOP1")[840:1465, 243:1247])), POP))
    a = Image.open(os.path.join(ROOT, "data", "ui", "options_ui.png")).convert("RGBA")
    at = {m[1]: tuple(map(int, m.groups()[1:])) for m in re.finditer(r'\{"(\w+)", (\d+), (\d+), (\d+), (\d+)',
                                                                       open(os.path.join(ROOT, "src", "modules", "options", "ui_atlas.h")).read())}
    self.atlas = lambda n: a.crop((at[n][0], at[n][1], at[n][0] + at[n][2], at[n][1] + at[n][3]))

  def metal(self, w, h):
    """The ribbed violet plate: OPTPOP1's bottom strip, darkened so that the texts on the stone stay the brightest thing."""
    s = self.p.crop((190, 1105, 1650, 1262))
    m = mirror_fill(s, w, h)
    g = np.asarray(m).astype(np.float32)
    yy, xx = np.mgrid[0:h, 0:w]
    d = np.minimum(np.minimum(xx, w - 1 - xx), np.minimum(yy, h - 1 - yy)) / 260.0
    g[..., :3] *= (0.85 - 0.22 * np.clip(d, 0, 1))[..., None]
    g[..., 3] = 255
    return Image.fromarray(g.clip(0, 255).astype(np.uint8), "RGBA")

  def frame(self, w, h):
    """The rusty pipe round a panel, and the metal in it."""
    p, W, H = self.p, self.W, self.H
    c = self.corner["tr"].width
    top = p.crop((760, round(H * 0.06), 1330, round(H * 0.06) + 44))
    bottom = p.crop((330, H - 44, 1400, H))
    right = p.crop((W - 44, round(H * 0.06) + c, W, 960))  # on from the corner above it
    left = right.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
    out = Image.new("RGBA", (w, h))
    out.paste(mirror_fill(top, w - 2 * c, 44), (c, 0))
    out.paste(mirror_fill(bottom, w - 2 * c, 44), (c, h - 44))
    out.paste(mirror_fill(left, 44, h - 2 * c), (0, c))
    out.paste(mirror_fill(right, 44, h - 2 * c), (w - 44, c))
    for k, (x, y) in {"tl": (0, 0), "tr": (w - c, 0), "bl": (0, h - c), "br": (w - c, h - c)}.items():
      out.paste(self.corner[k], (x, y))
    m = Image.new("L", (w, h), 0)  # the metal begins where the pipe ends
    ImageDraw.Draw(m).rounded_rectangle((38, 34, w - 39, h - 35), 104, fill=255)
    m = m.filter(ImageFilter.GaussianBlur(3))
    return Image.composite(self.metal(w, h), out, m)

  def shadowed(self, base, piece, x, y, blur=14, dark=0.75):
    sh = Image.new("L", base.size, 0)
    sh.paste(piece.getchannel("A"), (x + 4, y + 8))
    sh = sh.filter(ImageFilter.GaussianBlur(blur)).point(lambda v: int(v * dark))
    rgb = Image.composite(Image.new("RGB", base.size), base.convert("RGB"), sh)
    a = base.getchannel("A")
    base = rgb.convert("RGBA")
    base.alpha_composite(piece, (x, y))
    base.putalpha(a)
    return base

  def plaque(self, w, h):
    s = self.atlas("plaque")
    s = scale(s, h / s.height)
    e = round(60 * h / 75)
    return slices(s, w, h, e, 0, e, 0) if w > s.width else self._ends(s, w, h)

  def _ends(self, s, w, h):
    out = Image.new("RGBA", (w, h))
    out.paste(s.crop((0, 0, w // 2, h)), (0, 0))
    out.paste(s.crop((s.width - (w - w // 2), 0, s.width, h)), (w // 2, 0))
    return out

  def screen(self, name):
    (w, h), title, boxes, picture = SCREENS[name]
    im = self.frame(w * K, h * K)
    for i, (x, y, bw, bh) in enumerate(boxes):
      im = self.shadowed(im, slices(self.stone, bw * K, bh * K, 40, 40), x * K, y * K)
    if picture:
      x, y, bw, bh = (v * K for v in picture)
      hole = Image.new("RGBA", (bw, bh), (0, 0, 0, 0))
      back = slices(self.stone, bw - 24, bh - 24, 40, 40)
      back = Image.blend(back, Image.new("RGBA", back.size, (6, 5, 9, 255)), 0.45)
      hole.paste(back, (12, 12))
      b = scale(self.atlas("bezel"), 1.6)
      f = slices(b, bw, bh, 29, 29)
      mid = np.asarray(f).copy()
      mid[29:-29, 29:-29, 3] = 0
      hole.alpha_composite(Image.fromarray(mid, "RGBA"))
      im = self.shadowed(im, hole, x, y)
    x, y, bw, bh = (v * K for v in title)
    return self.shadowed(im, self.plaque(bw, bh), x, y)


def tint(im, k, sat=1.0):
  a = np.asarray(im).astype(np.float32)
  grey = a[..., :3].mean(-1, keepdims=True)
  a[..., :3] = (grey + (a[..., :3] - grey) * sat) * np.asarray(k, np.float32)
  return Image.fromarray(a.clip(0, 255).astype(np.uint8), "RGBA")


def button(frame, w, h):
  """NORMBUTT, wide: its ends keep their shape, the enamel between is repeated."""
  s = scale(pic(frame), h / 161)
  e = round(0.42 * h)
  mid = s.crop((e, 0, s.width - e, h))
  out = Image.new("RGBA", (w, h))
  out.paste(mirror_fill(mid, w - 2 * e, h), (e, 0))
  out.paste(s.crop((0, 0, e, h)), (0, 0))
  out.paste(s.crop((s.width - e, 0, s.width, h)), (w - e, 0))
  return out


def bams():
  """name -> [frames per cycle]. A button's frames as the engine asks for them: up, down, under the mouse, off."""
  n = ui_art.bam("NORMBUTT")[0]
  off = lambda im: tint(im, 0.5, 0.25)
  up, down, over = (button(n[i], 330 * K, 34 * K) for i in range(3))
  lit = tint(over, (1.3, 1.16, 1.3))
  out = {"PFCGROW": [[up, down, over, off(up)], [lit, down, lit, lit]]}  # cycle 1 = the one picked
  s = [button(n[i], 210 * K, 42 * K) for i in range(3)]
  out["PFCGBTN"] = [[s[0], s[1], s[2], off(s[0])]]
  thumb = ui_art.bam("CHECKBUT")[0]
  gem = lambda i: scale(pic(thumb[i]), 26 * K / 169)
  out["PFCGPIP"] = [[gem(0), gem(1)]]
  for name, sign in (("PFCGPLUS", "+"), ("PFCGMIN", "-")):
    f = []
    for i, k in enumerate((1.0, 0.75, 1.35, 1.0)):
      b = button(n[min(i, 2)], 44 * K, 34 * K)
      d = ImageDraw.Draw(b)
      cx, cy, r = 22 * K, 17 * K, 8 * K
      for off_, col in ((2, (10, 8, 20, 255)), (0, (236, 222, 190, 255))):
        d.rounded_rectangle((cx - r + off_, cy - 3 + off_, cx + r + off_, cy + 3 + off_), 2, fill=col)
        if sign == "+": d.rounded_rectangle((cx - 3 + off_, cy - r + off_, cx + 3 + off_, cy + r + off_), 2, fill=col)
      f.append(tint(b, k) if i < 3 else tint(b, 0.42, 0.2))
    out[name] = [f]
  plain, over, gold = slot((124, 86, 54), None), slot((176, 128, 82), None), slot((250, 214, 92), (220, 170, 50))
  out["PFCGSLOT"] = [[plain, tint(plain, 0.7), over, plain], [gold, tint(gold, 0.8), tint(gold, 1.12), gold]]  # cycle 1 = picked
  for name, left in (("PFCGPREV", True), ("PFCGNEXT", False)):
    a = arrow()
    if not left: a = a.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
    out[name] = [[tint(a, 0.92), tint(a, 0.7), tint(a, 1.3), tint(a, 0.45, 0.2)]]
  return out


def slot(rim, glow, size=64):
  """A black square in a worn metal rim, for a spell's icon; the picked one's rim is bright gold and glows inwards."""
  q, n = 4, size * K * 4
  rng = np.random.default_rng(7)
  grain = np.asarray(Image.fromarray(rng.integers(0, 255, (n // 6, n // 6), np.uint8)).resize((n, n), Image.Resampling.BICUBIC)).astype(np.float32) / 255 - 0.5
  yy, xx = np.mgrid[0:n, 0:n].astype(np.float32)
  d = np.minimum(np.minimum(xx, n - 1 - xx), np.minimum(yy, n - 1 - yy)) / (q * K)  # UI px from the edge
  out = np.zeros((n, n, 4), np.float32)
  out[..., 3] = 255
  out[..., :3] = 5
  lit = np.where((yy < xx) == (xx + yy < n), 1.18, 0.78)  # the light from above
  bevel = 1.25 - 0.32 * np.abs(d - 2.6)
  ring = (d > 0.8) & (d < 4.6)
  out[ring, :3] = (np.asarray(rim, np.float32) * (lit * bevel * (1 + 0.5 * grain))[..., None])[ring]
  if glow:
    g = np.exp(-np.clip(d - 4.6, 0, None) / 3.0) * (d >= 4.6)
    out[..., :3] += np.asarray(glow, np.float32) * (0.55 * g)[..., None]
  return Image.fromarray(out.clip(0, 255).astype(np.uint8), "RGBA").resize((size * K, size * K), TILE)


def arrow(w=54, h=96):
  """A violet enamel arrowhead in a bronze rim, drawn at four times its size."""
  q = 4 * K
  size = (w * q, h * q)
  shape = lambda g: [((w - 6 - g) * q, (6 + 1.7 * g) * q), ((6 + 1.25 * g) * q, h / 2 * q), ((w - 6 - g) * q, (h - 6 - 1.7 * g) * q)]
  rng = np.random.default_rng(3)
  noise = Image.fromarray(rng.integers(0, 255, (h * 2, w * 2), np.uint8)).resize(size, Image.Resampling.BICUBIC)
  grain = np.asarray(noise.filter(ImageFilter.GaussianBlur(q / 2))).astype(np.float32) / 255 - 0.5
  yy, xx = np.mgrid[0:size[1], 0:size[0]].astype(np.float32)
  down = yy / size[1]
  out = np.zeros((size[1], size[0], 4), np.float32)

  def lay(g, col, light):
    m = Image.new("L", size, 0)
    ImageDraw.Draw(m).polygon(shape(g), fill=255)
    m = np.asarray(m.filter(ImageFilter.GaussianBlur(q * 0.6))).astype(np.float32)[..., None] / 255
    c = np.asarray(col, np.float32) * (light + 0.55 * grain)[..., None]
    out[..., :3] = out[..., :3] * (1 - m) + c * m
    out[..., 3:] = np.maximum(out[..., 3:], m * 255)

  lay(0, (22, 15, 12), np.ones_like(down))
  lay(2, (150, 104, 66), 1.25 - 0.75 * down)
  lay(5, (52, 32, 22), np.ones_like(down))
  lay(7, (74, 50, 178), 1.15 - 0.6 * down)
  lay(12, (112, 78, 236), 1.1 - 0.75 * down)
  return Image.fromarray(out.clip(0, 255).astype(np.uint8), "RGBA").resize((w * K, h * K), TILE)


class Pages:
  """2048 px pages, filled in shelves; every picture gets a border of its own edge pixels (the engine filters linearly)."""
  PAD, SIZE = 4, 2048

  def __init__(self, first): self.first, self.pages, self.x, self.y, self.row = first, [], 0, 0, 0

  def put(self, im):
    p, S = self.PAD, self.SIZE
    pad = 0 if im.width + 2 * p > S or im.height + 2 * p > S else p
    w, h = im.width + 2 * pad, im.height + 2 * pad
    w, h = w + -w % 4, h + -h % 4
    if self.pages and self.x + w > S: self.x, self.y, self.row = 0, self.y + self.row, 0
    if not self.pages or self.y + h > S:
      self.pages.append(np.zeros((S, S, 4), np.uint8))
      self.x = self.y = self.row = 0
    a = np.pad(np.asarray(im), ((pad, h - pad - im.height), (pad, w - pad - im.width), (0, 0)), mode="edge")
    self.pages[-1][self.y:self.y + h, self.x:self.x + w] = a
    at = (self.first + len(self.pages) - 1, self.x + pad, self.y + pad, im.width, im.height)
    self.x, self.row = self.x + w, max(self.row, h)
    return at

  def files(self):
    out = {}
    for i, a in enumerate(self.pages):
      used = np.flatnonzero(a[..., 3].any(1))
      h = 4
      while h <= used[-1]: h *= 2
      solid = (a[:h, :, 3] > 0).mean() > 0.5 and not ((a[:h, :, 3] > 24) & (a[:h, :, 3] < 232)).any()
      buf = io.BytesIO()
      Image.fromarray(a[:h]).save(buf, format="DDS", pixel_format="DXT1" if solid else "DXT5")
      pvr = struct.pack("<13I", 0x03525650, 0, 7 if solid else 11, 0, 0, 0, h, self.SIZE, 1, 1, 1, 1, 0) + buf.getvalue()[128:]
      out[f"MOS{self.first + i}.PVRZ"] = struct.pack("<I", len(pvr)) + zlib.compress(pvr, 9)
    return out


def mos_file(at):
  p, x, y, w, h = at
  return struct.pack("<8s4I", b"MOS V2  ", w, h, 1, 24) + struct.pack("<7I", p, x, y, w, h, 0, 0)


def bam_file(cycles, pages):
  frames = [f for c in cycles for f in c]
  n, blocks = len(frames), [pages.put(f) for f in frames]
  of, oc = 32, 32 + 12 * n
  ob = oc + 4 * len(cycles)
  d = struct.pack("<8s6I", b"BAM V2  ", n, len(cycles), n, of, oc, ob)
  for i, f in enumerate(frames): d += struct.pack("<HHhhHH", f.width, f.height, 0, 0, i, 1)
  first = 0
  for c in cycles:
    d += struct.pack("<HH", len(c), first)
    first += len(c)
  return d + b"".join(struct.pack("<7I", *b, 0, 0) for b in blocks)


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("--preview", metavar="DIR")
  a = ap.parse_args()
  art = Art()
  shots = {n: art.screen(n) for n in SCREENS}
  small = bams()
  files = {}
  big = Pages(FIRST_PAGE)
  for n, im in sorted(shots.items(), key=lambda k: -k[1].height): files[n + ".MOS"] = mos_file(big.put(im))
  parts = Pages(FIRST_PAGE + len(big.pages))
  for n, c in small.items(): files[n + ".BAM"] = bam_file(c, parts)
  files.update(big.files())
  files.update(parts.files())
  os.makedirs(OUT, exist_ok=True)
  for old in os.listdir(OUT): os.remove(os.path.join(OUT, old))
  for n, d in files.items():
    with open(os.path.join(OUT, n), "wb") as f: f.write(d)
  print(f"{len(files)} files, {sum(map(len, files.values())) / 1e6:.1f} MB")
  if a.preview:
    os.makedirs(a.preview, exist_ok=True)
    for n, im in shots.items(): im.save(os.path.join(a.preview, n + ".png"))
    s = Image.new("RGBA", (1500, 900), (40, 36, 44, 255))
    y = 4
    for c in small.values():
      for cyc in c:
        x = 4
        for f in cyc: s.alpha_composite(scale(f, 0.5), (x, y)); x += f.width // 2 + 6
        y += cyc[0].height // 2 + 6
    s.save(os.path.join(a.preview, "parts.png"))


if __name__ == "__main__":
  main()
