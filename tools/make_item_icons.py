# SPDX-License-Identifier: GPL-2.0-or-later
"""Item icons for the enemy items page (docs/enemy-items.html): every ITM row of core/foe_items.h, drawn from the
inventory icon the game gives the item (BAM, frame 0), 64 x 64 with transparency.

  python -I tools/make_item_icons.py
"""
import importlib.util
import re
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "docs" / "assets" / "img" / "items"
sys.path.insert(0, str(ROOT / "tools"))
# re was imported before the path change, so tools/re.py cannot shadow the standard library
import ieres  # noqa: E402

spec = importlib.util.spec_from_file_location("sprite_depth", ROOT / "tools" / "sprite_depth" / "sprite_depth.py")
sprite_depth = importlib.util.module_from_spec(spec)
sys.modules["sprite_depth"] = sprite_depth
spec.loader.exec_module(sprite_depth)


def item_resrefs():
    text = (ROOT / "src" / "core" / "foe_items.h").read_text(encoding="utf-8")
    return re.findall(r'\{"([A-Za-z0-9_]+)", Group::', text)


def item_icon(res):
    local = ROOT / "data" / "override" / f"{res}.ITM"
    d = local.read_bytes() if local.exists() else ieres.read(res, "ITM")
    if not d:
        raise FileNotFoundError(f"{res}.ITM")
    return d[0x3a:0x42].split(b"\0", 1)[0].decode("latin1")


def render(icon):
    bam = sprite_depth.decode_bam(sprite_depth.read_res(icon, "BAM"))
    f = bam.frames[0]
    rgba = np.zeros((f.h, f.w, 4), np.uint8)
    for i in range(256):
        if i == 0:
            continue
        rgba[f.idx == i] = (*bam.palette[i], 255)
    img = Image.fromarray(rgba, "RGBA")
    scale = max(1, min(64 // f.w, 64 // f.h))
    if scale > 1:
        img = img.resize((f.w * scale, f.h * scale), Image.Resampling.NEAREST)
    canvas = Image.new("RGBA", (64, 64), (0, 0, 0, 0))
    canvas.alpha_composite(img, ((64 - img.width) // 2, (64 - img.height) // 2))
    return canvas


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    for res in item_resrefs():
        icon = item_icon(res)
        render(icon).save(OUT / f"{res}.png")
        print(f"{res:10} {icon}.BAM -> {OUT / (res + '.png')}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
