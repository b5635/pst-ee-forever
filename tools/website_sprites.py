# SPDX-License-Identifier: GPL-2.0-or-later
r"""Stitch the raw sprite files into original-vs-HD animation strips for the website.

  python -I tools/website_sprites.py            rebuild every subject in SUBJECTS
  python -I tools/website_sprites.py --only TAG

For each subject: the BAM as the engine has it (sprite_depth decoder, x1 palette) over the
HDS the mod deploys (assets/hires/{sprites,effects}/<NAME>.HDS, BC3 x4, decoded with Pillow),
stacked per frame - original on top, HD below - at the same on-screen size, so the pixel grid
of the original next to the upscaled art. Writes docs/assets/img/sprites/<tag>_sheet.png
(all frames in a row) and docs/assets/video/<tag>.mp4 + poster, so the compare page can play
the raw animation next to itself.
"""
import argparse
import io
import os
import struct
import subprocess
import sys

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "sprite_depth"))
sys.path.append(os.path.dirname(os.path.abspath(__file__)))
import numpy as np  # noqa: E402
from PIL import Image, ImageDraw, ImageFont  # noqa: E402

import packing  # noqa: E402
import sprite_depth as sd  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAME = r"C:\GOG Games\Planescape Torment - Enhanced Edition"
IMG = os.path.join(ROOT, "docs", "assets", "img", "sprites")
VID = os.path.join(ROOT, "docs", "assets", "video")
FFMPEG = r"C:\ffmpeg\bin\ffmpeg.exe"

# tag, BAM, folder under assets/hires, caption
SUBJECTS = [
    ("tno_fist", "DAT1NOFB", "sprites", "The Nameless One, fists - attack cycle"),
    ("annah_leap", "DAT2ANNB", "sprites", "Annah's leap - the 49 px jump the shadow has to follow"),
    ("ignus", "CAT1IGYB", "sprites", "Ignus - the party's own light source"),
    ("tno_run", "DRUNNOFB", "sprites", "The Nameless One, running - the cycle the interpolation smooths"),
    ("fire_ice", "S056FEXP", "effects", "Fire and Ice - the explosion at its fullest"),
]

BG = (26, 21, 15)
LINE = (201, 162, 75)
BONE = (232, 220, 194)
BAR = 30


def dds_header(fh4, fw4):
    """DDS header for the x4 picture the BC3 blocks describe (Pillow decodes to those dims)."""
    h = bytearray(128)
    h[0:4] = b"DDS "
    struct.pack_into("<IIIII", h, 4, 124, 0x81007, fh4, fw4, fw4 * fh4 * 4)
    struct.pack_into("<II", h, 76, 32, 0x4)
    h[84:88] = b"DXT5"
    struct.pack_into("<I", h, 88, 32)
    return bytes(h)


def load_hds(path):
    """{frame index: (w, h, margin, at, ln)}, the file bytes and the x4 scale."""
    d = open(path, "rb").read()
    magic, ver, scale, margin, nf, nc, o_fr, o_cy, o_lu, nl, crc = struct.unpack_from("<4sHBBHHIIIII", d, 0)
    out = {}
    for i in range(nf):
        w, h, cx, cy, at, ln = struct.unpack_from("<HHhhII", d, o_fr + i * 16)
        out[i] = (w, h, margin, at, ln)
    return d, out, margin, scale


