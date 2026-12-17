# SPDX-License-Identifier: GPL-2.0-or-later
r"""The pictures of docs/hd.html (how the HD art was made), from the upscaler's own work files in D:\hires\work:

  D:\hires\venv\Scripts\python.exe -I tools/website_hd.py [--only cuts,area,smear,cutout,recolour,tween,faces,anims]

cuts     a map at x1 with the pieces it is upscaled in and their overlaps (the numbers are batch.py's own)
area     one crop of it, x1 enlarged and x4 (the slider)
smear    an abishai's attack: original, the clip fed as a video, one latent per frame
cutout   a walking frame: original, what the model gives back on floor brown, cut out, cut with the old mask
recolour one upscale, several palettes (recolor_sim.py, the shader's own rules)
faces    clip: five bottom bar faces, the game's 15 frames a second over the HD ones with their in-between frames (60)
anims    clip: a candle, a portal and gears in their map, original over HD, 15 frames a second
tween    two steps of Spiritual Hammer and the picture made between them (hires_motion.lua shots)
"""
import argparse, glob, os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "hires"))
import numpy as np  # noqa: E402
from PIL import Image, ImageDraw, ImageFont  # noqa: E402

Image.MAX_IMAGE_PIXELS = None
WORK = r"D:\hires\work"
LOGS = r"C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\logs"
OUT = os.path.join(HERE, "..", "docs", "assets", "img", "hd")
BONE, GOLD, BACK = (232, 220, 194), (201, 162, 75), (13, 11, 9)
MAP, CROP = "AR0500", (1130, 2540, 480, 270)  # x1 px


def font(px): return ImageFont.truetype(r"C:\Windows\Fonts\pala.ttf", px)


