# SPDX-License-Identifier: GPL-2.0-or-later
r"""Flipbook atlas of the hit and fear effects (src/modules/statusfx): simulated fire, explosion and smoke, a
screaming skull, acid drips and splats.

  python -I tools/make_vfx_atlas.py [--preview OUT.png] [--src DIR]

Writes data/vfx_atlas.bin (deployed to pst_forever\assets\statusfx). The strips must match kStrips in
src/modules/statusfx/statusfx_logic.h. Missing sources are downloaded into --src (default build\vfx_src) and
checked against the hashes below.

Sources, all CC0 (public domain):
  Unity Labs Paris, "Free VFX image sequences & flipbooks" (Houdini simulations)
    https://unity.com/blog/engine-platform/free-vfx-image-sequences-flipbooks
  CDmir, "Human Skull" (3D model) https://opengameart.org/content/human-skull-0
The acid is drawn here.

File: "PFV1", u16 width, u16 height, zlib(RGBA8 rows, top row first, colour premultiplied by alpha).
"""
import hashlib, io, math, os, struct, sys, urllib.request, zipfile, zlib

import numpy as np
from PIL import Image
from scipy import ndimage as ndi

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
UNITY = "https://unity3d.com/files/labs/downloads/vfx/assets01/"
SOURCES = {
  "Flame03-hollow.zip": (UNITY + "Flame03-hollow/Flame03-hollow-flipbooks.zip", "707649ab15cc622e0080c42a8c1e6b6038aa94ec12f011718850d066029ecae9"),
  "SmallFlame01.zip": (UNITY + "SmallFlame01-temperature/SmallFlame01-flipbooks.zip", "b094e29c160eca6462830cf47ccbee818cb6d0e537b1f37f5a1f3521523f2aef"),
  "Explosion00.zip": (UNITY + "Explosion00/Explosion00-flipbooks.zip", "5931820e3e8f5062446b059bf4b0489a8fc56df5de35170721fe9cd4139d6d42"),
  "WispySmoke01.zip": (UNITY + "WispySmoke01/WispySmoke01-flipbooks.zip", "f9bdc88948ff18a7d3e6332b68f2f2ff17e9a64c6feb821e05388f4f23dbcff0"),
  "FireBall01.zip": (UNITY + "FireBall01/FireBall01-flipbooks.zip", "f60de3f2ce56f941d6f089ea4ea93e3ae51c63fac84c1aa0d6615022f8647010"),
  "Flame02.zip": (UNITY + "Flame02/Flame02-flipbooks.zip", "f37b12cdae090591d537ed3bb50396f03833a49864362bf665d6817b7282c954"),
  "skull-obj.zip": ("https://opengameart.org/sites/default/files/skull-obj.zip", "067899af520649177c0dd5de1a4b18bd4f46daf667df04a405dc9a27d206011b"),
}
W, H = 2048, 3200
# name: y, cell w, cell h, columns, frames, x (statusfx_logic.h kStrips)
STRIPS = {
  "flame": (0, 128, 256, 16, 32, 0),
  "lick": (512, 128, 256, 16, 32, 0),
  "boom": (1024, 204, 204, 10, 25, 0),
  "smoke": (1636, 128, 128, 16, 32, 0),
  "splat": (1892, 128, 128, 4, 4, 0),
  "drip": (1892, 64, 128, 4, 4, 512),
  "skull": (2020, 204, 204, 10, 20, 0),
  "chunk": (1892, 128, 128, 4, 4, 768),
  "orb": (2428, 128, 128, 16, 32, 0),
  "glow flame": (2684, 128, 256, 16, 32, 0),
}


def source(d, name):
  url, sha = SOURCES[name]
  p = os.path.join(d, name)
  if not os.path.exists(p):
    print("download", url)
    data = urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"}), timeout=300).read()
    if hashlib.sha256(data).hexdigest() != sha: sys.exit(f"{name}: not the file this was made from")
    os.makedirs(d, exist_ok=True)
    open(p, "wb").write(data)
  if hashlib.sha256(open(p, "rb").read()).hexdigest() != sha: sys.exit(f"{name}: not the file this was made from")
  return zipfile.ZipFile(p)


def member(z, end):
  n = [i for i in z.namelist() if i.endswith(end) and "__MACOSX" not in i]
  return io.BytesIO(z.read(n[0]))


