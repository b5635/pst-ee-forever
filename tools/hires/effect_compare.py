# SPDX-License-Identifier: GPL-2.0-or-later
r"""One spell-effect frame, original vs HD, for the options window's before/after slider (hd_effects).
  D:\hires\venv\Scripts\python.exe -I tools/hires/effect_compare.py [BAM] [--frame N] [--bg SHOT --box L,T,R,B] [--out DIR]
Both pictures come from the files, not from the game: the same BAM frame as the game has it (x1, palette, its outline)
and as our .HDS has it (the upscale with the same edge clean-up effects.py build does), scaled to the same size and
blended the same way over the same floor. So nothing differs but the art. Writes DIR/hfx_cmp_{sd,hd}.png (1280x720),
which tools/make_config_media.py turns into data/config_media/hd_effects_{before,after}.jpg."""
import argparse, os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402

import effects as E  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
W, H = 1280, 720


def premul_resize(rgba, size, method):
  """Resize with colour weighted by opacity, so the see-through parts don't bleed black into the edge."""
  a = rgba[..., 3:4].astype(np.float32) / 255
  pm = np.concatenate([rgba[..., :3].astype(np.float32) * a, a * 255], -1)
  out = np.stack([np.asarray(Image.fromarray(pm[..., k]).resize(size, method), np.float32) for k in range(4)], -1)
  return out[..., :3] / 255, np.clip(out[..., 3:4] / 255, 0, 1)  # premultiplied colour 0..1, alpha 0..1


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("bam", nargs="?", default="S056FEXP")  # Fire and Ice: the explosion at its fullest
  ap.add_argument("--frame", type=int, default=-1, help="BAM frame entry; default = the middle drawn frame")
  ap.add_argument("--bg", default=os.path.join(ROOT, "build", "cfgshots", "hfx_SPWI506_day_222_hd.bmp"))
  ap.add_argument("--box", default="1640,680,2280,1040", help="floor patch of the shot, 16:9")
  ap.add_argument("--height", type=int, default=1000, help="px the frame (with its glow margin) is shown at; past 720 its middle is shown")
  ap.add_argument("--out", default=os.path.join(ROOT, "build", "cfgshots"))
  a = ap.parse_args()

  bam, _ = E.load_bam(a.bam)
  cell = E.cell_of(bam)
  drawn = [i for i, f in enumerate(bam.frames) if f.idx.any()]
  i = a.frame if a.frame >= 0 else drawn[len(drawn) // 2]
  f = bam.frames[i]
  up = E.upscaled(a.bam, bam, cell)
  if up is None or i not in up:
    sys.exit(f"effect_compare: {a.bam} frame {i} has no upscale in {E.WORK}")
  hd, _ = E.hd_frame(f, up[i], cell, E.solid(a.bam), E.emits(a.bam))  # what build writes into the .HDS (x4, margin)

  m = E.MARGIN
  sd = np.zeros((f.h + 2 * m, f.w + 2 * m, 4), np.uint8)  # the x1 frame as the game has it, on the same margin
  sd[m:m + f.h, m:m + f.w, :3] = bam.palette[f.idx]
  sd[m:m + f.h, m:m + f.w, 3] = np.where(f.idx > 0, 255, 0)

  z = a.height / sd.shape[0]
  size = (round(sd.shape[1] * z), round(sd.shape[0] * z))
  layers = {"sd": premul_resize(sd, size, Image.BILINEAR), "hd": premul_resize(hd, size, Image.LANCZOS)}

  l, t, r, b = (int(v) for v in a.box.split(","))
  floor = np.asarray(Image.open(a.bg).convert("RGB").crop((l, t, r, b)).resize((W, H), Image.LANCZOS), np.float32) / 255
  floor = floor * 0.35  # night-dark: added light over a bright floor hides the detail of both
  # centred; a frame bigger than the picture is cut to its middle
  sx, sy = max(0, (size[0] - W) // 2), max(0, (size[1] - H) // 2)
  cw, ch = min(size[0], W), min(size[1], H)
  x0, y0 = (W - cw) // 2, (H - ch) // 2
  add = E.emits(a.bam)  # light: the game adds it; a solid thing is laid on top
  os.makedirs(a.out, exist_ok=True)
  for tag, (c, al) in layers.items():
    c, al = c[sy:sy + ch, sx:sx + cw], al[sy:sy + ch, sx:sx + cw]
    pic = floor.copy()
    dst = pic[y0:y0 + ch, x0:x0 + cw]
    dst[:] = dst + c if add else dst * (1 - al) + c
    Image.fromarray(np.round(np.clip(pic, 0, 1) * 255).astype(np.uint8)).save(os.path.join(a.out, f"hfx_cmp_{tag}.png"))
  print(f"effect_compare: {a.bam} frame {i} ({f.w}x{f.h}), shown x{z:.2f}, {'added' if add else 'laid on'}, -> {a.out}")


main()
