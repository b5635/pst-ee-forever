# SPDX-License-Identifier: GPL-2.0-or-later
"""Pack the finished HD areas or HD portraits as a download of their own: unzip into the game folder, next to Torment.exe.

  python -I tools/hires/package.py [areas|portraits] [--version 1.0] [--work D:\\hires\\work] [--out build\\package]

Areas: exactly the files the batch built and verified (done.json), not whatever is in the game folder. Portraits: the files
`portraits.py build` wrote (--portraits DIR, default the game folder), with the PVRZ pages they name and no others. The PVRZ
pages are already zlib packed, so they are stored. Reads the zip back (CRC of every file) before it says ok.
"""
import argparse, glob, json, os, struct, sys, zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
README = """HD areas for pst_forever {version}
Planescape: Torment: Enhanced Edition (GOG 3.2.2.0, 64-bit)

All {areas} area backgrounds at 4x the original resolution, doors included.

You need pst_forever with HD area support. v0.1.7 and older don't have it and will ignore these files.

Install: unzip into the game folder, the one with Torment.exe
(e.g. C:\\GOG Games\\Planescape Torment - Enhanced Edition). That's it, HD areas are on by default.

Turn off: set "areas=0" under [hires] in pst_forever\\pst_forever.ini, or use pst_forever_config.exe.
Remove: delete the .TIS and .PVRZ files in pst_forever\\assets\\hires. None of the game's own files are
changed, and your saves work with or without the pack.

The art is the game's own, upscaled with an AI model (SeedVR2).
"""

PORTRAITS = r"C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\assets\hires\portraits"
PORTRAITS_README = """HD portraits for pst_forever {version}
Planescape: Torment: Enhanced Edition (GOG 3.2.2.0, 64-bit)

What you get, for the Nameless One and all seven companions:
- the portraits on the character sheet, 600x600 (they were 150x150)
- the paperdolls in the inventory, with the blurry figures redrawn
- the animated faces on the bottom bar, three times the size and at up to 60 frames a second (it was about 15)

You need pst_forever with HD portrait support. v0.1.7 and older don't have it and will ignore these files.

Install: unzip into the game folder, the one with Torment.exe
(e.g. C:\\GOG Games\\Planescape Torment - Enhanced Edition). That's it, HD portraits are on by default.

Turn off: set "portraits=0" under [hires] in pst_forever\\pst_forever.ini, or use pst_forever_config.exe.
For the new portraits with the old choppy faces, set "portraits=0" under [smooth] instead.
Remove: delete the folder pst_forever\\assets\\hires\\portraits. None of the game's own files are
changed, and your saves work with or without the pack.

The art is the game's own, upscaled with an AI model (SeedVR2). The Nameless One's hair on his paperdolls
comes out a bit shorter and curlier than in the original.
"""


def pages_of(b):
  """The PVRZ pages a MOS V2 or BAM V2 names."""
  if b[:8] == b"MOS V2  ": n, at = struct.unpack_from("<2I", b, 16)
  elif b[:8] == b"BAM V2  ": n, at = struct.unpack_from("<I", b, 16)[0], struct.unpack_from("<I", b, 28)[0]
  else: raise SystemExit(f"not a V2 file: {b[:8]}")
  return {f"MOS{struct.unpack_from('<I', b, at + i * 28)[0]:04d}.PVRZ" for i in range(n)}


def portrait_files(folder):
  """{name: path}; stops when a page is missing or belongs to no picture."""
  have = {x.upper(): os.path.join(folder, x) for x in os.listdir(folder)}
  art = [x for x in have if x.endswith((".MOS", ".BAM"))]
  want = set(art).union(*(pages_of(open(have[x], "rb").read()) for x in art))
  if len(art) != 38 or want != set(have):
    raise SystemExit(f"{folder}: {len(art)} pictures (want 38), missing or left over: {sorted(want ^ set(have))}")
  return have


def write_zip(path, readme, text, prefix, files):
  with zipfile.ZipFile(path + ".part", "w", zipfile.ZIP_STORED) as z:
    z.writestr(readme, text.replace("\n", "\r\n"))
    for name, src in sorted(files.items()):
      z.write(src, prefix + name, zipfile.ZIP_STORED if name.endswith(".PVRZ") else zipfile.ZIP_DEFLATED)
  with zipfile.ZipFile(path + ".part") as z:
    bad = z.testzip()
    n = len(z.namelist())
  if bad or n != len(files) + 1: raise SystemExit(f"zip check failed: {bad}, {n} entries")
  os.replace(path + ".part", path)
  print(f"{path}: {n} files, {os.path.getsize(path) / 2**20:.1f} MB, every file read back ok")


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("what", nargs="?", choices=["areas", "portraits"], default="areas")
  ap.add_argument("--portraits", default=PORTRAITS)
  ap.add_argument("--version", default="1.0")
  ap.add_argument("--work", default=r"D:\hires\work")
  ap.add_argument("--out", default=os.path.join(ROOT, "build", "package"))
  a = ap.parse_args()
  os.makedirs(a.out, exist_ok=True)
  path = os.path.join(a.out, f"pst_forever-hd-{a.what}-{a.version}.zip")
  if a.what == "portraits":
    write_zip(path, "pst_forever/HD_PORTRAITS_README.txt", PORTRAITS_README.format(version=a.version),
              "pst_forever/assets/hires/portraits/", portrait_files(a.portraits))
    return 0
  files, areas = {}, 0
  for f in sorted(glob.glob(os.path.join(a.work, "*", "done.json"))):
    rec, build = json.load(open(f)), os.path.join(os.path.dirname(f), "build")
    areas += 1
    for x in rec["files"]:
      if x.upper() in files: raise SystemExit(f"{x} is in two areas")
      files[x.upper()] = os.path.join(build, x)
  write_zip(path, "pst_forever/HD_AREAS_README.txt", README.format(version=a.version, areas=areas),
            "pst_forever/assets/hires/", files)
  print(f"{areas} areas")
  return 0


if __name__ == "__main__":
  sys.exit(main())
