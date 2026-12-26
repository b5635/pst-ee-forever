# SPDX-License-Identifier: GPL-2.0-or-later
"""Pictures of the night's torches and fires (data/nightlamps.tsv) -> data/nightlamps.bin.

  python -I tools/night_lamps.py [--preview OUT.png]

1024 x 576 RGBA8, colour premultiplied by alpha, header as height.bin (magic NLA1), zstd. Cells (lighting_module.cpp NightLampPass):
32 flames 64 x 128 from 0,0 (the "flame" strip of data/vfx_atlas.bin, CC0, see make_vfx_atlas.py), the torch 132 x 318 at 0,256
and what of it stands in front of the flames at 132,256 (data/nightlamps/*.png, from tools/blender/night_torch.py), a round halo
128 x 128 at 264,256.
"""
import argparse, os, struct, sys, zlib

import numpy as np
from PIL import Image
from scipy import ndimage

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import packing

DATA = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "data")
CELL = (132, 318)  # the torch, 3 px per area px


def flames():
  b = open(os.path.join(DATA, "vfx_atlas.bin"), "rb").read()
  w, h = struct.unpack("<HH", b[4:8])
  a = np.frombuffer(zlib.decompress(b[8:]), np.uint8).reshape(h, w, 4)[0:512]
  return np.asarray(Image.fromarray(a.copy()).resize((1024, 256), Image.BOX))


def torch(name):
  """A picture of tools/blender/night_torch.py in cell size, sharpened as the game's areas are, colour premultiplied."""
  im = Image.open(os.path.join(DATA, "nightlamps", name)).convert("RGBA")
  a = np.asarray(im, np.float32) / 255
  a[..., :3] *= a[..., 3:]
  k = im.width // CELL[0]
  a = a.reshape(CELL[1], k, CELL[0], k, 4).mean(axis=(1, 3))
  soft = np.dstack([ndimage.gaussian_filter(a[..., c], 1.1) for c in range(3)])
  a[..., :3] = np.clip(a[..., :3] + 0.9 * (a[..., :3] - soft), 0, a[..., 3:])
  return (a * 255 + 0.5).astype(np.uint8)


def halo():
  yy, xx = np.mgrid[0:128, 0:128] - 63.5
  d = np.clip(1 - np.hypot(xx, yy) / 63.5, 0, 1) ** 2.4
  rgb = d[..., None] * np.array([1.0, 0.52, 0.20])
  return (np.dstack([rgb, np.zeros((128, 128))]) * 255).astype(np.uint8)


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("--preview")
  a = ap.parse_args()
  px = np.zeros((576, 1024, 4), np.uint8)
  px[0:256] = flames()
  px[256:574, 0:132] = torch("torch.png")
  px[256:574, 132:264] = torch("torch_front.png")
  px[256:384, 264:392] = halo()
  raw = b"NLA1" + struct.pack("<IIIIf8x", 1, 1024, 576, 1, 1.0) + px.tobytes()
  out = os.path.join(DATA, "nightlamps.bin")
  with open(out, "wb") as f: f.write(packing.pack(raw))
  print(f"{out}: {os.path.getsize(out)} bytes")
  if a.preview: Image.fromarray(px[..., :3]).save(a.preview)


if __name__ == "__main__":
  main()
