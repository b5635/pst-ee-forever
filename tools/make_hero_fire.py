# SPDX-License-Identifier: GPL-2.0-or-later
"""The fire behind the eight heroes' portraits (paperdoll, record sheet, bar face): black above, a red glow in the middle, blurred dark
red fire low down and sharp golden flames, after Diablo II's title. One picture for all of them; D:\\d2r-classes\\tools\\faces.py cuts it.

  python -I tools/make_hero_fire.py      graphics/hero_fire.png, and hero_fire_loop.png: the same fire burning, 16 small pictures (4 by 4)
                                         for the long idle of the bar face (Ignus's fire moves there too, and stands still in the blink)

Flames: Unity Labs' SmallFlame01 (CC0), as in make_vfx_atlas.py, which downloads and checks it."""
import os, re, inspect, sys  # noqa: F401  (re, inspect: before tools/re.py can shadow them)

import numpy as np
from PIL import Image, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.append(os.path.join(ROOT, "tools"))
import make_vfx_atlas as V  # noqa: E402

W, H = 1220, 956
# middle and height of each sharp flame, as shares of the picture's height from its centre line; the head hides the middle
SHARP = [(-.58, .66), (-.40, .92), (-.24, .62), (-.05, .5), (.12, .56), (.27, .78), (.43, .98), (.59, .7)]
SOFT = [(-.55, .95), (-.3, .8), (-.05, .9), (.2, .85), (.45, 1.0)]


def heat(l, stops):
  return np.stack([np.interp(l, np.linspace(0, 1, len(stops)), [s[i] for s in stops]) for i in range(3)], -1)


def lay(fr, spots, rng, wide, step=0):
  """Heat (0..1) of a row of flames standing on the picture's lower edge."""
  out = np.zeros((H, W), np.float32)
  for x, tall in spots:
    f = fr[(int(rng.integers(len(fr))) + step * len(fr) // 16) % len(fr)]
    f = f[:, ::-1] if rng.random() < .5 else f
    h = int(tall * H * 1.25)  # the cell's upper fifth is empty
    w = int(h * f.shape[1] / f.shape[0] * wide)
    im = np.asarray(Image.fromarray(f).resize((w, h), Image.BICUBIC)).clip(0, 1)
    x0, y0 = int(W / 2 + x * H - w / 2), H - h + int(.06 * H)
    a, b, c, d = max(x0, 0), min(x0 + w, W), max(y0, 0), H
    if b > a: out[c:d, a:b] = np.maximum(out[c:d, a:b], im[c - y0:d - y0, a - x0:b - x0])
  return out


def flames():
  z = V.source(os.path.join(ROOT, "build", "vfx_src"), "SmallFlame01.zip")
  sheet = Image.open(V.member(z, "SmallFlame01_16x4.tga")).convert("RGB")
  cw, ch = sheet.width / 15, sheet.height / 4
  fr = []
  for i in range(60):
    r, c = divmod(i, 15)
    a = np.asarray(sheet.crop((round(c * cw), round(r * ch), round((c + 1) * cw), round((r + 1) * ch))), np.float32) / 255
    fr.append(a @ np.float32([.45, .45, .1]))
  return fr


def make(fr, step=0):
  rng = np.random.default_rng(12)
  y, x = np.mgrid[0:H, 0:W] / np.float32(H)
  x = x - W / H / 2
  glow = np.exp(-((x / .52) ** 2 + ((y - .58) / .42) ** 2))[..., None] * np.float32([96, 16, 0])
  soft = Image.fromarray((lay(fr, SOFT, rng, 1.6, step) * 255).astype("uint8")).filter(ImageFilter.GaussianBlur(26))
  soft = heat(np.asarray(soft, np.float32) / 255, [(0, 0, 0), (84, 4, 0), (130, 12, 0), (160, 30, 0)])
  sharp = heat(lay(fr, SHARP, rng, .95, step) ** 1.5, [(0, 0, 0), (130, 24, 0), (206, 84, 4), (236, 140, 14), (250, 200, 60)])
  a = 1 - (1 - glow / 255) * (1 - soft / 255) * (1 - sharp * .92 / 255)
  return Image.fromarray((a.clip(0, 1) * 255).astype("uint8"))


if __name__ == "__main__":
  fr = flames()
  make(fr).save(os.path.join(ROOT, "graphics", "hero_fire.png"))
  w, h = W // 4, H // 4
  loop = Image.new("RGB", (4 * w, 4 * h))
  for i in range(16): loop.paste(make(fr, i).resize((w, h), Image.LANCZOS), (i % 4 * w, i // 4 * h))
  loop.save(os.path.join(ROOT, "graphics", "hero_fire_loop.png"))
