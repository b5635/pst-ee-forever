# SPDX-License-Identifier: GPL-2.0-or-later
"""Before / after page for gore_preview (gore_preview.cpp has the build line).

  python -I tools/gore_preview/compare.py floor OUT.rgb          a 960x300 flagstone floor for gore_preview
  python -I tools/gore_preview/compare.py page BEFORE.ppm AFTER.ppm OUT.png [--zoom 2]

The page: the two pictures one above the other with a label each, enlarged by --zoom (nearest neighbour,
so the pixels stay the ones the shader drew). Needs Pillow and numpy.
"""
import argparse

import numpy as np
from PIL import Image, ImageDraw, ImageFont

W, H = 960, 300


def floor(out):
    rng = np.random.default_rng(7)
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    # flagstones: rows of slabs with offset joints, a little uneven, with grain
    row = (y // 46).astype(int)
    xs = x + (row % 2) * 37.0
    slab = (row * 131 + (xs // 74).astype(int) * 17) % 9
    joint = np.minimum(np.minimum(y % 46, 46 - y % 46), np.minimum(xs % 74, 74 - xs % 74))
    base = 0.30 + 0.035 * slab / 8.0
    small = rng.normal(0, 1, (H // 4 + 1, W // 4 + 1))
    grain = np.kron(small, np.ones((4, 4)))[:H, :W] * 0.018 + rng.normal(0, 0.012, (H, W))
    v = base + grain
    v = np.where(joint < 1.5, v * 0.45, v * (0.88 + 0.12 * np.clip(joint / 6.0, 0, 1)))
    rgb = np.stack([v * 1.0, v * 0.9, v * 0.78], axis=-1)
    img = (np.clip(rgb, 0, 1) * 255).astype(np.uint8)
    img[::-1].tofile(out)  # bottom row first: glDrawPixels


def page(before, after, out, zoom):
    a, b = Image.open(before).convert("RGB"), Image.open(after).convert("RGB")
    w, h = a.size
    a, b = a.resize((w * zoom, h * zoom), Image.NEAREST), b.resize((w * zoom, h * zoom), Image.NEAREST)
    pad, label = 12, 44
    page = Image.new("RGB", (w * zoom + 2 * pad, 2 * (h * zoom + label) + 3 * pad), (24, 20, 17))
    d = ImageDraw.Draw(page)
    try:
        font = ImageFont.truetype("DejaVuSans-Bold.ttf", 26)
    except OSError:
        font = ImageFont.load_default()
    for i, (img, title) in enumerate([(a, "Before: circles and ovals"), (b, "After: drops, splats, streaks and shards")]):
        top = pad + i * (h * zoom + label + pad)
        d.text((pad + 4, top + 6), title, fill=(226, 214, 186), font=font)
        page.paste(img, (pad, top + label))
        d.text((pad + 10, top + label + 8), "Flesh", fill=(226, 214, 186), font=font)
        d.text((pad + w * zoom // 2 + 10, top + label + 8), "Bone", fill=(226, 214, 186), font=font)
        d.line([(pad + w * zoom // 2, top + label), (pad + w * zoom // 2, top + label + h * zoom)], fill=(24, 20, 17), width=3)
    page.save(out)


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    f = sub.add_parser("floor")
    f.add_argument("out")
    p = sub.add_parser("page")
    p.add_argument("before")
    p.add_argument("after")
    p.add_argument("out")
    p.add_argument("--zoom", type=int, default=2)
    args = ap.parse_args()
    if args.cmd == "floor":
        floor(args.out)
    else:
        page(args.before, args.after, args.out, args.zoom)


if __name__ == "__main__":
    main()
