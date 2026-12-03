# SPDX-License-Identifier: GPL-2.0-or-later
"""Rebuild an area's tileset from its upscaled master: a TIS with a header declaring 64 * scale px tiles and
PVRZ pages of 2048 px (4096 when the page names would run out), written to OUT_DIR.

  python -I tools/hires/build_area.py AR0205 AR0205-x4.png OUT_DIR

The WED grid is unchanged: same tile count and order, every tile 64 * scale px, the engine's 64 px world quad
samples it whole (our CVidTile::RenderTexture hook reads the scale from the TIS header). Each tile gets a
4 px border of its own edge pixels so linear filtering never picks up a neighbour. Alpha comes from the
vanilla tile (SeedVR sees RGB only): nearest where opaque, bilinear on contours. DXT1 when every tile is
opaque, else DXT5.

Layout and rules ported from the BG2 HD Visual Project (pipeline/scripts/build_upscaled_area.py):
  Copyright (c) 2026 Gaurox. MIT License: Permission is hereby granted, free of charge, to any person obtaining a
  copy of this software and associated documentation files (the "Software"), to deal in the Software without
  restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute,
  sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do
  so, subject to the following conditions: The above copyright notice and this permission notice shall be
  included in all copies or substantial portions of the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT
  WARRANTY OF ANY KIND, EXPRESS OR IMPLIED.
"""
import io, os, struct, sys, zlib

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ie  # noqa: E402

TILE = ie.TILE
PAD = 4
RESREF_MAX = 8


def build(area, master, out_dir, doors=()):
  """master: path or RGB image (overlay 0 at x2/x4/x8). doors: (x4 RGB image of the secondary render, cell x,
  cell y of its top-left) pieces; a door tile shown in a cell they cover comes from them."""
  a = ie.area(area)
  t = ie.Tiles(a["tileset"])
  src = master if isinstance(master, Image.Image) else Image.open(master).convert("RGB")
  w, h = a["w"], a["h"]
  scale = src.width // (w * TILE)
  if scale not in (2, 4, 8) or src.size != (w * TILE * scale, h * TILE * scale):
    raise SystemExit(f"{area}: master is {src.size}, expected {w * TILE}x{h * TILE} times 2, 4 or 8")
  nt = TILE * scale

  # tile index -> the first cell that shows it (primary), or a door cell (secondary)
  cell_of = {}
  for i, p in enumerate(a["prim"]):
    cell_of.setdefault(p, i)
  sec_of = {}
  for i, s in enumerate(a["sec"]):
    if s is not None: sec_of.setdefault(s, i)

  tiles, up, resampled, black = {}, 0, 0, 0
  for idx, (page, u, v) in enumerate(t.entries):
    if page == 0xFFFFFFFF:
      black += 1
      continue
    orig = t.tile(idx)
    alpha = orig.getchannel("A")
    contour = alpha.getextrema() != (255, 255)
    alpha = alpha.resize((nt, nt), Image.BILINEAR if contour else Image.NEAREST)
    cell = cell_of.get(idx)
    if cell is not None:
      cx, cy = (cell % w) * nt, (cell // w) * nt
      color = src.crop((cx, cy, cx + nt, cy + nt))
      up += 1
    else:
      color = None
      sc = sec_of.get(idx)
      if sc is not None:
        col, row = sc % w, sc // w
        for img, dx, dy in doors:
          if dx <= col < dx + img.width // nt and dy <= row < dy + img.height // nt:
            px, py = (col - dx) * nt, (row - dy) * nt
            color = img.crop((px, py, px + nt, py + nt))
            up += 1
            break
      if color is None:  # not shown in any cell: resample the original so the tileset stays whole
        color = orig.convert("RGB").resize((nt, nt), Image.LANCZOS)
        resampled += 1
    tile = color.convert("RGBA")
    tile.putalpha(alpha)
    tiles[idx] = tile
  print(f"{area}: {up} tiles from the upscale, {resampled} resampled, {black} black, scale x{scale}")

  prefix = a["tileset"][0] + a["tileset"][2:]
  max_pages = 10 ** (RESREF_MAX - len(prefix))
  cell_px = nt + 2 * PAD
  for page_px in (2048, 4096):
    per_row = page_px // cell_px
    per_page = per_row * per_row
    pages = -(-len(tiles) // per_page)
    if pages <= min(max_pages, 100): break
  else:
    raise SystemExit(f"{area}: {len(tiles)} tiles do not fit {max_pages} pages of 4096 px")

  canvases = [np.zeros((page_px, page_px, 4), np.uint8) for _ in range(pages)]
  place = {}
  for slot, idx in enumerate(sorted(tiles)):
    pg, within = divmod(slot, per_page)
    row, col = divmod(within, per_row)
    x, y = col * cell_px + PAD, row * cell_px + PAD
    arr = np.asarray(tiles[idx])
    blk = np.pad(arr, ((PAD, PAD), (PAD, PAD), (0, 0)), mode="edge")
    canvases[pg][y - PAD:y + nt + PAD, x - PAD:x + nt + PAD] = blk
    place[idx] = (pg, x, y)

  opaque = all(tl.getchannel("A").getextrema() == (255, 255) for tl in tiles.values())
  fmt, pixfmt = (7, "DXT1") if opaque else (11, "DXT5")
  os.makedirs(out_dir, exist_ok=True)
  total = 0
  for pg, arr in enumerate(canvases):
    buf = io.BytesIO()
    Image.fromarray(arr, "RGBA").save(buf, format="DDS", pixel_format=pixfmt)
    payload = buf.getvalue()[128:]
    pvr = struct.pack("<13I", ie.PVR_MAGIC, 0, fmt, 0, 0, 0, page_px, page_px, 1, 1, 1, 1, 0) + payload
    blob = struct.pack("<I", len(pvr)) + zlib.compress(pvr, 9)
    name = f"{prefix}{pg:02d}.PVRZ".upper()
    open(os.path.join(out_dir, name), "wb").write(blob)
    total += len(blob)
  tis = bytearray(b"TIS V1  ")
  tis += struct.pack("<IIII", t.count, 12, 24, nt)
  for idx, (page, u, v) in enumerate(t.entries):
    tis += struct.pack("<3I", *(place[idx] if idx in place else (0xFFFFFFFF, 0, 0)))
  open(os.path.join(out_dir, f"{a['tileset']}.TIS"), "wb").write(tis)
  print(f"{area}: {pages} {pixfmt} pages of {page_px} px ({per_page} tiles each), {total / 1048576:.1f} MB PVRZ, "
        f"TIS tile dimension {nt}")


if __name__ == "__main__":
  build(sys.argv[1].upper(), sys.argv[2], sys.argv[3])
