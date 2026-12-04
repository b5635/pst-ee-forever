# SPDX-License-Identifier: GPL-2.0-or-later
"""Look at the creature cut-out shadows without the game: old (hinged at the anchor) over new (ground line).

  python -I tools/shadow_sheet.py OUT.png BAM[:cycle] ... [--dir X,Y[,K]] [--frames N] [--zoom Z]
  python -I tools/shadow_sheet.py gaps [REGEX]      per BAM: how far the shadow misses the feet, px (old, new)

Deaths and get-ups (?DFB*, ?GUP*): the new shadow slides into the body (shadow_fall). Leaps (Annah's DAT2ANNB): it
stays on the floor (shadow_jump).
Mirrors lighting_logic.cpp FindGroundLine / ShadowPoint / LieCurve / LeapCurve (the DLL draws the same mesh on the GPU):
change both together. The small contact patch under each foot and the soft edge are not drawn here.
"""
from __future__ import annotations

import os
import re
import sys

import numpy as np
from PIL import Image, ImageDraw

TOOLS = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.join(TOOLS, "sprite_depth"))
import sprite_depth as sd  # noqa: E402


def frame_axes(dx: float, dy: float, k: float):
  n = (dx * dx + dy * dy) ** 0.5
  gx, gy = (dx / n, dy / n) if n > 1e-4 else (0.0, 1.0)
  lx, ly, wx, wy = k * gx, k * gy * 0.72, gy, -gx * 0.72
  if wx < 0 or (wx == 0 and wy > 0):
    wx, wy = -wx, -wy
  return lx, ly, wx, wy


def ground_line(mask: np.ndarray, cy: int):
  """Per column: y of the ground under the figure (frame px); fade height; how much it stands (0 = hovers)."""
  h, w = mask.shape
  cols = np.where(mask.any(0))[0]
  if len(cols) == 0:
    return None
  low = np.array([h - np.argmax(mask[::-1, c]) for c in cols], float)  # bottom edge of the lowest pixel
  top = float(np.argmax(mask.any(1)))
  lowest, tall = low.max(), low.max() - top
  cap = max(10.0, 0.25 * tall)
  pts = [(c + 0.5, max(b, lowest - cap)) for c, b in zip(cols, low)]
  hull: list[tuple[float, float]] = []
  for p in pts:  # lower hull on screen (y down: the largest y)
    while len(hull) >= 2:
      (ax, ay), (bx, by) = hull[-2], hull[-1]
      if (bx - ax) * (p[1] - ay) - (by - ay) * (p[0] - ax) >= 0:
        hull.pop()
      else:
        break
    hull.append(p)
  xs, ys = zip(*hull)
  g = np.interp(np.arange(w) + 0.5, xs, ys)
  near = cols[low >= lowest - cap]
  fade = max(0.45 * tall, 1.2 * 0.5 * (near[-1] - near[0] + 1), 12.0)
  t = min(1.0, max(0.0, (lowest - cy + 14.0) / 10.0))
  return g, fade, t * t * (3 - 2 * t)


def overlap(a, b):
  """Shared px / px of either of two (mask, cx, cy), laid over each other at their anchors."""
  l, t = max(a[1], b[1]), max(a[2], b[2])
  r = max(m.shape[1] - cx for m, cx, _ in (a, b))
  d = max(m.shape[0] - cy for m, _, cy in (a, b))
  both = np.zeros((2, t + d, l + r), bool)
  for i, (m, cx, cy) in enumerate((a, b)):
    both[i, t - cy:t - cy + m.shape[0], l - cx:l - cx + m.shape[1]] = m
  n = both.any(0).sum()
  return both.all(0).sum() / n if n else 1.0


def pose_low(p):
  m, _, cy = p
  return m.shape[0] - int(np.argmax(m[::-1].any(1))) - cy if m.any() else None


