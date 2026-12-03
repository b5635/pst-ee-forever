# SPDX-License-Identifier: GPL-2.0-or-later
"""Area tiles of PST:EE: WED overlay 0, the TIS tile table and its PVRZ pages (override first, then BIFs).

TIS in a BIF is a tileset entry (no header): `count` records of `size` bytes. PST:EE tilesets are PVRZ
based: 12-byte records (page, x, y) into pages named <first letter><resref[2:]><NN>.PVRZ.
"""
import io, os, struct, sys, zlib

# appended, not prepended: tools/re.py would shadow the stdlib re
sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import ieres  # noqa: E402

from PIL import Image  # noqa: E402

Image.MAX_IMAGE_PIXELS = None
TILE = 64
PVR_MAGIC = 0x03525650


def read_tileset(resref):
  """(records bytes, count, record size) of RESREF.TIS: override file (with header) or BIF tileset entry."""
  name = resref.upper()
  ov = os.path.join(ieres.GAME, "override")
  for f in os.listdir(ov):
    if f.upper() == f"{name}.TIS":
      d = open(os.path.join(ov, f), "rb").read()
      n, size, hdr = struct.unpack_from("<3I", d, 8)
      return d[hdr:hdr + n * size], n, size
  ieres._key = ieres._key or ieres.load_key()
  bif, _ = ieres._key[(name, "TIS")]
  # the key locator's tileset index sits in bits 14..19; ieres keeps only the low 14 bits
  loc = _tileset_locator(name)
  b = ieres._bifs.get(bif) or open(os.path.join(ieres.GAME, bif), "rb").read()
  ieres._bifs[bif] = b
  nf, nt, oe = struct.unpack_from("<3I", b, 8)
  ot = oe + nf * 16
  for i in range(nt):
    l, off, count, size, _t = struct.unpack_from("<IIIIH", b, ot + i * 20)
    if (l >> 14) & 0x3F == (loc >> 14) & 0x3F:
      return b[off:off + count * size], count, size
  raise KeyError(name)


def _tileset_locator(name):
  d = open(os.path.join(ieres.GAME, "chitin.key"), "rb").read()
  nbif, nres, obif, ores = struct.unpack_from("<4I", d, 8)
  for i in range(nres):
    o = ores + i * 14
    if d[o:o + 8].rstrip(b"\0").decode("latin1").upper() == name:
      t, loc = struct.unpack_from("<HI", d, o + 8)
      if t == 0x3EB:
        return loc
  raise KeyError(name)


def decode_pvrz(blob):
  """PVRZ (u32 size + zlib PVR v3, DXT1 fmt 7 / DXT5 fmt 11) -> RGBA image."""
  pvr = zlib.decompress(blob[4:])
  magic, _flags, fmt, _fh, _cs, _ct, h, w, _d, _s, _f, _m, meta = struct.unpack_from("<13I", pvr, 0)
  if magic != PVR_MAGIC: raise ValueError("not PVR v3")
  data = pvr[52 + meta:]
  four = {7: b"DXT1", 11: b"DXT5"}[fmt]
  linear = len(data)
  hdr = struct.pack("<4sIIIIIII44sII4sIIIIIIIIII", b"DDS ", 124, 0x81007, h, w, linear, 0, 1, b"\0" * 44,
                    32, 4, four, 0, 0, 0, 0, 0, 0x1000, 0, 0, 0, 0)
  return Image.open(io.BytesIO(hdr + data)).convert("RGBA")


def area(resref):
  """dict: w, h (cells), tileset, cells -> primary tile index, secondary (door) tile per cell or None."""
  d = ieres.read(resref, "WED")
  _n, _nd, oo = struct.unpack_from("<III", d, 8)
  w, h = struct.unpack_from("<HH", d, oo)
  ts = d[oo + 4:oo + 12].split(b"\0")[0].decode("ascii").upper()
  otm, olk = struct.unpack_from("<II", d, oo + 0x10)
  prim, sec = [], []
  for i in range(w * h):
    start, _cnt, s, _flags = struct.unpack_from("<HHHB3x", d, otm + i * 10)
    prim.append(struct.unpack_from("<H", d, olk + start * 2)[0])
    sec.append(None if s == 0xFFFF else s)
  return {"w": w, "h": h, "tileset": ts, "prim": prim, "sec": sec}


class Tiles:
  def __init__(self, tileset):
    self.tileset = tileset
    rec, self.count, size = read_tileset(tileset)
    if size != 12: raise SystemExit(f"{tileset}: not a PVRZ tileset (record {size} bytes)")
    self.entries = [struct.unpack_from("<3I", rec, i * 12) for i in range(self.count)]
    self.prefix = tileset[0] + tileset[2:]
    self._pages = {}

  def page(self, n):
    if n not in self._pages:
      name = f"{self.prefix}{n:02d}"
      blob = ieres.read(name, "PVRZ")
      if blob is None: raise KeyError(name)
      self._pages[n] = decode_pvrz(blob)
    return self._pages[n]

  def tile(self, idx):
    p, x, y = self.entries[idx]
    if p == 0xFFFFFFFF: return Image.new("RGBA", (TILE, TILE), (0, 0, 0, 255))
    return self.page(p).crop((x, y, x + TILE, y + TILE))


def render(resref, secondary=False):
  """The area's overlay 0 as one RGBA image (secondary=True: door/closed tiles where a cell has one)."""
  a = area(resref)
  t = Tiles(a["tileset"])
  img = Image.new("RGBA", (a["w"] * TILE, a["h"] * TILE))
  for i, p in enumerate(a["prim"]):
    s = a["sec"][i]
    idx = s if (secondary and s is not None) else p
    img.paste(t.tile(idx), ((i % a["w"]) * TILE, (i // a["w"]) * TILE))
  return img, a, t