def save(im, name):
  os.makedirs(OUT, exist_ok=True)
  im.convert("RGB").save(os.path.join(OUT, name), quality=86, optimize=True)
  print(name, im.size, os.path.getsize(os.path.join(OUT, name)) // 1024, "KB")


def row(panels, name, gap=10, bar=34):
  """[(label, picture)] side by side, the labels above."""
  h = max(p.height for _, p in panels)
  o = Image.new("RGB", (sum(p.width for _, p in panels) + gap * (len(panels) - 1), h + bar), BACK)
  d, x = ImageDraw.Draw(o), 0
  for label, p in panels:
    d.text((x + 2, 5), label, font=font(21), fill=BONE)
    o.paste(p.convert("RGB"), (x, bar))
    x += p.width + gap
  save(o, name)


def x1_map(area=MAP): return Image.open(os.path.join(WORK, area, f"{area}-x1.png")).convert("RGB")


def cuts():
  import batch, upscale as U
  im = x1_map()
  nx, ny = batch.grid_for(*im.size)
  k = 1280 / im.width
  o = im.resize((1280, round(im.height * k)), Image.LANCZOS).convert("RGBA")
  lay = Image.new("RGBA", o.size)
  d = ImageDraw.Draw(lay)
  xs, ys, m = U.bounds(im.width, nx), U.bounds(im.height, ny), U.MARGIN
  box = [max(0, xs[1] - m), max(0, ys[1] - m), min(im.width, xs[2] + m), min(im.height, ys[2] + m)]
  d.rectangle([v * k for v in box], fill=(*GOLD, 70))  # one piece as the model sees it, and the part of it that is kept
  d.rectangle([xs[1] * k, ys[1] * k, xs[2] * k, ys[2] * k], fill=(0, 0, 0, 0))
  for x in xs[1:-1]: d.line([x * k, 0, x * k, o.height], fill=(*GOLD, 255), width=2)
  for y in ys[1:-1]: d.line([0, y * k, o.width, y * k], fill=(*GOLD, 255), width=2)
  print(f"{MAP}: {im.size}, {nx} x {ny} pieces, {m} px more on each side")
  save(Image.alpha_composite(o, lay), "map_cuts.jpg")


def area():
  x, y, w, h = CROP
  a = x1_map().crop((x, y, x + w, y + h)).resize((1280, 720), Image.BICUBIC)
  b = Image.open(os.path.join(WORK, MAP, f"{MAP}-master-x4.png")).convert("RGB").crop((x * 4, y * 4, (x + w) * 4, (y + h) * 4))
  save(a, "area_before.jpg")
  save(b.resize((1280, 720), Image.LANCZOS), "area_after.jpg")


def smear():
  im = Image.open(os.path.join(WORK, "sample", "each_CAT1GABB.png")).convert("RGB")  # rows: x1, video, held frames, one latent each
  cell = lambda r: im.crop((1536 + 60, 576 * r + 20, 1536 + 600, 576 * r + 480)).resize((420, 358), Image.LANCZOS)
  row([("Original", cell(0)), ("Fed in as a video", cell(1)), ("One latent per frame", cell(3))], "smear.jpg")


def clip_frame(P, name, nth):
  z = np.load((sorted(glob.glob(os.path.join(P.WORK, name + "_??.npz"))) + glob.glob(os.path.join(WORK, "sample", "**", name + ".npz"), recursive=True))[0])
  j = nth % len(z["frame"])
  return P.S.load_bam(name)[0], int(z["frame"][j]), z["rgb"][j], tuple(int(v) for v in z["cell"])


def cutout():
  import sprites as P, recolor_sim as R
  bam, i, up, cell = clip_frame(P, "DRUNNOFB", 3)
  r, g = R.x1(bam, i, cell, bam.palette)
  mask = r != P.NO_REGION
  rgb, alpha = P.matte(up, mask)
  rgb = P.darken_rim(rgb, alpha)
  floor = np.array((120, 112, 92), np.float32)
  on = lambda c, a: (c * a[..., None] + floor * (1 - a[..., None])).clip(0, 255).astype(np.uint8)
  hard = P.big(mask).astype(np.float32)
  ys, xs = np.nonzero(alpha > .3)
  t, l = max(0, ys.min() - 10), max(0, xs.min() - 14)
  h = int((ys.max() - ys.min()) * .62)
  w = int(h * .8)
  mid = (xs.min() + xs.max()) // 2
  l = max(0, mid - w // 2)
  cut = lambda a: Image.fromarray(a).crop((l, t, l + w, t + h)).resize((310, 388), Image.LANCZOS)
  row([("Original", cut(on(P.big(g), hard))), ("Out of the model", cut(up.astype(np.uint8))),
       ("Cut with the old mask", cut(on(up.astype(np.float32), hard))), ("Cut along the new edge", cut(on(rgb, alpha)))], "cutout.jpg")


def recolour():
  import sprites as P, recolor_sim as R
  bam, i, up, cell = clip_frame(P, RECOLOUR, 2)
  r, g = R.x1(bam, i, cell, P.guide_palette(bam))
  rgb, alpha = P.matte(up, r != P.NO_REGION)
  rgb = P.darken_rim(rgb, alpha)
  seg = P.segment(rgb.astype(np.float32), r, g)
  rgb = P.even_borders(rgb, seg, alpha)
  bg = np.array(P.BG, np.float32)
  ys, xs = np.nonzero(alpha > .3)
  box = (max(0, xs.min() - 16), max(0, ys.min() - 12), xs.max() + 16, ys.max() + 12)
  pic = lambda a: (lambda c: c.resize((round(c.width * 400 / c.height), 400), Image.LANCZOS))(Image.fromarray(a.clip(0, 255).astype(np.uint8)).crop(box))
  key = np.array([[90] * 3, [60] * 3, [60] * 3, [60] * 3, [200, 70, 60], [70, 170, 190], [215, 180, 80], [80, 80, 200]], np.float32)
  A = alpha[..., None]
  out = [("Guide colours", pic(rgb * A + bg * (1 - A))), ("Hair, cloth, skin", pic(key[seg] * A + bg * (1 - A)))]
  for k, s in enumerate(("5,72,39,75", "13,37,40,18", "93,34,41,7", "16,91,40,90")):
    p = bam.palette.copy()
    for q, c in enumerate(map(int, s.split(","))): p[128 + 32 * q:160 + 32 * q] = P._pal32[c]
    E = R.x1(bam, i, cell, p)[1]
    o, a = R.v2(rgb, seg, r, g, E, alpha, 4)
    out.append((("In the game", "", "", "")[k], pic(o * a[..., None] + bg * (1 - a[..., None]))))
  row(out, "recolour.jpg")


def tween(tick="096"):
  ims = [Image.open(os.path.join(LOGS, f"motion_SPPR204_{tick}_{n}.bmp")).convert("RGB") for n in ("from", "half", "to")]
  lum = np.asarray(ims[1], int).min(-1)
  lum[: lum.shape[0] // 4], lum[-lum.shape[0] // 4:], lum[:, : lum.shape[1] // 3] = 0, 0, 0  # not the HUD, not Ignus
  ys, xs = np.nonzero(lum > 200)
  cx, cy = int(np.median(xs)), int(np.median(ys))
  k = ims[0].width / 1280
  s = int(52 * k)
  cut = lambda im: im.crop((cx - s, cy - s, cx + s, cy + s)).resize((420, 420), Image.LANCZOS)
  row([("One frame", cut(ims[0])), ("Made in between", cut(ims[1])), ("The next one", cut(ims[2]))], "tween.jpg")


def clip(tag, frames, fps, poster, crf=23):
  """frames: iterable of RGB pictures of one size -> docs/assets/video/<tag>.mp4 and its poster."""
  assets, p = os.path.join(OUT, "..", ".."), None
  for k, im in enumerate(frames):
    if p is None:
      p = subprocess.Popen([r"C:\ffmpeg\bin\ffmpeg.exe", "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{im.width}x{im.height}",
                            "-r", str(fps), "-i", "-", "-c:v", "libx264", "-crf", str(crf), "-preset", "slow", "-pix_fmt", "yuv420p",
                            "-movflags", "+faststart", os.path.join(assets, "video", tag + ".mp4")], stdin=subprocess.PIPE)
    p.stdin.write(im.tobytes())
    if k == poster: im.save(os.path.join(assets, "img", "hero", tag + "_poster.jpg"), quality=86)
  p.stdin.close()
  if p.wait(): sys.exit("ffmpeg failed")
  print(tag, im.size, k + 1, "frames", os.path.getsize(os.path.join(assets, "video", tag + ".mp4")) // 1024, "KB")


def board(width, rows, gap=10, bar=34):
  """An empty picture with two labelled rows of height `rows`: (picture, y of the first, y of the second)."""
  o = Image.new("RGB", (width, 2 * (rows + bar) + gap), BACK)
  d = ImageDraw.Draw(o)
  for y, s in ((0, "Original"), (rows + bar + gap, "HD")): d.text((2, y + 5), s, font=font(21), fill=BONE)
  return o, bar, rows + 2 * bar + gap


def faces(who=("WMPNAM1", "WMPMRT", "WMPANN", "WMPDKK", "WMPFFG"), w=240, h=188, gap=10):
  import portraits as Q
  cast = []
  for n in who:
    old, cyc = Q.face_frames(n)
    new, all_cyc = Q.hd_faces(n)
    rest = cyc[0][:1]
    small = lambda i: Image.fromarray(old[i]).resize((w, h), Image.NEAREST)
    big = lambda k: new[k].convert("RGB").resize((w, h), Image.LANCZOS)
    cast.append(([small(i) for i in rest + cyc[1] + rest for _ in range(Q.TWEEN)], [big(k) for k in all_cyc[11]]))
  wait = 24  # frames at rest before each one; they start one after the other
  total = max(i * 30 + wait + len(a) for i, (a, _) in enumerate(cast)) + wait
  base, y0, y1 = board(len(who) * (w + gap) - gap, h)

  def frames():
    for t in range(total):
      o = base.copy()
      for i, c in enumerate(cast):
        for row, y in zip(c, (y0, y1)):
          k = t - i * 30 - wait
          o.paste(row[k if 0 <= k < len(row) else 0], (i * (w + gap), y))
      yield o
  clip("hd_faces", frames(), 60, 0)


def anims(who=("AR0202F1", "EF01TPRT", "GEARS1"), side=400, gap=10, total=273):
  import area_anims as A
  cast = []
  for n in who:
    up, rows = A.upscaled(n), ([], [])
    cw, ch, _, _ = A.cell_of(n)
    s = min(cw, ch)
    x, y = (cw - s) // 2, (ch - s) // 2
    for i in A.entries(n):
      rows[0].append(Image.fromarray(A.picture(n, i)[0]).crop((x, y, x + s, y + s)).resize((side, side), Image.NEAREST))
      rows[1].append(Image.fromarray(up[i]).crop((x * 4, y * 4, (x + s) * 4, (y + s) * 4)).resize((side, side), Image.LANCZOS))
    cast.append(rows)
  base, y0, y1 = board(len(who) * (side + gap) - gap, side)

  def frames():
    for t in range(total):
      o = base.copy()
      for i, c in enumerate(cast):
        for row, y in zip(c, (y0, y1)): o.paste(row[t % len(row)], (i * (side + gap), y))
      yield o
  clip("hd_candles", frames(), 15, 6, 28)


RECOLOUR = "DWLKHLFB"
ALL = dict(cuts=cuts, area=area, smear=smear, cutout=cutout, recolour=recolour, tween=tween, faces=faces, anims=anims)
if __name__ == "__main__":
  ap = argparse.ArgumentParser()
  ap.add_argument("--only", default=",".join(ALL))
  for n in ap.parse_args().only.split(","): ALL[n]()