def cells(z, end, cols, rows):
  a = np.asarray(Image.open(member(z, end)).convert("RGBA")).astype(np.float32) / 255
  h, w = a.shape[0] // rows, a.shape[1] // cols
  return [a[r * h:(r + 1) * h, c * w:(c + 1) * w].copy() for r in range(rows) for c in range(cols)]


def smooth(a, b, x):
  t = np.clip((x - a) / (b - a), 0, 1)
  return t * t * (3 - 2 * t)


def center_x(img):
  m = img[..., :3].max(2).sum(0)
  c = (m * np.arange(len(m))).sum() / max(m.sum(), 1e-6)
  return ndi.shift(img, (0, len(m) / 2 - c, 0), order=1, mode="constant")


def stand(img):
  """Base of the flame near the bottom of the cell, faded in so it has no flat cut."""
  m = img[..., :3].max(2).sum(1)
  rows = np.nonzero(m > m.max() * 0.04)[0]
  img = np.roll(img, len(m) - 4 - rows[-1], 0)
  h = len(m)
  y = np.arange(h)[:, None, None]
  return img * smooth(h - 2, h - 26, y.astype(np.float32))


def fire_premult(rgb):
  """Additive fire: a little of its own light as alpha, so it reads over pale floors too. Recoloured by heat: deep
  red fringes, orange, a yellow-white heart (the sheets are one flat orange)."""
  l = rgb.max(2)
  rgb = np.dstack([np.clip(l * 1.15, 0, 1), np.clip(l ** 2.0 * 0.88, 0, 1), np.clip(l ** 4.0 * 0.6, 0, 1)])
  return np.dstack([rgb, np.clip(l * 0.55, 0, 1)])


def border(img, px=5):
  h, w = img.shape[:2]
  y, x = np.mgrid[0:h, 0:w]
  d = np.minimum(np.minimum(x, w - 1 - x), np.minimum(y, h - 1 - y)).astype(np.float32)
  return img * np.clip(d / px, 0, 1)[..., None]


def pick(fr, n): return [fr[int(i * len(fr) / n)] for i in range(n)]


def orbs(z):
  """Magic fire's burst: a white-hot ball of flame with no smoke in it."""
  out = []
  for f in pick(cells(z, "FireBall01_8x8.tga", 8, 8), 32):
    rgb = f[..., :3]
    out.append(border(np.dstack([rgb, np.clip(rgb.max(2) * 0.5, 0, 1)])))
  return out


def glow_flames(z):
  """Magic fire's flame: soft and golden, its own colours."""
  out = []
  for f in pick(cells(z, "Flame02_16x4.tga", 16, 4), 32):
    rgb = stand(center_x(f[..., :3] * f[..., 3:]))
    y, x = np.mgrid[0:256, 0:128].astype(np.float32)
    up, side = 252 - y, np.abs(x - 63.5) / 40  # its foot is cut off flat: rounded, the middle lowest
    rgb = rgb * smooth(0, 1, (up - 30 * side ** 2) / 46)[..., None]
    out.append(border(np.dstack([np.clip(rgb * 1.15, 0, 1), np.clip(rgb.max(2) * 0.35, 0, 1)])))
  return out


