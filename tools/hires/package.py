# SPDX-License-Identifier: GPL-2.0-or-later
"""Pack the finished HD areas as a download of their own: unzip into the game folder, next to Torment.exe.

  python -I tools/hires/package.py [--version 1.0] [--work D:\\hires\\work] [--out build\\package]

Takes exactly the files the batch built and verified (done.json), not whatever is in the game folder. The PVRZ
pages are already zlib packed, so they are stored. Reads the zip back (CRC of every file) before it says ok.
"""
import argparse, glob, json, os, sys, zipfile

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


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("--version", default="1.0")
  ap.add_argument("--work", default=r"D:\hires\work")
  ap.add_argument("--out", default=os.path.join(ROOT, "build", "package"))
  a = ap.parse_args()
  files, areas = {}, 0
  for f in sorted(glob.glob(os.path.join(a.work, "*", "done.json"))):
    rec, build = json.load(open(f)), os.path.join(os.path.dirname(f), "build")
    areas += 1
    for x in rec["files"]:
      if x.upper() in files: raise SystemExit(f"{x} is in two areas")
      files[x.upper()] = os.path.join(build, x)
  os.makedirs(a.out, exist_ok=True)
  path = os.path.join(a.out, f"pst_forever-hd-areas-{a.version}.zip")
  with zipfile.ZipFile(path + ".part", "w", zipfile.ZIP_STORED) as z:
    z.writestr("pst_forever/HD_AREAS_README.txt", README.format(version=a.version, areas=areas).replace("\n", "\r\n"))
    for name, src in sorted(files.items()):
      z.write(src, f"pst_forever/assets/hires/{name}",
              zipfile.ZIP_DEFLATED if name.endswith(".TIS") else zipfile.ZIP_STORED)
  with zipfile.ZipFile(path + ".part") as z:
    bad = z.testzip()
    n = len(z.namelist())
  if bad or n != len(files) + 1: raise SystemExit(f"zip check failed: {bad}, {n} entries")
  os.replace(path + ".part", path)
  print(f"{path}: {areas} areas, {n} files, {os.path.getsize(path) / 2**30:.2f} GB, every file read back ok")
  return 0


if __name__ == "__main__":
  sys.exit(main())