def hd_rgba(d, entry, margin, scale):
    """The deployed frame as RGBA at x4 (w+2m)*scale x (h+2m)*scale, or None when absent."""
    w, h, _m, at, ln = entry
    if not at:
        return None
    blob = packing.unpack(d[at:at + ln])
    fw, fh = (w + 2 * margin) * scale, (h + 2 * margin) * scale
    img = Image.open(io.BytesIO(dds_header(fh, fw) + blob[:fw * fh // 16 * 16]))
    img.load()
    return np.asarray(img.convert("RGBA"))


def orig_rgba(bam, f, excl=()):
    """The frame as the engine has it, optionally without the floor-shadow entries: the HD
    files carry the figure only (the lighting module owns the shadow in game), so the
    comparison strips drop the blob too or the HD half looks shrunken."""
    a = np.zeros((f.h, f.w, 4), np.uint8)
    a[..., :3] = bam.palette[f.idx]
    keep = f.idx > 0
    for e in excl:
        keep &= f.idx != e
    a[..., 3] = np.where(keep, 255, 0)
    return a


def shadow_entries(name, bam):
    """Palette entries that are the floor shadow (not the figure), per sprite_depth's rules."""
    r = sd.find_shadow(name, bam)
    if r is None:
        return (1,)
    if r[0]:
        return (1, r[0]) if r[1] == 0 else (r[0],)
    return () if r[1] == 1 else (r[1],)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", default=None)
    a = ap.parse_args()
    os.makedirs(IMG, exist_ok=True)
    os.makedirs(VID, exist_ok=True)
    for tag, bam_name, folder, caption in SUBJECTS:
        if a.only and a.only != tag:
            continue
        hds_path = os.path.join(GAME, "pst_forever", "assets", "hires", folder, bam_name + ".HDS")
        if not os.path.exists(hds_path):
            print(f"{tag}: no deployed HDS ({bam_name})")
            continue
        bam, _raw = sd.load_bam(bam_name)
        excl = shadow_entries(bam_name, bam)
        d, table, margin, scale = load_hds(hds_path)
        cyc = max(range(len(bam.cycles)), key=lambda c: bam.cycles[c][0])
        frames = bam.cycle_frames(cyc)
        font = ImageFont.load_default(size=15)

        src = []
        for i in frames:
            f = bam.frames[i]
            hd = hd_rgba(d, table[i], margin, scale) if i in table else None
            if hd is None:
                continue
            src.append((i, f, hd))
        if not src:
            print(f"{tag}: no frames with an upscale")
            continue

        # One scale and one canvas for the whole cycle. A per-frame zoom made every frame a
        # different size, and the video encoder then scaled frames against each other: the
        # labels and the figures swam while the loop played.
        fw_max = max(f.w + 2 * margin for _i, f, _hd in src)
        fh_max = max(f.h + 2 * margin for _i, f, _hd in src)
        z = max(1, min(4, 420 // fw_max))
        # the foot line sits low enough that no frame's anchor puts its top edge off the row
        cy_max = max(f.cy for _i, f, _hd in src)
        RH = fh_max * z + 32
        W = fw_max * z + 16
        H = 2 * RH + BAR
        y0 = RH + BAR
        foot1, foot2 = 12 + (cy_max + margin) * z, y0 + 12 + (cy_max + margin) * z
        font = ImageFont.load_default(size=15)

        picked = []
        for i, f, hd in src:
            fw, fh = f.w + 2 * margin, f.h + 2 * margin
            og = Image.fromarray(orig_rgba(bam, f, excl)).resize((f.w * z, f.h * z), Image.NEAREST)
            hdi = Image.fromarray(hd).resize((fw * z, fh * z), Image.LANCZOS)
            canvas = Image.new("RGBA", (W, H), BG + (255,))
            # anchor on the frame's own foot point, so a leap or a run keeps its real motion
            x0 = W // 2 - f.cx * z
            canvas.paste(og, (x0, foot1 - f.cy * z), og)
            canvas.paste(hdi, (x0 - margin * z, foot2 - f.cy * z - margin * z), hdi)
            dr = ImageDraw.Draw(canvas)
            dr.line([(0, RH + 4), (W, RH + 4)], fill=LINE + (200,), width=1)
            dr.text((6, 4), "ORIGINAL x1", font=font, fill=BONE + (255,))
            dr.text((6, RH + 10), "HD x4 (deployed .HDS)", font=font, fill=BONE + (255,))
            picked.append(canvas)

        # video + poster
        tmp = os.path.join(ROOT, "build", "rec", "website", f"spr_{tag}")
        os.makedirs(tmp, exist_ok=True)
        for k, p in enumerate(picked):
            p.convert("RGB").save(os.path.join(tmp, f"f{k:03d}.png"))
        mp4 = os.path.join(VID, f"{tag}.mp4")
        subprocess.run([FFMPEG, "-y", "-v", "error", "-framerate", "12", "-i",
                        os.path.join(tmp, "f%03d.png"), "-vf", "scale=trunc(iw/2)*2:trunc(ih/2)*2",
                        "-c:v", "libx264", "-crf", "30", "-preset", "medium",
                        "-pix_fmt", "yuv420p", "-movflags", "+faststart", mp4], check=True)
        subprocess.run([FFMPEG, "-y", "-v", "error", "-ss", str(len(picked) / 24.0), "-i", mp4,
                        "-frames:v", "1", "-q:v", "5",
                        os.path.join(ROOT, "docs", "assets", "img", "hero", f"{tag}_poster.jpg")],
                       check=True)
        print(f"{tag}: {len(picked)} frames, cycle {cyc}")


if __name__ == "__main__":
    main()