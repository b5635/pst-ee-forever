# SPDX-License-Identifier: GPL-2.0-or-later
"""UI pictures of PST:EE: MOS V2 and BAM V2 (blocks of MOS####.PVRZ pages) and BAM V1, as RGBA images."""
import os, struct, sys, zlib

# appended, not prepended: tools/re.py would shadow the stdlib re
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path += [os.path.join(HERE, ".."), os.path.join(HERE, "..", "sprite_depth"), HERE]
import ieres  # noqa: E402
import ie  # noqa: E402

import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402

_pages = {}


def vanilla(name, ext):
  """The game's own file out of the BIFs: an override may be our HD build or another mod's. The heroes' files are ours."""
  import sprite_depth as S
  own = S.hero_file(name, ext)
  if own: return own
  ieres._key = ieres._key or ieres.load_key()
  b, i = ieres._key[(name, ext)]
  return ieres.from_bif(b, i)


def _page(n):
  if n not in _pages: _pages[n] = ie.decode_pvrz(vanilla(f"MOS{n:04d}", "PVRZ"))
  return _pages[n]


def unpack(b):
  return zlib.decompress(b[12:]) if b[:4] in (b"BAMC", b"MOSC") else b


def blocks(b, off, count, size):
  img = Image.new("RGBA", size)
  for i in range(count):
    page, sx, sy, w, h, dx, dy = struct.unpack_from("<7I", b, off + i * 28)
    img.paste(_page(page).crop((sx, sy, sx + w, sy + h)), (dx, dy))
  return img


def mos(name):
  b = unpack(vanilla(name, "MOS"))
  if b[:8] != b"MOS V2  ": raise ValueError(f"{name}: {b[:8]!r}")
  w, h, n, off = struct.unpack_from("<4I", b, 8)
  return blocks(b, off, n, (w, h))


def bam(name):
  """(frames: RGBA images, centres, cycles: lists of frame numbers)"""
  b = unpack(vanilla(name, "BAM"))
  if b[:8] == b"BAM V2  ":
    nf, nc, _, of, oc, ob = struct.unpack_from("<6I", b, 8)
    fr = [struct.unpack_from("<HHhhHH", b, of + i * 12) for i in range(nf)]
    cyc = [struct.unpack_from("<HH", b, oc + i * 4) for i in range(nc)]
    return ([blocks(b, ob + f[4] * 28, f[5], f[:2]) for f in fr], [f[2:4] for f in fr],
            [list(range(s, s + n)) for n, s in cyc])
  import sprite_depth as S
  d = S.decode_bam(b)
  cidx = b[11]
  out = []
  for f in d.frames:
    a = np.where(f.idx == cidx, 0, 255).astype(np.uint8)
    out.append(Image.fromarray(np.dstack([d.palette[f.idx], a])))
  return out, [(f.cx, f.cy) for f in d.frames], [d.cycle_frames(c) for c in range(len(d.cycles))]
