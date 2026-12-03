# SPDX-License-Identifier: GPL-2.0-or-later
"""Write an area's x1 master (overlay 0, RGB) and its alpha as PNGs.

  python -I tools/hires/area_x1.py AR0205 OUT_DIR
"""
import os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ie  # noqa: E402


def main(area, out):
  os.makedirs(out, exist_ok=True)
  img, a, t = ie.render(area)
  img.convert("RGB").save(os.path.join(out, f"{area}-x1.png"))
  alpha = img.getchannel("A")
  print(f"{area}: {a['w']}x{a['h']} cells ({img.width}x{img.height} px), tileset {a['tileset']}, "
        f"{t.count} tiles, alpha {alpha.getextrema()}, doors {sum(s is not None for s in a['sec'])} cells")


if __name__ == "__main__":
  main(sys.argv[1].upper(), sys.argv[2])
