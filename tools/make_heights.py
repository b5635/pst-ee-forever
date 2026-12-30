# SPDX-License-Identifier: GPL-2.0-or-later
"""Makes an area's lighting maps (height.bin, normal.bin, ao.bin) from its picture with MoGe-3, a depth and normal model.

  E:/pst-depth/venv/Scripts/python.exe -P tools/make_heights.py AR0200 [AR0400 ..] [--out DIR] [--review DIR] [--install [--backup DIR]]

Why not GemRB's tools/lighting/depth.py: it fitted every 1036 px tile to the floor on its own, so neighbours disagreed about slopes and each
overlap was a rectangle in the light (AR0200, the cones of the bar); parts it got wrong were filled in by search-map column.
Here the whole area goes through the model once and gets ONE scale from the floor, so there is nothing to disagree. Overlapping tiles only add
fine detail (what is left after taking their own blur away). The normals are the model's own, not worked out from the heights.

Geometry (same as the shader's): h = screen px above the floor point below. Along the view, floor changes by 1 a row and a wall by
1 + T a px of h, so d = -y - h * (1 + T). The camera looks down with sin = 0.75.
Default output: build/heights/AREA. Needs D:/hires/work/AREA/AREA-x1.png (tools/hires/area_x1.py). The model's weights are CC BY-NC-SA.
"""
import argparse, os, shutil, sys, time

import cv2
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)  # append: tools/re.py must not hide the real re
import packing
import smooth_heights as sh

MODEL_DIR = os.environ.get("PSTF_DEPTH_DIR", "E:/pst-depth")
GEMRB = os.environ.get("PSTF_GEMRB_LIGHTING", "D:/gemrb/tools/lighting")
ART = "D:/hires/work"
ENCOUNTERS = "E:/pst-mapgen/hd"
SIN, COS = 0.75, (1 - 0.75 ** 2) ** 0.5
T1 = 1 + SIN ** 2 / COS ** 2
VIEW = COS / SIN  # px along the view for one floor row
UNIT, TEXEL, TOP = 0.0625, 2, 1024.0


