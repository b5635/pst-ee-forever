# SPDX-License-Identifier: GPL-2.0-or-later
r"""Offline model of the recolouring shader (kFsRegions in src/modules/hires/hires_sprites.cpp) on upscaled clips:

  D:\hiresenv\Scripts\python.exe -I tools/hires/recolor_sim.py BAM FRAME OUT.png [--pal 13,37,40,18 ...]

OUT: first column the guide (x1, HD, palette blocks); then one per palette (PAL32.BMP rows for the blocks 4..7, a CRE's
bytes 0x2C..0x2F): the engine's x1 sprite, the version 1 shader, the version 2 one. Prints the hue leak of both: the
99th percentile distance of a body texel's hue to the nearest one the engine draws within 2 x1 px. Exit 1 over LIMIT.
"""
import argparse, glob, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from PIL import Image
from scipy import ndimage as ndi
import sprites as P

LIMIT = 20.0
LUM = P.LUMA
CRES = ["5,72,39,75", "13,37,40,18", "5,86,45,86", "93,34,41,7", "16,91,40,90", "6,84,40,85"]


def x1(bam, i, cell, pal):
  w, h, ax, ay = cell
  f = bam.frames[i]
  ys, xs = np.nonzero(P.S.body_mask(f.idx))
  r, c, ix = np.full((h, w), P.NO_REGION, np.uint8), np.zeros((h, w, 3), np.float32), f.idx[ys, xs]
  r[ys - f.cy + ay, xs - f.cx + ax] = P.used_regions(bam)[ix]
  c[ys - f.cy + ay, xs - f.cx + ax] = pal[ix]
  return r, c


def v2(rgb, seg, r, G, E, alpha, zoom):
  """The shader's picture at `zoom` screen px per x1 px: (colour, alpha). rgb: HD texels, seg: their blocks, r: x1
  blocks, G: the x1 sprite in the guide palette, E: the engine's x1 colours."""
  H, W = r.shape
  rgb, G, E, S4 = rgb.astype(np.float32) / 255, G / 255, E / 255, P.SCALE
  yl, hh, ww = rgb @ LUM, int(H * zoom), int(W * zoom)
  py, px = np.meshgrid((np.arange(hh) + .5) / zoom, (np.arange(ww) + .5) / zoom, indexing="ij")  # x1 units
  cover, y = np.zeros((8, hh, ww)), np.zeros((8, hh, ww))
  for k in range(4):
    ty, tx = ((v + o / zoom) * S4 - .5 for v, o in ((py, .25 if k & 2 else -.25), (px, .25 if k & 1 else -.25)))
    iy, ix = np.floor(ty).astype(int), np.floor(tx).astype(int)
    fy, fx = ty - iy, tx - ix
    for c in range(4):
      qy, qx = (iy + (c >> 1)).clip(0, H * S4 - 1), (ix + (c & 1)).clip(0, W * S4 - 1)
      w = .25 * (fx if c & 1 else 1 - fx) * (fy if c >> 1 else 1 - fy) * alpha[qy, qx]
      for b in np.unique(seg):
        m = w * (seg[qy, qx] == b)
        cover[b] += m
        y[b] += m * yl[qy, qx]
  y /= np.maximum(cover, 1e-5)
  col, got = np.zeros((hh, ww, 3)), np.zeros((hh, ww))
  for b in np.unique(seg):
    ne, ng, nw = np.zeros((hh, ww, 3)), np.zeros((hh, ww)), np.zeros((hh, ww))
    for j in range(-2, 3):
      for i in range(-2, 3):
        qy, qx = np.floor(py).astype(int) + j, np.floor(px).astype(int) + i
        near = np.exp(-((qy + .5 - py) ** 2 + (qx + .5 - px) ** 2) / 2)
        ok = (qy >= 0) & (qy < H) & (qx >= 0) & (qx < W)
        qy, qx = qy.clip(0, H - 1), qx.clip(0, W - 1)
        g = G[qy, qx] @ LUM
        w = near * (ok & (r[qy, qx] == b)) * (np.exp(-(g - y[b]) ** 2 / .02) + 1e-3)
        ne += w[..., None] * E[qy, qx]
        ng += w * g
        nw += w
    has = cover[b] * (nw > 0)
    nw = np.maximum(nw, 1e-12)
    col += has[..., None] * np.clip(ne / nw[..., None] * np.clip((y[b] + .02) / (ng / nw + .02), .5, 1.8)[..., None], 0, 1)
    got += has
  return col / np.maximum(got, 1e-5)[..., None] * 255, cover.sum(0)


