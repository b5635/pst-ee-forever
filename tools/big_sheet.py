# SPDX-License-Identifier: GPL-2.0-or-later
"""Contact sheet of the shots of tests/ingame/cinematic_spells.lua (logs/big_<RES>_<NNN>.bmp).
python -I tools/big_sheet.py OUT.png [RES[:every[:from-to]] ..] [--dir DIR] [--width 384] [--cols 5]"""
import argparse
import glob
import os

from PIL import Image, ImageDraw

LOGS = r"C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\logs"


def pick(folder, want):
    parts = want.split(":")
    res, every, span = parts + ["1", "0-9999"][len(parts) - 1:]
    lo, hi = map(int, span.split("-"))
    files = sorted(glob.glob(os.path.join(folder, f"big_{res}_*.bmp")))
    return [f for f in files if lo <= int(f[-7:-4]) <= hi][:: int(every)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("spells", nargs="*", default=["*"])
    ap.add_argument("--dir", default=LOGS)
    ap.add_argument("--width", type=int, default=384)
    ap.add_argument("--cols", type=int, default=5)
    a = ap.parse_args()
    files = [f for s in a.spells for f in pick(a.dir, s)]
    if not files:
        raise SystemExit("no shots")
    w, sheet = a.width, None
    for i, f in enumerate(files):
        im = Image.open(f).convert("RGB")
        h = w * im.height // im.width
        if sheet is None:
            sheet = Image.new("RGB", (w * a.cols, h * ((len(files) + a.cols - 1) // a.cols)))
        im = im.resize((w, h), Image.BILINEAR)
        ImageDraw.Draw(im).text((4, 4), os.path.basename(f)[4:-4], fill="yellow")
        sheet.paste(im, (i % a.cols * w, i // a.cols * h))
    sheet.save(a.out)
    print(a.out, sheet.size, len(files), "shots")


if __name__ == "__main__":
    main()