def chunk(k):
  """A broken lump of ice: an irregular block with flat facets round an off-centre point, clear inside, frosted edges."""
  n = 256
  r = np.random.default_rng(340 + k)
  y, x = np.mgrid[0:n, 0:n].astype(np.float32) / (n / 2) - 1
  m = [6, 5, 7, 6][k]
  an = np.sort((np.arange(m) + r.uniform(-0.3, 0.3, m)) * 2 * math.pi / m)
  rad = r.uniform(0.55, 0.88, m)
  px, py = rad * np.cos(an), rad * np.sin(an) * [0.62, 0.85, 0.7, 0.55][k]
  cx, cy = r.uniform(-0.16, 0.16), r.uniform(-0.14, 0.1)
  shade, inside, ridge = np.zeros((n, n), np.float32), np.zeros((n, n), bool), np.zeros((n, n), np.float32)
  rim = np.full((n, n), 9.0, np.float32)
  for i in range(m):
    ax, ay, bx, by = px[i], py[i], px[(i + 1) % m], py[(i + 1) % m]

    def side(x0, y0, x1, y1): return ((x1 - x0) * (y - y0) - (y1 - y0) * (x - x0)) / math.hypot(x1 - x0, y1 - y0)

    tri = (side(cx, cy, ax, ay) >= 0) & (side(ax, ay, bx, by) >= 0) & (side(bx, by, cx, cy) >= 0)
    mid = math.atan2((ay + by) / 2 - cy, (ax + bx) / 2 - cx)
    shade[tri] = 0.5 + 0.42 * math.cos(mid + 2.2) + r.uniform(-0.08, 0.08)  # light from the upper left
    inside |= tri
    rim = np.where(tri, side(ax, ay, bx, by), rim)
    ridge = np.maximum(ridge, np.exp(-np.abs(side(cx, cy, ax, ay)) / 0.012) * tri)
  frost = vnoise(n, n, 350 + k, 9, 4)
  edge = np.exp(-np.clip(rim, 0, 9) / 0.05) * inside
  s = np.clip(shade + 0.35 * ridge + 0.35 * edge + 0.35 * (frost - 0.5), 0, 1.15)
  al = ndi.gaussian_filter(inside.astype(np.float32), 1.0) * np.clip(0.5 + 0.3 * s + 0.35 * edge, 0, 0.95)
  rgb = np.clip(np.array([0.30, 0.42, 0.52]) + s[..., None] * np.array([0.62, 0.54, 0.48]), 0, 1)
  return border(np.dstack([rgb * al[..., None], al]).reshape(128, 2, 128, 2, 4).mean((1, 3)))


def flames(z, end, cols, rows):
  """32 frames of a flame sheet. The grids are not what the file names say (16x5 and 15x4, not 16x4)."""
  im = Image.open(member(z, end)).convert("RGBA")
  cw, ch = im.width / cols, im.height / rows
  h = round(128 * ch / cw)  # 128 wide, its own aspect, on the cell's floor
  out = []
  for i in pick(range(cols * rows), 32):
    r, c = divmod(i, cols)
    box = (c * cw, r * ch, (c + 1) * cw, (r + 1) * ch)
    f = np.asarray(im.resize((128, min(h, 256)), Image.BICUBIC, box)).astype(np.float32) / 255
    rgb = np.zeros((256, 128, 3), np.float32)
    rgb[256 - f.shape[0]:] = f[..., :3] * f[..., 3:]
    out.append(border(fire_premult(stand(center_x(rgb)))))
  return out


def smokes(z):
  """Lit smoke: grey relief scaled to average mid grey, so a tint gives its colour."""
  out = []
  for f in pick(cells(z, "WispySmoke01_8x8.tga", 8, 8), 32):
    a = f[..., 3]
    g = np.clip(f[..., :3].mean(2) / max((f[..., :3].mean(2) * a).sum() / a.sum(), 1e-3) * 0.6, 0, 1)
    out.append(border(np.dstack([g * a] * 3 + [a])))
  return out


def booms(z):
  out = []
  for f in cells(z, "Explosion00_5x5.tga", 5, 5):
    f = f[:204, :204]
    out.append(border(np.dstack([f[..., :3] * f[..., 3:], f[..., 3:]])))
  return out


# --- the skull ------------------------------------------------------------------------------------------
def vnoise(h, w, seed, sc, oct=4):
  r = np.random.default_rng(seed)
  out, amp, tot = np.zeros((h, w), np.float32), 1.0, 0.0
  for o in range(oct):
    n = max(2, int(sc * 2 ** o))
    g = r.random((n + 3, n + 3)).astype(np.float32)
    out += amp * ndi.zoom(g, ((h + 8) / n, (w + 8) / n), order=3)[:h, :w]
    tot += amp
    amp *= 0.5
  return out / tot


def load_skull(z):
  v, vt, tris = [], [], []
  for l in io.TextIOWrapper(member(z, ".obj"), "ascii", errors="ignore"):
    p = l.split()
    if not p: continue
    if p[0] == "v": v.append([float(x) for x in p[1:4]])
    elif p[0] == "vt": vt.append([float(x) for x in p[1:3]])
    elif p[0] == "f":
      q = [tuple(int(i) - 1 for i in k.split("/")[:2]) for k in p[1:]]
      tris += [(q[0], q[i], q[i + 1]) for i in range(1, len(q) - 1)]
  v, vt = np.array(v), np.array(vt)
  t = np.array(tris)
  # connected parts: the lower jaw (and its teeth) are the ones that lie low
  par = np.arange(len(v))

  def root(i):
    while par[i] != i:
      par[i] = par[par[i]]
      i = par[i]
    return i

  for a, b, c in t[:, :, 0]:
    par[root(a)] = root(b)
    par[root(b)] = root(c)
  lab = np.array([root(i) for i in range(len(v))])
  ao = np.asarray(Image.open(member(z, "Skull-AO.png")).convert("L")).astype(np.float32) / 255
  col = np.asarray(Image.open(member(z, "Skull-Low.png")).convert("L")).astype(np.float32) / 255
  return v, vt, t, lab, ao, col


