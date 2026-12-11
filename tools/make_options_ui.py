# SPDX-License-Identifier: GPL-2.0-or-later
"""The in-game options window's art: pieces of the game's own UI cut from its files, packed into
one atlas the DLL draws as 9- and 3-slices (engine/ui_draw.h).

  python -I tools/make_options_ui.py [--preview OUT.png]

Writes data/ui/options_ui.png (deployed to <game>/pst_forever/assets/ui) and src/modules/options/ui_atlas.h (where
each piece is and how it slices). Sources (tools/ui_art.py): OPTPOP4.MOS (the Gameplay Options popup: its dark stone
box with the rust edge), NORMBUTT, CHECKBUT, SLDRSTAR, CGSCRL1 (BAM V2), sliderbg.MOS; the window's icon from src/config_tool/app.ico (the Torment symbol of Torment.exe); and two pieces of
Beamdog's PST:EE UI renders, released for modders (https://files.beamdog.com/files/PlanescapeTormentUI.zip, 05.png,
the textured inventory frame): the riveted plaque with the rust pipe (header and footer) and the metal bezel (preview and
description frames). Unzip it into build/ref/beamdog_ui/ first (~500 MB, not in git; the atlas is).
"""
import os
import sys

import numpy as np
from PIL import Image

sys.path.append(os.path.dirname(os.path.abspath(__file__)))
import ui_art  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_PNG = os.path.join(ROOT, "data", "ui", "options_ui.png")
OUT_H = os.path.join(ROOT, "src", "modules", "options", "ui_atlas.h")
BEAMDOG = os.path.join(ROOT, "build", "ref", "beamdog_ui", "05.png")
APP_ICO = os.path.join(ROOT, "src", "config_tool", "app.ico")


def img(a):
  return Image.fromarray(np.ascontiguousarray(a), "RGBA")


def scaled(a, k):
  im = img(a)
  return im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS)


def trim_box(a, radius=22):
  """A stone box cut out at its rust edge: crop to the outermost rust rows/columns, round corners transparent."""
  r, g, b = (a[..., i].astype(int) for i in range(3))
  rust = (r > g + 25) & (r > b + 25) & (r > 70)
  rows, cols = np.nonzero(rust.sum(1) > a.shape[1] * 0.5)[0], np.nonzero(rust.sum(0) > a.shape[0] * 0.5)[0]
  pad = 3  # the rust line itself is a few px wide: keep all of it
  a = a[max(0, rows[0] - pad):rows[-1] + 1 + pad, max(0, cols[0] - pad):cols[-1] + 1 + pad].copy()
  h, w = a.shape[:2]
  yy, xx = np.mgrid[0:h, 0:w]
  qx = np.maximum(np.maximum(radius - xx, xx - (w - 1 - radius)), 0)
  qy = np.maximum(np.maximum(radius - yy, yy - (h - 1 - radius)), 0)
  d = np.sqrt(qx * qx + qy * qy) - radius
  a[..., 3] = (np.clip(0.5 - d, 0, 1) * 255).astype(np.uint8)
  return a


def rounded_alpha(a, rx, ry=None):
  """Alpha of a rounded rectangle (stadium when the radius is half the height) over the whole piece, anti-aliased."""
  ry = rx if ry is None else ry
  h, w = a.shape[:2]
  yy, xx = np.mgrid[0:h, 0:w].astype(np.float32) + 0.5
  qx = np.maximum(np.maximum(rx - xx, xx - (w - rx)), 0) / rx
  qy = np.maximum(np.maximum(ry - yy, yy - (h - ry)), 0) / ry
  d = (np.sqrt(qx * qx + qy * qy) - 1) * min(rx, ry)
  a = a.copy()
  a[..., 3] = (np.clip(0.5 - d, 0, 1) * 255).astype(np.uint8)
  return a


def beamdog():
  if not os.path.exists(BEAMDOG):
    sys.exit(f"{BEAMDOG} missing: unzip https://files.beamdog.com/files/PlanescapeTormentUI.zip into {os.path.dirname(BEAMDOG)}")
  Image.MAX_IMAGE_PIXELS = None
  return np.asarray(Image.open(BEAMDOG).convert("RGBA"))


def mirrored(half):
  """A symmetric piece from its right half (the left one runs into other parts of the render)."""
  return np.concatenate([half[:, ::-1], half], axis=1)


