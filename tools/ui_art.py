# SPDX-License-Identifier: GPL-2.0-or-later
"""The game's own UI art as RGBA pictures: PVRZ pages (DXT1/DXT5), MOS V2 mosaics, BAM V1 and BAM V2 frames.

  python -I tools/ui_art.py mos NAME OUT.png
  python -I tools/ui_art.py bam NAME OUT.png        (every frame of every cycle in a row per cycle)

Reads the game folder (override first, then chitin.key/BIFs) through tools/ieres.py.
"""
import os
import struct
import sys
import zlib

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ieres  # noqa: E402

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "sprite_depth"))
import sprite_depth as sd  # noqa: E402


def _565(c):
  c = c.astype(np.uint32)
  r = ((c >> 11) & 31) * 255 // 31
  g = ((c >> 5) & 63) * 255 // 63
  b = (c & 31) * 255 // 31
  return np.stack([r, g, b], -1).astype(np.int32)


def _colours(c0, c1, dxt1):
  p0, p1 = _565(c0), _565(c1)
  cols = np.zeros(c0.shape + (4, 4), np.int32)
  cols[..., 0, :3], cols[..., 1, :3] = p0, p1
  cols[..., :, 3] = 255
  four = (c0 > c1) | (not dxt1)
  cols[..., 2, :3] = np.where(four[..., None], (2 * p0 + p1) // 3, (p0 + p1) // 2)
  cols[..., 3, :3] = np.where(four[..., None], (p0 + 2 * p1) // 3, 0)
  if dxt1:
    cols[..., 3, 3] = np.where(four, 255, 0)
  return cols


def decode_dxt(raw, w, h, fmt):
  """fmt 7 = DXT1, 11 = DXT5. raw = the blocks. Returns uint8 [h, w, 4]."""
  bw, bh = (w + 3) // 4, (h + 3) // 4
  size = 8 if fmt == 7 else 16
  blk = np.frombuffer(raw, np.uint8, bw * bh * size).reshape(bh, bw, size)
  cb = blk[..., 0:8] if fmt == 7 else blk[..., 8:16]
  c0 = cb[..., 0].astype(np.uint16) | (cb[..., 1].astype(np.uint16) << 8)
  c1 = cb[..., 2].astype(np.uint16) | (cb[..., 3].astype(np.uint16) << 8)
  bits = cb[..., 4:8].astype(np.uint32)
  bits = bits[..., 0] | (bits[..., 1] << 8) | (bits[..., 2] << 16) | (bits[..., 3] << 24)
  cols = _colours(c0, c1, fmt == 7)
  sel = np.stack([(bits >> (2 * i)) & 3 for i in range(16)], -1)  # bh, bw, 16
  px = np.take_along_axis(cols, sel[..., None].astype(np.int64).repeat(4, -1), 2)  # bh, bw, 16, 4
  if fmt == 11:
    a0 = blk[..., 0].astype(np.int32)
    a1 = blk[..., 1].astype(np.int32)
    ab = np.zeros(blk.shape[:2], np.uint64)
    for i in range(6):
      ab |= blk[..., 2 + i].astype(np.uint64) << np.uint64(8 * i)
    al = np.zeros(blk.shape[:2] + (8,), np.int32)
    al[..., 0], al[..., 1] = a0, a1
    six = a0 > a1
    for i in range(1, 7):
      al[..., 1 + i] = np.where(six, ((7 - i) * a0 + i * a1) // 7, 0)
    for i in range(1, 5):
      al[..., 1 + i] = np.where(six, al[..., 1 + i], ((5 - i) * a0 + i * a1) // 5)
    al[..., 6] = np.where(six, al[..., 6], 0)
    al[..., 7] = np.where(six, al[..., 7], 255)
    asel = np.stack([((ab >> np.uint64(3 * i)) & np.uint64(7)).astype(np.int64) for i in range(16)], -1)
    px[..., 3] = np.take_along_axis(al, asel, 2)
  img = px.reshape(bh, bw, 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(bh * 4, bw * 4, 4)
  return img[:h, :w].clip(0, 255).astype(np.uint8)


_pages = {}


def page(n):
  if n in _pages:
    return _pages[n]
  d = ieres.read(f"MOS{n:04d}", "PVRZ")
  if d is None:
    raise FileNotFoundError(f"MOS{n:04d}.PVRZ")
  raw = zlib.decompress(d[4:])
  fmt = struct.unpack_from("<Q", raw, 8)[0]
  h, w = struct.unpack_from("<II", raw, 24)
  meta = struct.unpack_from("<I", raw, 48)[0]
  _pages[n] = decode_dxt(raw[52 + meta:], w, h, fmt)
  return _pages[n]


def _blit(out, pg, sx, sy, w, h, dx, dy):
  src = page(pg)[sy:sy + h, sx:sx + w]
  out[dy:dy + h, dx:dx + w] = src


def mos(name):
  d = ieres.read(name, "MOS")
  if d is None:
    raise FileNotFoundError(name + ".MOS")
  if d[:4] == b"MOSC":
    d = zlib.decompress(d[12:])
  if d[:8] != b"MOS V2  ":
    raise ValueError(f"{name}: {d[:8]!r} (only MOS V2)")
  w, h, nb, off = struct.unpack_from("<IIII", d, 8)
  out = np.zeros((h, w, 4), np.uint8)
  for i in range(nb):
    pg, sx, sy, bw, bh, dx, dy = struct.unpack_from("<7i", d, off + i * 28)
    _blit(out, pg, sx, sy, bw, bh, dx, dy)
  return out


def bam(name):
  """[[frame rgba, ...] per cycle]"""
  d = ieres.read(name, "BAM")
  if d is None:
    raise FileNotFoundError(name + ".BAM")
  if d[:4] == b"BAMC":
    d = zlib.decompress(d[12:])
  if d[:8] == b"BAM V2  ":
    nf, nc, nb, of, oc, ob = struct.unpack_from("<6I", d, 8)
    frames = []
    for i in range(nf):
      w, h, cx, cy, bs, bc = struct.unpack_from("<HHhhHH", d, of + i * 12)
      img = np.zeros((h, w, 4), np.uint8)
      for k in range(bc):
        pg, sx, sy, bw, bh, dx, dy = struct.unpack_from("<7I", d, ob + (bs + k) * 28)
        _blit(img, pg, sx, sy, bw, bh, dx, dy)
      frames.append(img)
    out = []
    for i in range(nc):
      cnt, first = struct.unpack_from("<HH", d, oc + i * 4)
      out.append([frames[first + j] for j in range(cnt)])
    return out
  b = sd.decode_bam(d)
  pal = np.zeros((256, 4), np.uint8)
  pal[:, :3] = b.palette
  pal[:, 3] = 255
  pal[0, 3] = 0  # entry 0: transparent (the green key)
  out = []
  for c in range(len(b.cycles)):
    out.append([pal[b.frames[f].idx] for f in b.cycle_frames(c)])
  return out


def sheet(cycles, path):
  rows = [np.concatenate([np.pad(f, ((0, max(x.shape[0] for x in c) - f.shape[0]), (0, 4), (0, 0))) for f in c], 1)
          for c in cycles if c]
  w = max(r.shape[1] for r in rows)
  img = np.concatenate([np.pad(r, ((0, 4), (0, w - r.shape[1]), (0, 0))) for r in rows], 0)
  bg = Image.new("RGBA", (img.shape[1], img.shape[0]), (60, 90, 60, 255))
  bg.alpha_composite(Image.fromarray(img))
  bg.save(path)


if __name__ == "__main__":
  kind, name, out = sys.argv[1], sys.argv[2], sys.argv[3]
  if kind == "mos":
    Image.fromarray(mos(name)).save(out)
  else:
    sheet(bam(name), out)
  print(out)
