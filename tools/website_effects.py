# SPDX-License-Identifier: GPL-2.0-or-later
r"""Before/after cards for the effects-process section of compare.html.

  python -I tools/website_effects.py            rebuild every subject in EFFECTS

One picture per spell-effect BAM: the frame as the engine has it (sprite_depth decoder,
enlarged with nearest-neighbour so the pixel grid shows) next to the frame the mod deploys
(the .HDS x4 picture, laid down with the same filter the shader's low-pass matches), same
height, labelled. The settings differ per asset - that is the point of the section.
"""
import argparse
import os
import sys

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "sprite_depth"))
sys.path.append(os.path.dirname(os.path.abspath(__file__)))
import numpy as np  # noqa: E402
from PIL import Image, ImageDraw, ImageFont  # noqa: E402

import sprite_depth as sd  # noqa: E402
import website_sprites as WS  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "docs", "assets", "img", "effects")
GAME = r"C:\GOG Games\Planescape Torment - Enhanced Edition"
H = 340          # px the two panels share
PAD = 18
BAR = 34
BG = (26, 21, 15)
LINE = (201, 162, 75)
BONE = (232, 220, 194)
DIM = (150, 138, 116)

# tag, BAM, label under the picture
EFFECTS = [
    ("fire_ice", "S056FEXP", "Fire and Ice, at its fullest - an emitter: bloom and light at run time"),
    ("ice_missile", "S056ICBM", "the ice half of the same family - missile, frame by frame"),
    ("ice_trail", "S056ITRL", "solid ice: crisp outline, never a soft halo (the glow list says so)"),
    ("fire_burst", "S056FRBL", "the burst that opens the spell - light and transparency together"),
]


def panel(rgba, height, nearest):
    """rgba (h, w, 4) to a `height`-tall panel, pixel grid kept or smoothed."""
    im = Image.fromarray(rgba)
    w = max(1, round(im.width * height / im.height))
    return im.resize((w, height), Image.NEAREST if nearest else Image.LANCZOS)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", default=None)
    a = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    font = ImageFont.load_default(size=15)
    for tag, bam_name, caption in EFFECTS:
        if a.only and a.only != tag:
            continue
        hds = os.path.join(GAME, "pst_forever", "assets", "hires", "effects", bam_name + ".HDS")
        if not os.path.exists(hds):
            print(f"{tag}: no deployed HDS")
            continue
        bam, _ = sd.load_bam(bam_name)
        d, table, margin, scale = WS.load_hds(hds)
        cyc = max(range(len(bam.cycles)), key=lambda c: bam.cycles[c][0])
        drawn = [i for i in bam.cycle_frames(cyc) if bam.frames[i].idx.any()]
        i = drawn[len(drawn) // 2]
        f = bam.frames[i]
        hd = WS.hd_rgba(d, table[i], margin, scale)
        if hd is None:
            print(f"{tag}: frame {i} has no upscale")
            continue
        # the .HDS frame carries a one-pixel margin around the art: crop it off so both
        # panels show the effect itself at the same size, not the effect plus a border
        fh4, fw4 = hd.shape[:2]
        hd = hd[margin * scale:fh4 - margin * scale, margin * scale:fw4 - margin * scale]
        og = WS.orig_rgba(bam, f)
        p1, p2 = panel(og, H, True), panel(hd, H, False)
        W = p1.width + p2.width + PAD * 3
        canvas = Image.new("RGBA", (W, H + BAR + PAD * 2), BG + (255,))
        dr = ImageDraw.Draw(canvas)
        x = PAD
        for p, lab in ((p1, "Vanilla x1"), (p2, "HD x4")):
            canvas.paste(p, (x, PAD), p)
            dr.rectangle([x - 1, PAD - 1, x + p.width, PAD + p.height], outline=LINE + (120,), width=1)
            dr.text((x, PAD + p.height + 8), lab, font=font, fill=DIM + (255,))
            x += p.width + PAD
        canvas.convert("RGB").save(os.path.join(OUT, f"{tag}.png"))
        print(f"{tag}: {bam_name} frame {i} ({f.w}x{f.h}) -> {W}px wide")


if __name__ == "__main__":
    main()