def pieces():
  """name -> (PIL image, slice insets l t r b in its own px)"""
  p = {}
  pop = ui_art.mos("OPTPOP4")
  stone = scaled(trim_box(pop[390:860, 905:2262]), 0.5)  # the top right text box: stone, a thin rust edge
  p["stone"] = (stone, (18, 18, 18, 18))
  for i, f in enumerate(ui_art.bam("NORMBUTT")[0]):
    p[f"button{i}"] = (scaled(f, 0.5), (34, 0, 34, 0))
  for i, f in enumerate(ui_art.bam("CHECKBUT")[0]):
    p[f"gem{i}"] = (scaled(f, 0.4), (0, 0, 0, 0))
  for i, f in enumerate(ui_art.bam("SLDRSTAR")[0]):
    p[f"knob{i}"] = (scaled(f, 0.25), (0, 0, 0, 0))
  p["track"] = (img(ui_art.mos("sliderbg")), (26, 0, 26, 0))
  sc = ui_art.bam("CGSCRL1")[0]
  for name, k in (("up0", 0), ("up1", 1), ("down0", 2), ("down1", 3), ("thumb", 4), ("bar", 5)):
    p["scroll_" + name] = (scaled(sc[k], 0.5), (0, 8, 0, 8) if name == "bar" else (0, 0, 0, 0))
  ico = Image.open(APP_ICO)
  ico.size = max(ico.info["sizes"])
  p["appicon"] = (ico.convert("RGBA").resize((128, 128), Image.LANCZOS), (0, 0, 0, 0))
  bd = beamdog()
  # the plaque under the inventory's hand slots: rust pipe round a riveted stone plate, 1125 x 150 at 4K
  plaque = rounded_alpha(mirrored(bd[1236:1386, 2253:2815]), 75)
  p["plaque"] = (scaled(plaque, 0.5), (50, 0, 50, 0))
  # the metal bezel left of the inventory's slot rows: its left half, mirrored (the right edge joins the slot bar)
  bezel = rounded_alpha(mirrored(bd[1413:1743, 1566:1677][:, ::-1]), 22)
  # hollow: the render's inside has light falloff that shows as a grid when tiled; the view puts stone under it
  hole = rounded_alpha(bezel[27:-27, 27:-27], 8)[..., 3]
  bezel[27:-27, 27:-27, 3] = np.minimum(bezel[27:-27, 27:-27, 3], 255 - hole)
  p["bezel"] = (scaled(bezel, 0.5), (18, 18, 18, 18))
  return p


def pack(ps, width=1024):
  """Shelf packing, 2 px apart. name -> (x, y)."""
  order = sorted(ps, key=lambda n: -ps[n][0].height)
  pos, x, y, shelf = {}, 0, 0, 0
  for n in order:
    im = ps[n][0]
    if x + im.width > width:
      x, y, shelf = 0, y + shelf + 2, 0
    pos[n] = (x, y)
    x += im.width + 2
    shelf = max(shelf, im.height)
  h = y + shelf
  return pos, 1 << max(0, (h - 1).bit_length())


def bleed(im, steps=4):
  """See-through texels take the colour of their visible neighbours (alpha stays 0): linear filtering at an edge
  then mixes in the piece's own colour, not black, so no dark fringe."""
  a = np.asarray(im).astype(np.float32)
  rgb, known = a[..., :3].copy(), a[..., 3] > 0
  for _ in range(steps):
    acc, cnt = np.zeros_like(rgb), np.zeros(known.shape, np.float32)
    for dy in (-1, 0, 1):
      for dx in (-1, 0, 1):
        if dx or dy:
          k = np.roll(np.roll(known, dy, 0), dx, 1)
          acc += np.roll(np.roll(rgb, dy, 0), dx, 1) * k[..., None]
          cnt += k
    grow = ~known & (cnt > 0)
    rgb[grow] = acc[grow] / cnt[grow][:, None]
    known = known | grow
  out = np.dstack([rgb, a[..., 3]]).clip(0, 255).astype(np.uint8)
  return Image.fromarray(out, "RGBA")


def main():
  ps = pieces()
  pos, h = pack(ps)
  atlas = Image.new("RGBA", (1024, h), (0, 0, 0, 0))
  for n, (im, _) in ps.items():
    atlas.paste(bleed(im), pos[n])  # paste, not composite: keeps the bled colour under alpha 0
  os.makedirs(os.path.dirname(OUT_PNG), exist_ok=True)
  atlas.save(OUT_PNG, optimize=True)
  lines = [
      "// SPDX-License-Identifier: GPL-2.0-or-later",
      "// Generated by tools/make_options_ui.py: where each piece of data/ui/options_ui.png is and how it slices.",
      "#pragma once",
      "",
      "namespace pstf::options {",
      "",
      "struct AtlasSprite {",
      "  const char* name;",
      "  int x, y, w, h;      // atlas px",
      "  int l, t, r, b;      // slice insets (px of the piece): corners keep their size, edges and middle tile",
      "};",
      f"constexpr int kAtlasW = 1024, kAtlasH = {h};",
      "inline constexpr AtlasSprite kAtlas[] = {",
  ]
  for n in sorted(ps):
    im, (l, t, r, b) = ps[n]
    x, y = pos[n]
    lines.append(f'    {{"{n}", {x}, {y}, {im.width}, {im.height}, {l}, {t}, {r}, {b}}},')
  lines += ["};", "", "}  // namespace pstf::options", ""]
  with open(OUT_H, "w", newline="\n") as f:
    f.write("\n".join(lines))
  print(f"{OUT_PNG}: 1024x{h}, {len(ps)} pieces; {OUT_H}")
  if "--preview" in sys.argv:
    out = sys.argv[sys.argv.index("--preview") + 1]
    bg = Image.new("RGBA", atlas.size, (40, 70, 40, 255))
    bg.alpha_composite(atlas)
    bg.save(out)
    print(out)


if __name__ == "__main__":
  main()