def v1(rgb, alpha, r, E):
  """Engine low-pass + HD detail, no blocks."""
  H, W = r.shape
  def low(c, a):
    b = lambda t: ndi.gaussian_filter(t, 1.2, truncate=1.7)
    return np.stack([b(c[..., k] * a) for k in range(3)], -1) / np.maximum(b(a), .02)[..., None]
  a4 = alpha.reshape(H, 4, W, 4).mean((1, 3))
  c4 = (rgb / 255. * alpha[..., None]).reshape(H, 4, W, 4, 3).mean((1, 3)) / np.maximum(a4, .02)[..., None]
  z = lambda a: np.stack([ndi.zoom(a[..., k], 4, order=1, grid_mode=True, mode="nearest") for k in range(3)], -1)
  e, l = z(low(E / 255, (r != P.NO_REGION).astype(np.float32))), z(low(c4, a4))
  return np.clip(e + (rgb / 255. - l) * np.clip((e @ LUM) / np.maximum(l @ LUM, .03), 0, 2)[..., None], 0, 1) * 255


def leak(out, E, r, body):
  hue = lambda a: a - (a @ LUM)[..., None]
  h, s, m, best = hue(out), hue(E), r != P.NO_REGION, np.full(body.shape, 1e9)
  for j in range(-2, 3):
    for i in range(-2, 3):
      sj, mj = np.roll(s, (j, i), (0, 1)), np.roll(m, (j, i), (0, 1))
      best = np.minimum(best, np.where(P.big(mj), ((h - P.big(sj)) ** 2).sum(-1), 1e9))
  return float(np.percentile(np.sqrt(best[body]), 99))


if __name__ == "__main__":
  ap = argparse.ArgumentParser()
  ap.add_argument("bam"); ap.add_argument("frame", type=int); ap.add_argument("out")
  ap.add_argument("--pal", nargs="*", default=CRES)
  ap.add_argument("--zoom", type=float, default=2.15, help="screen px per x1 px (the game at 2560x1440: 2.15)")
  a = ap.parse_args()
  bam, _ = P.S.load_bam(a.bam)
  cell = up = None
  for fn in glob.glob(os.path.join(P.WORK, a.bam + "_??.npz")):
    z = np.load(fn)
    for j in np.nonzero(z["frame"] == a.frame)[0]: up, cell = z["rgb"][j], tuple(int(v) for v in z["cell"])
  if up is None: sys.exit(f"{a.bam} frame {a.frame}: not upscaled")
  r, g = x1(bam, a.frame, cell, P.guide_palette(bam))
  rgb, alpha = P.matte(up, r != P.NO_REGION)
  rgb = P.darken_rim(rgb, alpha)
  seg = P.segment(rgb.astype(np.float32), r, g)
  rgb = P.even_borders(rgb, seg, alpha)
  A, bg, body = alpha[..., None], np.array(P.BG, np.float32), alpha > 0.5
  on = lambda c: c * A + bg * (1 - A)
  flat = lambda c: np.where(P.big(r != P.NO_REGION)[..., None], P.big(c), bg)
  key = np.array([[90] * 3, [0] * 3, [0] * 3, [0] * 3, [230, 60, 60], [60, 200, 230], [230, 200, 60], [60, 60, 230]])
  cols, bad = [[flat(g), on(rgb), key[seg] * A]], False
  for s in a.pal:
    p = bam.palette.copy()
    for k, c in enumerate(map(int, s.split(","))): p[128 + 32 * k:160 + 32 * k] = P._pal32[c]
    E = x1(bam, a.frame, cell, p)[1]
    o1, (o2, a2) = v1(rgb, alpha, r, E), v2(rgb, seg, r, g, E, alpha, a.zoom)
    if a.zoom != P.SCALE:  # the leak check and the sheet are in HD texels
      o2, a2 = (np.asarray(ndi.zoom(v, [A.shape[0] / v.shape[0], A.shape[1] / v.shape[1]] + [1] * (v.ndim - 2), order=0)) for v in (o2, a2))
    l1, l2 = leak(o1, E, r, body), leak(o2, E, r, body)
    bad |= l2 > LIMIT
    print(f"{a.bam}/{a.frame} palette {s}: hue leak v1 {l1:.1f}, v2 {l2:.1f} (limit {LIMIT:.0f})")
    cols.append([flat(E), on(o1), o2 * a2[..., None] + bg * (1 - a2[..., None])])
  Image.fromarray(np.concatenate([np.concatenate(c, 0) for c in cols], 1).clip(0, 255).astype(np.uint8)).save(a.out)
  sys.exit(1 if bad else 0)
