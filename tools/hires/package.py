# SPDX-License-Identifier: GPL-2.0-or-later
"""Parts of tools/pack_release.py (the release zips): the HD portrait files that belong together, and a zip writer that reads
its zip back (CRC of every file) before it counts as done. Files that are packed already are stored.
"""
import os, struct, zipfile

HEROES = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "data", "chargen", "heroes")
PACKED = (".PVRZ", ".HDS", ".HDM", ".DEP", ".BIN")


def pages_of(b):
  """The PVRZ pages a MOS V2 or BAM V2 names."""
  if b[:8] == b"MOS V2  ": n, at = struct.unpack_from("<2I", b, 16)
  elif b[:8] == b"BAM V2  ": n, at = struct.unpack_from("<I", b, 16)[0], struct.unpack_from("<I", b, 28)[0]
  else: raise SystemExit(f"not a V2 file: {b[:8]}")
  return {f"MOS{struct.unpack_from('<I', b, at + i * 28)[0]:04d}.PVRZ" for i in range(n)}


def hero_art():
  """Names (no extension) of the character maker's heroes' files: their HD versions go in the same zips as everybody else's."""
  return {f.rsplit(".", 1)[0].upper() for f in os.listdir(HEROES) if f.upper().endswith((".BAM", ".MOS"))}


def hero_pictures():
  return {n for n in hero_art() if n[:3] in ("IVP", "STP", "WMP")}


def portrait_files(folder):
  """{name: path}; stops when a page is missing or belongs to no picture."""
  have = {x.upper(): os.path.join(folder, x) for x in os.listdir(folder)}
  art = [x for x in have if x.endswith((".MOS", ".BAM"))]
  want = set(art).union(*(pages_of(open(have[x], "rb").read()) for x in art))
  lost, n = hero_pictures() - {x.rsplit(".", 1)[0] for x in art}, 38 + len(hero_pictures())
  if len(art) != n or lost or want != set(have):
    raise SystemExit(f"{folder}: {len(art)} pictures (want {n}), heroes not built: {sorted(lost)[:6]}, missing or left over: {sorted(want ^ set(have))}")
  return have


def write_zip(path, readme, text, prefix, files):
  with zipfile.ZipFile(path + ".part", "w", zipfile.ZIP_STORED) as z:
    z.writestr(readme, text.replace("\n", "\r\n"))
    for name, src in sorted(files.items()):
      z.write(src, prefix + name, zipfile.ZIP_STORED if name.upper().endswith(PACKED) else zipfile.ZIP_DEFLATED)
  with zipfile.ZipFile(path + ".part") as z:
    bad = z.testzip()
    n = len(z.namelist())
  if bad or n != len(files) + 1: raise SystemExit(f"zip check failed: {bad}, {n} entries")
  os.replace(path + ".part", path)
  print(f"{path}: {n} files, {os.path.getsize(path) / 2**20:.1f} MB, every file read back ok")
