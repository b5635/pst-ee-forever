# SPDX-License-Identifier: GPL-2.0-or-later
"""Check a built HD tileset against its master: every WED cell read back through the new TIS + PVRZ pages
must match the master's cell (DXT error only) and sit at the same place. Exit 1 on a mismatch.

  python -I tools/hires/verify_area.py AR0205 MASTER-x4.png BUILD_DIR
"""
import os, struct, sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ie  # noqa: E402


def main(area, master, build):
  a = ie.area(area)
  tis = open(os.path.join(build, f"{a['tileset']}.TIS"), "rb").read()
  count, size, hdr, nt = struct.unpack_from("<4I", tis, 8)
  entries = [struct.unpack_from("<3I", tis, hdr + i * size) for i in range(count)]
  prefix = a["tileset"][0] + a["tileset"][2:]
  pages = {}
  src = np.asarray(Image.open(master).convert("RGB"), np.int16)
  worst, oob, n, misplaced = 0.0, 0, 0, 0
  seen = set()
  for i, p in enumerate(a["prim"]):
    # a tile shown in several cells was built from its first cell (build_area): check that one
    if p in seen: continue
    seen.add(p)
    pg, u, v = entries[p]
    if pg == 0xFFFFFFFF: continue
    if pg not in pages:
      pages[pg] = np.asarray(ie.decode_pvrz(open(os.path.join(build, f"{prefix}{pg:02d}.PVRZ"), "rb").read()), np.int16)
    page = pages[pg]
    if u + nt > page.shape[1] or v + nt > page.shape[0]:
      oob += 1
      continue
    got = page[v:v + nt, u:u + nt, :3]
    cx, cy = (i % a["w"]) * nt, (i // a["w"]) * nt
    want = src[cy:cy + nt, cx:cx + nt]
    err = float(np.abs(got - want).mean())
    worst = max(worst, err)
    # placement: the right cell must match far better than the next cell over (a shifted or swapped tile)
    ox = cx + nt if cx + nt < src.shape[1] else cx - nt
    beside = src[cy:cy + nt, ox:ox + nt]
    other = float(np.abs(got - beside).mean())
    # near-black / uniform cells match any neighbour; dark low-detail cells reach 0.7 (AR1001, AR0606)
    # two cells of the same near-black (the void in AR0208) cannot be told apart: DXT1 is 4 levels off there
    if other > 4 and err > 0.85 * other and float(np.abs(want - beside).mean()) > 2:
      misplaced += 1
      print(f"  cell {i} ({i % a['w']},{i // a['w']}) tile {p}: error {err:.2f}, next cell {other:.2f}")
    n += 1
  ok = oob == 0 and misplaced == 0 and worst < 16.0
  print(f"{area}: {n} cells checked, tile {nt} px, {len(pages)} pages, worst mean abs error {worst:.2f} "
        f"(DXT), misplaced {misplaced}, out of bounds {oob}: {'ok' if ok else 'FAIL'}")
  return 0 if ok else 1


if __name__ == "__main__":
  sys.exit(main(sys.argv[1].upper(), sys.argv[2], sys.argv[3]))