def render_skull(m, jaw, yaw, pitch, n):
  """-> shade 0..1, alpha, depth-ordered, n x n: a small software rasteriser (z-buffer, smooth normals, AO map)."""
  v, vt, t, lab, ao, col = m
  v = v.copy()
  low = np.zeros(len(v), bool)
  for l in np.unique(lab):
    s = lab == l
    if v[s, 1].mean() < -0.95: low |= s
  hinge = np.array([0, -0.55, -0.1])
  q = v[low] - hinge
  c, s = math.cos(jaw), math.sin(jaw)
  v[low] = np.stack([q[:, 0], q[:, 1] * c - q[:, 2] * s, q[:, 1] * s + q[:, 2] * c], 1) + hinge
  v = v - np.array([0, -0.45, -0.2])
  fn = np.cross(v[t[:, 1, 0]] - v[t[:, 0, 0]], v[t[:, 2, 0]] - v[t[:, 0, 0]])
  vn = np.zeros_like(v)
  for k in range(3): np.add.at(vn, t[:, k, 0], fn)
  vn /= np.linalg.norm(vn, axis=1, keepdims=True) + 1e-9
  cy, sy, cp, sp = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch)
  R = np.array([[1, 0, 0], [0, cp, -sp], [0, sp, cp]]) @ np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
  p, vn = v @ R.T, vn @ R.T
  sx, sy_ = n / 2 + p[:, 0] * n * 0.235, n * 0.47 - p[:, 1] * n * 0.235
  zb = np.full((n, n), -9.0)
  sh = np.zeros((n, n), np.float32)
  key = np.array([-0.45, 0.65, 0.6]); key /= np.linalg.norm(key)
  for tri in t:
    i, j = tri[:, 0], tri[:, 1]
    X, Y = sx[i], sy_[i]
    x0, x1 = max(int(X.min()), 0), min(int(X.max()) + 2, n)
    y0, y1 = max(int(Y.min()), 0), min(int(Y.max()) + 2, n)
    d = (Y[1] - Y[2]) * (X[0] - X[2]) + (X[2] - X[1]) * (Y[0] - Y[2])
    if x0 >= x1 or y0 >= y1 or abs(d) < 1e-9: continue
    gy, gx = np.mgrid[y0:y1, x0:x1] + 0.5
    a = ((Y[1] - Y[2]) * (gx - X[2]) + (X[2] - X[1]) * (gy - Y[2])) / d
    b = ((Y[2] - Y[0]) * (gx - X[2]) + (X[0] - X[2]) * (gy - Y[2])) / d
    g = 1 - a - b
    zz = a * p[i[0], 2] + b * p[i[1], 2] + g * p[i[2], 2]
    ok = (a >= -1e-4) & (b >= -1e-4) & (g >= -1e-4) & (zz > zb[y0:y1, x0:x1])
    if not ok.any(): continue
    nn = a[..., None] * vn[i[0]] + b[..., None] * vn[i[1]] + g[..., None] * vn[i[2]]
    nn /= np.linalg.norm(nn, axis=2, keepdims=True) + 1e-9
    uv = a[..., None] * vt[j[0]] + b[..., None] * vt[j[1]] + g[..., None] * vt[j[2]]
    ty = np.clip(((1 - uv[..., 1]) * ao.shape[0]).astype(int), 0, ao.shape[0] - 1)
    tx = np.clip((uv[..., 0] * ao.shape[1]).astype(int), 0, ao.shape[1] - 1)
    k = col.shape[0] / ao.shape[0]
    cc = col[np.clip((ty * k).astype(int), 0, col.shape[0] - 1), np.clip((tx * k).astype(int), 0, col.shape[1] - 1)]
    lit = np.clip((nn * key).sum(2), 0, 1)
    rim = (1 - np.clip(np.abs(nn[..., 2]), 0, 1)) ** 2.5
    deep = smooth(-0.25, 0.55, zz)  # the sockets and the inside of the mouth sink into black
    val = (0.10 + 0.85 * lit + 0.45 * rim) * (0.35 + 0.65 * cc) * ao[ty, tx] ** 1.6 * (0.12 + 0.88 * deep)
    zb[y0:y1, x0:x1][ok] = zz[ok]
    sh[y0:y1, x0:x1][ok] = val[ok]
  return np.clip(sh, 0, 1.3), (zb > -8).astype(np.float32)


