#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The bottom bar's background in three pieces, for the bar with 8 or 9 portraits that spreads out on wide screens (ui_layout.h ClassicBarBig).

The game's ACTBG.MOS (2880 x 239, 1024 x 85 UI px) has the button sockets painted in at both ends and plain stone between.
PFBARL / PFBARM / PFBARR.MOS are its left end, stone and right end: MOS V2 files whose blocks point into the game's own pages,
so no art is copied. Writes data/override/PFBAR?.MOS; --preview OUT.png shows the three next to each other.
"""
import argparse
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ieres  # noqa: E402

OUT = os.path.join(HERE, "..", "data", "override")
CUTS = {"PFBARL": (0, 312), "PFBARM": (312, 2382), "PFBARR": (2382, 2880)}  # px of ACTBG: UI 0..111..847..1024


def blocks(data):
  if data[:4] == b"MOSC":
    data = zlib.decompress(data[12:])
  assert data[:8] == b"MOS V2  ", data[:8]
  w, h, n, off = struct.unpack_from("<4I", data, 8)
  return w, h, [struct.unpack_from("<7i", data, off + 28 * i) for i in range(n)]


def crop(bl, x0, x1):
  out = []
  for page, sx, sy, w, h, dx, dy in bl:
    a, b = max(dx, x0), min(dx + w, x1)
    if a < b:
      out.append((page, sx + a - dx, sy, b - a, h, a - x0, dy))
  return out


def make():
  w, h, bl = blocks(ieres.read("ACTBG", "MOS"))
  assert (w, h) == (2880, 239), (w, h)
  made = {}
  for name, (x0, x1) in CUTS.items():
    b = crop(bl, x0, x1)
    made[name] = struct.pack("<8s4I", b"MOS V2  ", x1 - x0, h, len(b), 24) + b"".join(struct.pack("<7i", *k) for k in b)
  return made


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("--preview")
  a = ap.parse_args()
  made = make()
  for name, data in made.items():
    with open(os.path.join(OUT, name + ".MOS"), "wb") as f:
      f.write(data)
    print(f"{name}.MOS: {len(data)} bytes")
  if a.preview:
    import numpy as np
    from PIL import Image
    import ui_art
    parts = []
    for data in made.values():
      w, h, bl = blocks(data)
      px = np.zeros((h, w, 4), np.uint8)
      for b in bl:
        ui_art._blit(px, *b)
      parts += [px, np.zeros((h, 20, 4), np.uint8)]
    Image.fromarray(np.hstack(parts), "RGBA").save(a.preview)


if __name__ == "__main__":
  main()