# --- pure parts (tests/tools/test_make_heights.py) ---------------------------------------------------------------------------------
def starts(n, tile, over):
  if n <= tile: return [0]
  k = int(np.ceil((n - over) / (tile - over)))
  return sorted({int(round(i * (n - tile) / (k - 1))) // 2 * 2 for i in range(k)})


def window(h, w, at_top, at_bottom, at_left, at_right):
  """Smooth weights of a tile: 0 at an edge that has a neighbour, 1 at the picture's edge."""
  def ramp(n, a, b):
    t = (np.arange(n, dtype=np.float32) + 0.5) / n
    r = np.ones(n, np.float32)
    if not a: r *= np.clip(t * 4, 0, 1)
    if not b: r *= np.clip((1 - t) * 4, 0, 1)
    return r * r * (3 - 2 * r)
  return ramp(h, at_top, at_bottom)[:, None] * ramp(w, at_left, at_right)[None] + 1e-6


def blur(a, sigma):
  """Gaussian; big ones on a smaller picture."""
  k = max(1, int(sigma // 4))
  if k == 1: return cv2.GaussianBlur(a, (0, 0), sigma, borderType=cv2.BORDER_REPLICATE)
  s = cv2.resize(a, (max(2, a.shape[1] // k), max(2, a.shape[0] // k)), interpolation=cv2.INTER_AREA)
  s = cv2.GaussianBlur(s, (0, 0), sigma / k, borderType=cv2.BORDER_REPLICATE)
  return cv2.resize(s, (a.shape[1], a.shape[0]), interpolation=cv2.INTER_LINEAR)


def fit_floor(near, y, floor):
  """(a, c) of d = a * near + c with d = -y on the floor (Huber)."""
  ys, xs = np.nonzero(floor)
  k = max(1, len(ys) // 200000)
  ys, xs = ys[::k], xs[::k]
  A = np.stack([near[ys, xs], np.ones(len(ys))], 1).astype(np.float64)
  t, w = -y[ys, xs].astype(np.float64), np.ones(len(ys))
  for _ in range(8):
    b = np.linalg.lstsq(A * w[:, None], t * w, rcond=None)[0]
    w = np.sqrt(np.minimum(1, 8 / np.maximum(np.abs(A @ b - t), 1e-6)))
  return b


def tilt(n, floor):
  """The turn that makes the walkable ground face up again: over black (bridges, AR0208) the model gets the camera's angle wrong."""
  if floor.sum() < 500: return np.eye(3, dtype=np.float32)
  a = np.median(n[floor], axis=0).astype(np.float64)
  a /= np.linalg.norm(a)
  v, c = np.cross(a, (0, 0, 1)), a[2]
  if c < 0.3: raise ValueError(f"the ground does not face up ({a.round(2)})")
  k = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
  return (np.eye(3) + k + k @ k / (1 + c)).astype(np.float32)


def fit_plane(near, y, floor):
  """As fit_floor with the game camera's own scale, and the wrong tilt taken out as a plane: d = near * a + plane."""
  a = -1 / VIEW
  ys, xs = np.nonzero(floor)
  k = max(1, len(ys) // 200000)
  ys, xs = ys[::k], xs[::k]
  A = np.stack([np.ones(len(ys)), xs / 1000, ys / 1000], 1)
  t, w = -y[ys, xs].astype(np.float64) - a * near[ys, xs], np.ones(len(ys))
  for _ in range(8):
    b = np.linalg.lstsq(A * w[:, None], t * w, rcond=None)[0]
    w = np.sqrt(np.minimum(1, 8 / np.maximum(np.abs(A @ b - t), 1e-6)))
  gy, gx = np.mgrid[0:near.shape[0], 0:near.shape[1]].astype(np.float32) / 1000
  return a, (b[0] + b[1] * gx + b[2] * gy).astype(np.float32)


def true_floor(floor, normal, width=11):
  """The search map calls ground behind a roof walkable, and it shows through every gap between two wall polygons. Real floor is wide
  and faces up. normal: area normals at the mask's size."""
  up = cv2.GaussianBlur(normal[..., 2], (0, 0), 2) > 0.8
  return cv2.morphologyEx((floor & up).astype(np.uint8), cv2.MORPH_OPEN, np.ones((width, width), np.uint8)).astype(bool)


def level(h, floor, sigmas=(24, 64, 192, 600)):
  """Takes the slow error out: the height the floor came out at, spread smoothly under everything between."""
  f = floor.astype(np.float32)
  low = np.float32(np.median(h[floor]))
  for s in reversed(sigmas):
    den = blur(f, s)
    num = blur(np.where(floor, h - low, 0).astype(np.float32), s)
    low = low + num / (den + 0.02)
  return h - low


def ground(h, normal, floor):
  """0 on the floor, and flat ground beside it that came out a few px high goes down to it, without an edge."""
  dist = cv2.distanceTransform((~floor).astype(np.uint8), cv2.DIST_L2, 5)
  h = np.clip(h, 0, TOP) * np.clip(dist / 4, 0, 1)
  t = np.clip((h - 4) / 12, 0, 1)
  t = t * t * (3 - 2 * t)
  up = np.clip((normal[..., 2] - 0.75) / 0.2, 0, 1)
  h = h * (1 - up * (1 - t))
  n = normal.copy()
  n[..., :2] *= (0.4 + 0.6 * np.maximum(t, 1 - up))[..., None]  # painted cracks in the floor: less of them
  n = np.where(floor[..., None], n * np.array([0.4, 0.4, 1], np.float32), n)
  return h.astype(np.float32), unit(n)


def black(rgb):
  """Black patches at least 9 texels wide."""
  return cv2.morphologyEx((rgb.max(-1) <= 8).astype(np.uint8), cv2.MORPH_OPEN, np.ones((9, 9), np.uint8)).astype(bool)


def useless_walkmap(floor, dark):
  """Some areas have a search map that calls everything walkable, the black round the room too (AR3017), or hardly anything (AR1601, AR3008)."""
  return floor.mean() < 0.02 or (dark.mean() > 0.1 and (floor & dark).sum() > 0.5 * dark.sum())


def void(rgb, floor, h, least=3000):
  """The black nothing round an indoor area: big black patches (one value per texel). The model makes up shapes there. A black patch inside
  the area that stands up is the top of a wall and keeps its height: the shader lets light pass the void."""
  dark = (rgb.max(-1) <= 8) & ~floor
  dark = cv2.morphologyEx(dark.astype(np.uint8), cv2.MORPH_OPEN, np.ones((9, 9), np.uint8))
  count, label, stat, _ = cv2.connectedComponentsWithStats(dark, connectivity=4)
  edge = set(np.unique(np.concatenate([label[0], label[-1], label[:, 0], label[:, -1]])))
  keep = np.zeros(count, bool)
  for i in range(1, count):
    if stat[i, cv2.CC_STAT_AREA] >= least: keep[i] = i in edge or np.median(h[label == i]) < 24
  return keep[label]


def unit(n): return n / np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)


def to_area(n):
  """Camera normals (x right, y down, z away) as the shader's: floor (0,0,1), a wall facing the camera (0,1,0), in its px units."""
  w = np.stack([n[..., 0], (SIN * n[..., 1] - COS * n[..., 2]) / SIN, (-COS * n[..., 1] - SIN * n[..., 2]) / COS], -1)
  return unit(w.astype(np.float32))


# --- the model ---------------------------------------------------------------------------------------------------------------------
class Net:
  def __init__(self, name):
    sys.path.insert(0, os.path.join(MODEL_DIR, "MoGe"))
    import torch
    from moge.model.v3 import MoGeModel
    load = torch.load
    torch.load = lambda *a, **k: load(*a, **{**k, "weights_only": True})  # a pickle: take tensors only
    self.torch = torch
    self.m = MoGeModel.from_pretrained(os.path.join(MODEL_DIR, name + ".pt")).cuda().eval()
    torch.load = load

  def run(self, rgb, size, tokens=3600):
    """(nearness in px of the picture, camera normals) at size (w, h)."""
    x = self.torch.from_numpy(np.ascontiguousarray(rgb)).permute(2, 0, 1).float() / 255
    r = self.m.infer(x, num_tokens=tokens, apply_mask=False, use_fp16=True)
    z, n = r["depth"].float().cpu().numpy(), r["normal"].float().cpu().numpy()
    z = np.nan_to_num(z, nan=float(np.nanmedian(z)))
    near = -(z / np.median(z) - 1) * float(r["intrinsics"][0, 0])  # in picture widths
    return cv2.resize(near.astype(np.float32), size, interpolation=cv2.INTER_AREA), cv2.resize(n, size, interpolation=cv2.INTER_AREA)


def geometry(net, rgb, floor, tile=1000, over=400, detail=24):
  """Heights and normals, one value per 2 px."""
  H, W = rgb.shape[:2]
  h2, w2 = H // 2, W // 2
  k = min(1.0, 1600 / max(H, W))
  near, n = net.run(cv2.resize(rgb, None, fx=k, fy=k, interpolation=cv2.INTER_AREA), (w2, h2))
  y = np.repeat(np.arange(h2, dtype=np.float32)[:, None] * 2, w2, 1)
  n = to_area(n)
  dark = black(cv2.resize(rgb, (w2, h2), interpolation=cv2.INTER_AREA))
  if useless_walkmap(floor, dark): floor, turn = ~dark & (n[..., 2] > 0.9), np.eye(3)
  else: turn = tilt(n, cv2.erode(floor.astype(np.uint8), np.ones((11, 11), np.uint8)).astype(bool))
  n = (n @ turn.T).astype(np.float32)
  floor = true_floor(floor, n)
  if floor.mean() < 0.01: raise ValueError("too little floor to take the scale from")
  a, c = fit_floor(near * W, y, floor)
  if not 0.75 < -a * VIEW < 1.3: a, c = fit_plane(near * W, y, floor)
  d = (a * near * W + c).astype(np.float32)
  miss = float(np.median(np.abs(d + y)[floor]) / T1)
  if max(H, W) > tile * 1.2:
    dd, nn = np.zeros_like(d), np.zeros_like(n)
    ww = np.zeros_like(d)
    for y0 in starts(H, tile, over):
      for x0 in starts(W, tile, over):
        th, tw = min(tile, H - y0), min(tile, W - x0)
        size = (min(tw // 2, w2 - x0 // 2), min(th // 2, h2 - y0 // 2))
        box = np.s_[y0 // 2:y0 // 2 + size[1], x0 // 2:x0 // 2 + size[0]]
        tn, tm = net.run(cv2.resize(rgb[y0:y0 + th, x0:x0 + tw], None, fx=1.5, fy=1.5, interpolation=cv2.INTER_CUBIC), size)
        g = d[box]
        s = np.polyfit(tn[::4, ::4].ravel(), g[::4, ::4].ravel(), 1)
        td = (tn * s[0] + s[1]).astype(np.float32)
        wt = window(size[1], size[0], y0 == 0, y0 + th >= H, x0 == 0, x0 + tw >= W)
        dd[box] += wt * np.clip(detailed(td, g, detail), -24, 24)
        nn[box] += wt[..., None] * to_area(tm)
        ww[box] += wt
    d = d + dd / ww
    nn = unit(nn / ww[..., None])
    n = unit(nn - blur(nn, detail) + blur(n, detail))  # the slopes from the whole picture, the relief from the tiles
  return (-y - d) / T1, n, floor, (a, miss, np.degrees(np.arccos(min(1, turn[2, 2]))))


def detailed(td, g, sigma):
  """What the tile knows beyond the whole picture. Beside a jump in depth the two edges never line up: nothing is added there."""
  diff = td - g
  extra = diff - blur(diff, sigma)
  jump = np.abs(cv2.Laplacian(cv2.GaussianBlur(g, (0, 0), 1.5), cv2.CV_32F))
  return extra * (1 - np.clip(cv2.dilate(jump, np.ones((9, 9))) / 6, 0, 1))


# --- files -------------------------------------------------------------------------------------------------------------------------
def head(magic, w, h, unit_, mark=b"\0" * 4):
  import struct
  return struct.pack("<4sIIIIf", magic, 1, w, h, TEXEL, unit_) + mark + b"\0" * 4


def area_masks(area, H, W):
  sys.path.insert(1, GEMRB)
  from pathlib import Path
  import common, extract, ie_formats, surface
  idx = ie_formats.ResourceIndex(Path(packing.GAME), common.BIF_CACHE)
  walls, doors, _, _ = common.read_wed_polygons(idx.get(area, "wed"))
  walk = np.isin(common.decode_indices(idx.get(common.map_resref(area, "SR"), "bmp"), "search map"), list(common.walkable_set()))
  floor = common.make_floor_mask(walk, common.fill_mask(H, W, walls + doors), np.full((H, W), 255, np.uint8))
  lm = extract.decode_bmp(idx.get(common.map_resref(area, "LM"), "bmp"))[:, :, :3].astype(np.float32) / 255
  return floor, lm, surface


def picture(area):
  """The area at the game's size: from the HD areas' work folder, else the Encounters mod's 4x picture made smaller."""
  p, x4 = f"{ART}/{area}/{area}-x1.png", f"{ENCOUNTERS}/{area}-x4.png"
  if os.path.exists(p): return cv2.imread(p)[..., ::-1]
  if not os.path.exists(x4): raise FileNotFoundError(f"no picture of {area}: {p}, {x4}")
  return cv2.resize(cv2.imread(x4), None, fx=0.25, fy=0.25, interpolation=cv2.INTER_AREA)[..., ::-1]


def make(net, area, out, review):
  t = time.time()
  rgb = picture(area)
  H, W = rgb.shape[:2]
  floor_full, lm, surface = area_masks(area, H, W)
  floor = floor_full[:H // 2 * 2:2, :W // 2 * 2:2] & floor_full[1:H // 2 * 2:2, 1:W // 2 * 2:2]
  h, n, floor, (a, miss, turned) = geometry(net, rgb, floor)
  h, n = ground(level(h, floor), n, floor)
  nothing = void(cv2.resize(rgb, (h.shape[1], h.shape[0]), interpolation=cv2.INTER_AREA), floor, h)
  h[nothing] = 0  # no shade from it on the room's edge
  ao = surface.compute_ao(cv2.resize(h, (W, H), interpolation=cv2.INTER_LINEAR), floor_full, lm)
  h[nothing], n[nothing] = TOP, (0, 0, 1)  # as the old maps had it: no fog and no rain there
  hh, ww = h.shape
  os.makedirs(out, exist_ok=True)
  q = np.clip(np.rint(h / UNIT), 0, 65535).astype("<u2")
  files = {"height.bin": head(b"GLH1", ww, hh, UNIT, sh.MARK) + q.tobytes(),  # marked: smooth_heights.py leaves it alone
           "normal.bin": head(b"GLN1", ww, hh, 1.0) + np.clip(np.rint((n * 0.5 + 0.5) * 255), 0, 255).astype(np.uint8).tobytes(),
           "ao.bin": head(b"GLA1", ao.shape[1], ao.shape[0], 1.0) + np.clip(np.rint(ao * 255), 0, 255).astype(np.uint8).tobytes()}
  for name, raw in files.items():
    blob = packing.pack(raw)
    if packing.unpack(blob) != raw: raise ValueError("packing check failed")
    sh.save(os.path.join(out, name), blob)
  if review:
    os.makedirs(review, exist_ok=True)
    pic = cv2.resize(rgb, (ww, hh), interpolation=cv2.INTER_AREA)[..., ::-1]
    hv = cv2.applyColorMap(np.clip(h / 2, 0, 255).astype(np.uint8), cv2.COLORMAP_TURBO)
    nv = np.clip((n * 0.5 + 0.5) * 255, 0, 255).astype(np.uint8)[..., ::-1]
    sheet = np.hstack([pic, hv, nv])
    f = min(1, 2400 / sheet.shape[1])
    cv2.imwrite(f"{review}/{area}.png", cv2.resize(sheet, None, fx=f, fy=f, interpolation=cv2.INTER_AREA))
  return f"scale {-a * VIEW:.2f} (1 = as the game's camera), turned {turned:.0f} deg, floor off by {miss:.0f} px before levelling, void {nothing.mean():.0%}, highest {np.percentile(h[~nothing], 99.9):.0f} px, {time.time() - t:.0f} s"


def main():
  ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
  ap.add_argument("areas", nargs="+")
  ap.add_argument("--out", default=os.path.join(HERE, "..", "build", "heights"))
  ap.add_argument("--review", help="folder for one picture | height | normal sheet per area")
  ap.add_argument("--install", action="store_true", help="also copy the maps into the game")
  ap.add_argument("--backup", default=os.path.join(HERE, "..", "build", "backup", "lighting_before_moge"))
  ap.add_argument("--model", default="moge3l")
  o = ap.parse_args()
  os.environ.setdefault("CUDA_VISIBLE_DEVICES", "0")
  net, bad = Net(o.model), 0
  for area in o.areas:
    try:
      out = os.path.join(o.out, area)
      print(area, make(net, area, out, o.review), flush=True)
      if o.install:
        to, keep = os.path.join(packing.GAME, "pst_forever", "assets", "lighting", area), os.path.join(o.backup, area)
        os.makedirs(keep, exist_ok=True)
        for f in ("height.bin", "normal.bin", "ao.bin"):
          if not os.path.exists(os.path.join(keep, f)): shutil.copy2(os.path.join(to, f), keep)
          shutil.copyfile(os.path.join(out, f), os.path.join(to, f))
    except Exception as e:
      bad += 1
      print(area, "FAILED", repr(e), flush=True)
  return 1 if bad else 0


if __name__ == "__main__": sys.exit(main())