def skulls(z, smoke):
  """20 frames: a pale skull forms out of dark smoke, its jaw drops in a scream, it tears apart upward."""
  m = load_skull(z)
  n, ss = 204, 2
  N = n * ss
  ero = vnoise(N, N, 7, 5, 5)
  ero = (np.argsort(np.argsort(ero, None)) / ero.size).reshape(N, N).astype(np.float32)  # tears at an even pace
  yy, xx = np.mgrid[0:N, 0:N].astype(np.float32)
  out = []
  for k in range(20):
    f = k / 19
    jaw = 0.62 * float(smooth(0.12, 0.42, np.float32(f)))
    sh, al = render_skull(m, jaw, 0.22 - 0.3 * f, 0.10 + 0.12 * f, N)
    form, tear = float(smooth(0.0, 0.2, np.float32(f))), max(0.0, (f - 0.42) / 0.58)
    up = 1 - yy / N
    thr = tear * 1.45 - 0.45 * (1 - up) * tear
    keep = smooth(thr - 0.16, thr + 0.02, ero) if tear > 0 else np.ones_like(ero)
    edge = np.clip(1 - np.abs(ero - thr) / 0.07, 0, 1) * (tear > 0)
    a = al * keep * form
    # the torn part streams up and frays
    wx = (vnoise(N, N, 20 + k // 4, 4, 3) - 0.5) * 60 * (tear + 0.25 * (1 - form))
    wy = (vnoise(N, N, 40 + k // 4, 4, 3) - 0.3) * 110 * tear + up * 10 * tear
    src = [yy + wy, xx + wx]
    sh, a, edge = (ndi.map_coordinates(q, src, order=1, mode="constant") for q in (sh, a, edge * al * form))
    halo = ndi.gaussian_filter(a, 9 * ss) * 0.55
    cold = np.array([0.80, 0.86, 0.80])
    rgb = (sh[..., None] ** 1.15) * cold * a[..., None] + edge[..., None] * np.array([0.35, 0.5, 0.42]) * 0.7
    rgb += halo[..., None] * np.array([0.09, 0.12, 0.10])
    s = np.asarray(ndi.zoom(smoke[(k * 2) % 32], (N / 128, N / 128, 1), order=1))[:N, :N]
    sa = s[..., 3] * (0.8 * form * (1 - tear))
    dark = np.array([0.035, 0.03, 0.05])
    body = np.clip(a * 0.92, 0, 1)
    img = np.dstack([rgb + (sa * (1 - body))[..., None] * dark, np.clip(body + sa * (1 - body), 0, 1)])
    img = img.reshape(n, ss, n, ss, 4).mean((1, 3))
    out.append(border(np.clip(img, 0, 1), 10))
  return out


# --- acid -------------------------------------------------------------------------------------------------
def liquid(hgt, seed, deep, mid, glint):
  """A pool of thick liquid from its height field: deep colour inside, a lit meniscus, a wet glint."""
  gy, gx = np.gradient(hgt)
  k = 9.0 * hgt.shape[0] / 256
  nz = 1 / np.sqrt(1 + (gx * k) ** 2 + (gy * k) ** 2)
  nx, ny = -gx * k * nz, -gy * k * nz
  h = np.array([-0.35, -0.5, 0.8]); h /= np.linalg.norm(h)
  spec = np.clip(nx * h[0] + ny * h[1] + nz * h[2], 0, 1) ** 38
  back = np.clip(nx * 0.4 + ny * 0.6 + 0.25, 0, 1)  # light coming through on the far side
  a = smooth(0.04, 0.22, hgt)
  rgb = deep + (mid - deep) * (0.25 + 0.75 * back)[..., None] + spec[..., None] * glint
  return np.dstack([np.clip(rgb, 0, 1) * (a * 0.94)[..., None], a * 0.94])


ACID = (np.array([0.09, 0.13, 0.01]), np.array([0.56, 0.68, 0.12]), np.array([0.9, 0.95, 0.65]))


def splat(k):
  n = 256
  r = np.random.default_rng(90 + k)
  y, x = np.mgrid[0:n, 0:n].astype(np.float32) / (n / 2) - 1
  wx, wy = (vnoise(n, n, 100 + k, 4) - 0.5) * 0.35, (vnoise(n, n, 110 + k, 4) - 0.5) * 0.35
  x, y = x + wx, y + wy
  f = 0.30 ** 2 / (x * x + y * y + 1e-3)
  for _ in range(11):
    an, d, s = r.uniform(0, 2 * math.pi), r.uniform(0.25, 0.72), r.uniform(0.05, 0.13)
    f = f + s * s / ((x - d * math.cos(an)) ** 2 + (y - d * math.sin(an)) ** 2 + 1e-4)
  h = smooth(0.75, 2.4, f) ** 0.7
  return border(liquid(h, k, *ACID).reshape(128, 2, 128, 2, 4).mean((1, 3)))


def drip(k):
  """A run of acid: a thin wavering thread from the top, a heavy bead at the bottom."""
  n = 256
  y, x = np.mgrid[0:n, 0:n // 2].astype(np.float32)
  y, x = y / n, (x - n / 4) / (n / 4)
  wob = (vnoise(n, 8, 130 + k, 3, 2)[:, :1] - 0.5) * 0.5 * (1 - y)
  thread = [0.16, 0.22, 0.13, 0.19][k] * (0.75 + 0.5 * vnoise(n, 8, 140 + k, 5, 2)[:, :1]) * smooth(0.0, 0.12, y)
  by = 0.86
  bead = np.sqrt(np.clip(1 - ((y - by) / 0.10) ** 2, 0, 1)) * 0.52
  neck = 0.38 * np.exp(-((by - 0.08 - y) / 0.07) ** 2) * (y < by)
  wid = np.maximum(np.maximum(thread * (y < by), bead), neck)
  h = np.sqrt(np.clip(1 - ((x - wob) / np.maximum(wid, 1e-3)) ** 2, 0, 1)) * (wid > 0.01) * np.clip(wid * 2.4, 0.4, 1)
  h = ndi.gaussian_filter(h, 1.6)
  return border(liquid(h, k, *ACID).reshape(128, 2, 64, 2, 4).mean((1, 3)), 2)


def build(src):
  at = np.zeros((H, W, 4), np.float32)
  smoke = smokes(source(src, "WispySmoke01.zip"))
  art = {
    "flame": flames(source(src, "Flame03-hollow.zip"), "Flame03-hollow_16x4.tga", 16, 5),
    "lick": flames(source(src, "SmallFlame01.zip"), "SmallFlame01_16x4.tga", 15, 4),
    "boom": booms(source(src, "Explosion00.zip")),
    "smoke": smoke,
    "splat": [splat(k) for k in range(4)],
    "drip": [drip(k) for k in range(4)],
    "chunk": [chunk(k) for k in range(4)],
    "orb": orbs(source(src, "FireBall01.zip")),
    "glow flame": glow_flames(source(src, "Flame02.zip")),
    "skull": skulls(source(src, "skull-obj.zip"), smoke),
  }
  for name, (y, w, h, cols, n, x) in STRIPS.items():
    assert len(art[name]) == n, (name, len(art[name]))
    for i, f in enumerate(art[name]):
      assert f.shape == (h, w, 4), (name, f.shape)
      r, c = divmod(i, cols)
      at[y + r * h:y + (r + 1) * h, x + c * w:x + (c + 1) * w] = f
  return (np.clip(at, 0, 1) * 255 + 0.5).astype(np.uint8)


def main(a):
  src = a[a.index("--src") + 1] if "--src" in a else os.path.join(ROOT, "build", "vfx_src")
  rgba = build(src)
  out = os.path.join(ROOT, "data", "vfx_atlas.bin")
  open(out, "wb").write(b"PFV1" + struct.pack("<2H", W, H) + zlib.compress(rgba.tobytes(), 9))
  print(out, os.path.getsize(out))
  if "--preview" in a:
    f = rgba.astype(np.float32) / 255
    o = np.array([0.20, 0.17, 0.15]) * (1 - f[..., 3:]) + f[..., :3]
    Image.fromarray((np.clip(o, 0, 1) * 255).astype(np.uint8)).save(a[a.index("--preview") + 1])


if __name__ == "__main__":
  main(sys.argv[1:])