def leap_curve(name, cycles):
  """Per frame how many px the feet are off the floor, from the side view (cycles: every cycle's poses)."""
  n = len(cycles[0])
  if name[1:4].upper() in ("DFB", "GUP", "WLK", "RUN", "STD", "STC") or len(cycles) < 5 or len({len(c) for c in cycles}) > 1:
    return [0.0] * n
  low = [pose_low(p) for p in cycles[len(cycles) // 2]]
  if not low or low[0] is None or low[-1] is None or min(low[0], low[-1]) < -4:
    return [0.0] * n
  base = min(low[0], low[-1])
  rise = [max(0, base - (base if v is None else v)) for v in low]
  if max(rise) < 16:
    return [0.0] * n
  ts = [min(1.0, max(0.0, (r - 4) / 8)) for r in rise]
  return [r * t * t * (3 - 2 * t) for r, t in zip(rise, ts)]


def lie_curve(name, poses):
  """Per frame of a death or get-up: how far down the body is, 0..1 (0 for any other animation)."""
  kind = name[1:4].upper()
  if kind not in ("DFB", "GUP"):
    return [0.0] * len(poses)
  seq = poses[::-1] if kind == "DFB" else poses
  if len(seq) > 1 and (pose_low(seq[-1]) or 0) <= -14:
    return [-1.0] * len(poses)  # floats when it is up (Morte): the plain cut-out all the way
  base = overlap(seq[-1], seq[0]) if len(seq) > 1 else 0.0
  v, out = 1.0, [1.0]
  for p in seq[1:]:
    o = min(1.0, max(0.0, (overlap(p, seq[0]) - base) / max(0.15, 0.8 - base)))
    v = max(v - 0.25, min(v, o))
    out.append(v)
  return out[::-1] if kind == "DFB" else out


def shadow_point(x, y, g, fade, stand, cx, cy, ax, lie=0.0, lift=0.0):
  """Sprite point (frame px) -> floor, relative to the anchor."""
  lx, ly, wx, wy = ax
  gy = np.interp(x, np.arange(len(g)) + 0.5, g)
  t = np.clip((gy - y) / fade, 0, 1)
  if lift > 0:  # nothing touches the floor: the plain cut-out by 12 px up
    a = min(1.0, lift / 12)
    stand = 1 - a * a * (3 - 2 * a)
  k = stand * (1 - t * t * (3 - 2 * t))
  u, z = x - cx, cy - y
  fx, fy = u * wx + z * lx, u * wy + z * ly
  zg = cy - gy - lift  # in a leap: the figure standing lift px lower, moved along the light by that height
  fx, fy = fx + k * (u - (u * wx + zg * lx)), fy + k * (-zg - (u * wy + zg * ly))
  return fx + lie * (u + 6 * lx - fx), fy + lie * (6 * ly - z - fy)


def splat(mask, cx, cy, ax, new, size, org, zoom, lie=0.0, lift=0.0):
  out = np.zeros((size[1] * zoom, size[0] * zoom), bool)
  gl = ground_line(mask, cy)
  if lie < 0:
    gl, lie = (gl[0], gl[1], 0.0), 0.0
  ys, xs = np.where(mask)
  n = 3 * zoom
  for j in range(n):
    for i in range(n):
      x, y = xs + (i + .5) / n, ys + (j + .5) / n
      if new:
        fx, fy = shadow_point(x, y, *gl, cx, cy, ax, lie, lift)
      else:
        keep = cy - y > 0
        x, y = x[keep], y[keep]
        fx, fy = (x - cx) * ax[2] + (cy - y) * ax[0], (x - cx) * ax[3] + (cy - y) * ax[1]
      px, py = np.floor((fx + org[0]) * zoom).astype(int), np.floor((fy + org[1]) * zoom).astype(int)
      ok = (px >= 0) & (py >= 0) & (px < out.shape[1]) & (py < out.shape[0])
      out[py[ok], px[ok]] = True
  return out


def sheet(out, names, direction, count, zoom):
  ax = frame_axes(*direction)
  size, org = (230, 190), (115, 110)
  rows = []
  for spec in names:
    name, _, cyc = spec.partition(":")
    bam, _ = sd.load_bam(name)
    ids = bam.cycle_frames(int(cyc or 0))
    def poses(cycle):
      return [(sd.surface_mask(bam.frames[i].idx), bam.frames[i].cx, bam.frames[i].cy) for i in bam.cycle_frames(cycle)]
    lies = lie_curve(name, poses(int(cyc or 0)))
    lifts = leap_curve(name, [poses(c) for c in range(len(bam.cycles))])
    lifts += [0.0] * (len(ids) - len(lifts))
    pick = sorted({round(i * (len(ids) - 1) / max(1, count - 1)) for i in range(count)})  # first to last frame
    ids = [(ids[i], lies[i], lifts[i]) for i in pick]
    for new in (False, True):
      row = []
      for i, lie, lift in ids:
        f = bam.frames[i]
        m = sd.surface_mask(f.idx)
        im = np.full((size[1] * zoom, size[0] * zoom, 3), (150, 135, 115), np.uint8)
        if m.any():
          im[splat(m, f.cx, f.cy, ax, new, size, org, zoom, lie, lift)] = (60, 50, 45)
          big = np.kron(m, np.ones((zoom, zoom), bool))
          col = np.kron(bam.palette[f.idx], np.ones((zoom, zoom, 1), np.uint8))
          y0, x0 = (org[1] - f.cy) * zoom, (org[0] - f.cx) * zoom
          ys, xs = np.where(big)
          ok = (ys + y0 >= 0) & (xs + x0 >= 0) & (ys + y0 < im.shape[0]) & (xs + x0 < im.shape[1])
          im[ys[ok] + y0, xs[ok] + x0] = col[ys[ok], xs[ok]]
        pic = Image.fromarray(im)
        ImageDraw.Draw(pic).text((4, 4), f"{spec} f{i} {f'new, {max(lie, 0):.0%} down, {lift:.0f} up' if new else 'old'}", fill=(255, 255, 255))
        row.append(np.asarray(pic))
      rows.append(np.concatenate(row, 1))
  wide = max(r.shape[1] for r in rows)
  rows = [np.pad(r, ((0, 0), (0, wide - r.shape[1]), (0, 0))) for r in rows]
  Image.fromarray(np.concatenate(rows, 0)).save(out)


def gaps(pattern):
  """Distance from each ground-touching pixel (within 1 px of the ground line) to where its shadow starts."""
  for name in sorted(sd.read_list()):
    if not re.search(pattern, name):
      continue
    try:
      bam, _ = sd.load_bam(name)
    except Exception:  # noqa: BLE001  a BAM of a mod that is gone
      continue
    old, new = [], []
    for f in bam.frames:
      m = sd.surface_mask(f.idx)
      gl = ground_line(m, f.cy) if m.any() else None
      if not gl or gl[2] < 1:
        continue
      g = gl[0]
      low = np.where(m.any(0), m.shape[0] - np.argmax(m[::-1], 0), -99)
      for c in np.where(low >= g - 1)[0]:
        for a in (frame_axes(0.9485, 0.3168, 0.95), frame_axes(0.6, 0.8, 0.95), frame_axes(-1, 0, 0.95)):
          x, y = c + 0.5, float(g[c])
          fx, fy = (x - f.cx) * a[2] + (f.cy - y) * a[0], (x - f.cx) * a[3] + (f.cy - y) * a[1]
          old.append(np.hypot(fx - (x - f.cx), fy - (y - f.cy)))
          fx, fy = shadow_point(x, y, *gl, f.cx, f.cy, a)
          new.append(np.hypot(fx - (x - f.cx), fy - (y - f.cy)))
    if old:
      print(f"{name}: old median {np.median(old):.1f} p95 {np.percentile(old, 95):.1f}, new max {max(new):.2f} px")


def main(argv):
  if argv and argv[0] == "gaps":
    return gaps(argv[1] if len(argv) > 1 else "STD|WLK")
  opt = {"--dir": "0.9485,0.3168,0.95", "--frames": "6", "--zoom": "2"}
  names = []
  it = iter(argv)
  for a in it:
    if a in opt:
      opt[a] = next(it)
    else:
      names.append(a)
  if len(names) < 2:
    sys.exit(__doc__)
  d = [float(v) for v in opt["--dir"].split(",")]
  sheet(names[0], names[1:], (d[0], d[1], d[2] if len(d) > 2 else 0.95), int(opt["--frames"]), int(opt["--zoom"]))


if __name__ == "__main__":
  main(sys.argv[1:])
