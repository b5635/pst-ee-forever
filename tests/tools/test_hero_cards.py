# SPDX-License-Identifier: GPL-2.0-or-later
"""The eight heroes' turn order card pictures (data/chargen/heroes/PFTC*.MOS, made by tools/d2r/cards.sh): right size, each on a
texture page nobody else has, and a lit figure in the middle of a dark hall."""
import collections, glob, io, os, re, struct, sys, zlib  # noqa: F401,E401  (before tools/re.py can shadow them)

import numpy as np
import pytest
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HEROES = os.path.join(ROOT, "data", "chargen", "heroes")
sys.path += [os.path.join(ROOT, "tests", "tools"), os.path.join(ROOT, "tools")]
import needs  # noqa: E402

CODES = ["AMA", "ASS", "BAR", "DRU", "NEC", "PAL", "SOR", "WAR"]
W, H = 316, 492


def picture(code):
  mos = open(os.path.join(HEROES, f"PFTC{code}.MOS"), "rb").read()
  assert struct.unpack("<8s4I", mos[:24]) == (b"MOS V2  ", W, H, 1, 24)
  page, sx, sy, w, h, dx, dy = struct.unpack("<7I", mos[24:])
  assert (w, h, dx, dy) == (W, H, 0, 0) and page == 9860 + CODES.index(code)
  raw = open(os.path.join(HEROES, f"MOS{page}.PVRZ"), "rb").read()
  pvr = zlib.decompress(raw[4:])
  assert len(pvr) == struct.unpack("<I", raw[:4])[0]
  head = struct.unpack("<13I", pvr[:52])
  assert head[0] == 0x03525650 and head[2] == 11  # PVR 3, DXT5
  ph, pw = head[6:8]
  dds = struct.pack("<4s7I44x2I4s5I5I", b"DDS ", 124, 0x81007, ph, pw, pw * ph, 0, 0, 32, 4, b"DXT5", 0, 0, 0, 0, 0, 0x1000, 0, 0, 0, 0)
  im = np.asarray(Image.open(io.BytesIO(dds + pvr[52:])).convert("RGBA")).astype(int)
  return im[sy:sy + H, sx:sx + W]


@pytest.mark.parametrize("code", CODES)
def test_picture(code):
  im = picture(code)
  assert im.shape == (H, W, 4) and (im[..., 3] == 255).all()
  lum = im[..., :3] @ [.3, .59, .11]
  body, hall = lum[60:460, 108:208], lum[12:110, 270:304]  # him, and the black upper right corner
  assert body.mean() > 1.8 * hall.mean() and np.percentile(body, 95) > 110, (body.mean(), hall.mean())
  assert lum[[0, 0, -1, -1], [0, -1, 0, -1]].max() < 12  # the soft black frame
  png = np.asarray(Image.open(os.path.join(HEROES, "cards", f"PFTC{code}.png")).convert("RGB")).astype(int)
  assert png.shape == (H, W, 3) and np.abs(png - im[..., :3]).mean() < 7  # the same picture (DXT5 costs up to 5.2, another picture or an older one is over 27 off)


def test_eight_different(): assert len({picture(c).tobytes() for c in CODES}) == 8


def test_pages_are_ours_alone():
  used = collections.Counter(os.path.basename(p).upper() for p in glob.glob(os.path.join(ROOT, "data", "**", "*.PVRZ"), recursive=True))
  assert all(used[f"MOS{9860 + i}.PVRZ"] == 1 for i in range(8))


@needs.game
def test_names_are_not_the_games():
  import ieres
  key = ieres.load_key()
  assert ("MOS2011", "PVRZ") in key  # the key was read
  names = {k[0] for k in key} | {f.split(".")[0].upper() for f in _others()}
  assert not names & ({f"MOS{9860 + i}" for i in range(8)} | {f"PFTC{c}" for c in CODES})


def _others():
  """the game's override folder, without our own files once deployed"""
  ours = {os.path.basename(p).upper() for p in glob.glob(os.path.join(HEROES, "*"))}
  return [f for f in os.listdir(os.path.join(needs.GAME, "override")) if f.upper() not in ours]
