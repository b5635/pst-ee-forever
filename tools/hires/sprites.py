# SPDX-License-Identifier: GPL-2.0-or-later
"""Creature sprites x4 with SeedVR2, and the .HDS files the hires module draws.

  D:\\hires\\venv\\Scripts\\python.exe -I tools/hires/farm.py --kinds sprites ...    upscales (all PCs) and builds
  D:\\hires\\venv\\Scripts\\python.exe -I tools/hires/sprites.py build  [--who "Nameless One"] [--only REGEX] [--out DIR] [--force]
  ...                                                         status [--who ..] [--only ..]
  python -I tools/hires/sprites.py list                     rewrite ground_bams.txt from the ITM files

Every BAM of the creatures (tools/sprite_depth/character_bams.txt) and of the loot piles' ground icons
(ground_bams.txt, `list` writes it: the ITM Ground icon field) and of the character maker's heroes (data/chargen/heroes, --who hero) becomes clips of one frame after the other, cycle by cycle
(directions in a row), on floor brown: on black the frames get a dotted rim, on a key colour the body takes the tint.
infer_each(): every frame is encoded and decoded alone, and the model sees them all in a row, so details stay put and nothing
smears. (As a plain video, infer(), four frames share one latent: fast arms and wings turn to rags. Only for pictures held for four.)
Clips are cached in WORK (resumable). build: WORK -> <game>\\pst_forever\\assets\\hires\\sprites\\<BAM>.HDS
(format: src/modules/hires/sprite_file.h).
"""
import argparse, io, os, re, struct, sys, zlib
from concurrent.futures import ProcessPoolExecutor, as_completed

os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")  # else numpy reserves 1.5 GB per process
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "sprite_depth"))
import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402
from scipy import ndimage as ndi  # noqa: E402

import sprite_depth as S  # noqa: E402
import packing  # noqa: E402  (tools/, on the path since sprite_depth)
import upscale as U  # noqa: E402

WORK = r"D:\hires\work\sprites\each"
TMP = r"D:\hires\work\tmp"
OUT = r"C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\assets\hires\sprites"
HERO_WORK = r"E:\hires\work\heroes"  # the heroes' clips, about 9 GB: D: has no room for them
GROUND_FILE = os.path.join(HERE, "ground_bams.txt")
SCALE, BG = 4, (92, 78, 64)
MARGIN = 1              # x1 px around a frame in the .HDS (the smooth outline reaches a little past the frame)
CLIP_PX = 800_000       # x1 pixels per clip: 50,000 tokens, fine on 8 GB
OVERLAP = 8             # frames shared by two clips when a cycle has to be cut (a third of a short clip at most)
NO_REGION = 255
CONTOUR = 0.5           # how much darker the line between two palette blocks is
HAIR, SKIN = 4, 6        # palette blocks of every recoloured creature that has both
FIRST = ("Abishai", "Nameless One with Fist", "Morte|Annah|Dakkon|Fall From Grace|Ignus|Nordom|Vhailor", "Nameless One",
         "Lower Class|Upper Class|Thug|Large Thug|Dustman|Dabus|Zombie|Skeleton|Merchant|Prostitute|Tiefling|Male Tief")
LUMA = np.array([0.299, 0.587, 0.114], np.float32)
BLUR = 1.2              # x1 px, the low-pass the shader matches the engine's own colours with


def bams(who, only):
  out = []
  for line in open(os.path.join(os.path.dirname(HERE), "sprite_depth", "character_bams.txt"), encoding="utf-8"):
    if line[0] == "#" or "\t" not in line: continue
    name, src = line.rstrip("\n").split("\t")[:2]
    if who.lower() in src.lower() and (not only or re.search(only, name, re.I)): out.append((name, src))
  # what the player sees most comes first: the unarmed Nameless One, the party, his weapons, Sigil's people, the rest
  def order(x):
    src = x[1].split(" ", 1)[-1]
    for k, pat in enumerate(FIRST):
      if re.match(pat, src): return k, x[0]
    return len(FIRST), x[0]
  names = [n for n, _ in sorted(out, key=order)]
  # the loot piles' ground icons (ground_bams.txt): the same pipeline, after the creatures
  if os.path.exists(GROUND_FILE):
    have = set(names)
    for line in open(GROUND_FILE, encoding="utf-8"):
      if line[0] == "#" or "\t" not in line: continue
      name = line.rstrip("\n").split("\t")[0]
      if name not in have and (not only or re.search(only, name, re.I)):
        names.append(name)
  if who.lower() in "hero": names += [n for n in heroes() if not only or re.search(only, n, re.I)]
  return names


def heroes():
  """The sprite BAMs of the character maker's heroes: ours, never in a release zip (docs/HERO_ART.md)."""
  return S.heroes()


def ground_scan():
  """(BAM, why) for every ground-icon BAM an ITM points at, for ground_bams.txt.

  The engine draws the items of a loot pile (an ARE container of type 4) with each item's Ground icon field
  (ITM +0x44, iesdp itm_v1; CItem::GetGroundIcon lin 2714B0 reads it, up to three per pile in
  CGameContainer::RefreshRenderPile lin 1C6CC0). The fallback for an empty field, GSACK01, is not in
  PST:EE's files, so it never draws. Items whose field holds anything but a resref the game has draw nothing."""
  import ieres
  key = ieres.load_key()
  have = {n for n, e in key if e == "BAM"}
  cnt = {}
  for n, e in key:
    if e != "ITM": continue
    d = ieres.read(n, "ITM")
    if d is None or len(d) < 0x4C: continue
    r = d[0x44:0x4C].decode("latin1").strip("\x00 ").strip()
    if r and r.isalnum() and r.upper() in have: cnt[r.upper()] = cnt.get(r.upper(), 0) + 1
  return [(b, f"ITM ground icon, {c} items") for b, c in sorted(cnt.items())]


def list_ground():
  rows = ground_scan()
  with open(GROUND_FILE, "w", encoding="utf-8", newline="\n") as f:
    f.write("# SPDX-License-Identifier: GPL-2.0-or-later\n")
    f.write("# Ground-icon BAMs of PST:EE 3.2.2's loot piles, written by `python -I tools/hires/sprites.py list`.\n")
    f.write("# How: every ITM's Ground icon field (+0x44) that names a BAM the game has (CItem::GetGroundIcon;\n")
    f.write("# the empty-field fallback GSACK01 is not in the game's files and never draws). The hires module\n")
    f.write("# draws these through the same .HDS path as the creatures: a pile's icons are FX-surface cells\n")
    f.write("# (CGameContainer::Render lin 1CADC0), replaced like any other sprite blit.\n")
    f.write(f"# {len(rows)} BAMs. Columns: BAM <tab> source\n")
    for name, src in rows:
      f.write(f"{name}\t{src}\n")
  print(f"list: {len(rows)} ground-icon BAMs written to {GROUND_FILE}")
  for name, src in rows:
    print(f"  {name}  {src}")


def body(idx):
  """S.body_mask without the floor shadow seen between legs, arms and weapons. A gap of the shadow entry inside the
  figure is the artist's dark spot only where it is tiny, or small and above where the shadow lies on the floor, and where
  the body goes on all round it: in the open space under an arm it is a speck of shadow (the abishai's)."""
  m = S.surface_mask(idx)
  inner = S.body_mask(idx) & ~m
  if not inner.any(): return m
  solid = m.copy()
  rows = np.nonzero(((idx == 1) & ~inner).any(1))[0]
  top = rows[0] - 3 if len(rows) else idx.shape[0]
  lab, _ = ndi.label(inner, np.ones((3, 3)))
  for j, sl in enumerate(ndi.find_objects(lab), 1):
    n = int((lab[sl] == j).sum())
    if n >= 4 and (n >= 12 or sl[0].start >= top): continue
    blob = lab == j
    ring = ndi.binary_dilation(blob, np.ones((3, 3))) & ~blob
    if solid[ring].mean() > 0.7: m |= blob
  return m


def cell_of(bam, frames=None):
  """(w, h, ax, ay) of the x1 cell every frame (or the given frame entries) fits in, feet at (ax, ay); sides are multiples of 16."""
  l = r = t = d = 1
  for f in bam.frames if frames is None else [bam.frames[i] for i in frames]:
    ys, xs = np.nonzero(body(f.idx))
    if not len(xs): continue
    l, r = max(l, f.cx - xs.min()), max(r, xs.max() + 1 - f.cx)
    t, d = max(t, f.cy - ys.min()), max(d, ys.max() + 1 - f.cy)
  w, h = (int(-(-(a + b + 4) // 16) * 16) for a, b in ((l, r), (t, d)))
  return w, h, int(l + (w - l - r) // 2), int(t + (h - t - d) // 2)


def clip_cap(cell): return max(5, CLIP_PX // (cell[0] * cell[1]))


def clips(bam, cap):
  """Lists of (frame entry, keep): whole cycles together where they fit, long cycles cut with overlap."""
  seen, seqs, overlap = set(), [], min(OVERLAP, cap // 3)
  for c in range(len(bam.cycles)):
    s = []
    for i in bam.cycle_frames(c):
      if 0 <= i < len(bam.frames) and i not in seen and body(bam.frames[i].idx).any():
        seen.add(i)
        s.append(i)
    if s: seqs.append(s)
  out, cur = [], []
  for s in seqs:
    if cur and len(cur) + len(s) > cap:
      out.append(cur)
      cur = []
    if len(s) <= cap:
      cur += [(i, True) for i in s]
      continue
    at = 0
    while at < len(s):  # a cut cycle: the overlap frames give both sides neighbours, half belongs to each
      a, b = max(0, at - overlap), min(len(s), max(0, at - overlap) + cap)
      end = b if b == len(s) else b - overlap // 2
      out.append([(s[k], at <= k < end) for k in range(a, b)])
      at = end
  if cur: out.append(cur)
  return out


# Creatures recoloured per CRE (townies, thugs, zombies, ...): the engine writes PAL32.BMP rows over the last blocks of
# 32 palette entries. The BAM itself holds key colours there (pure red / cyan / yellow / blue ramps), so the model
# gets natural ones instead, with hues far enough apart that every HD texel can be told which block it came from.
GUIDE = {(1, 0, 0): 16, (0, 1, 1): 14, (1, 1, 0): 40, (0, 0, 1): 15, (1, 0, 1): 13, (0, 1, 0): 18}  # key hue -> PAL32 row
_pal32 = None


def regions(bam):
  """Palette block (1..7, 0 = colours of its own) of every palette index."""
  reg = np.zeros(256, np.uint8)
  for k in range(1, 8):
    p = bam.palette[32 * k:32 * k + 32].astype(int)
    m = p.max(1)
    tail = p[8:] > m[8:, None] // 2  # the first entries may run to white
    if (np.diff(m) <= 0).all() and m[8] > m[31] + 60 and (tail == tail[0]).all() and 0 < tail[0].sum() < 3 and        p[8:][~tail].max() <= 8: reg[32 * k:32 * k + 32] = k
  return reg


def used_regions(bam):
  """regions() without the blocks no pixel uses (the Nameless One's last one)."""
  reg = regions(bam)
  n = np.zeros(256, int)
  for f in bam.frames: n += np.bincount(f.idx.ravel(), minlength=256)
  for k in range(1, 8):
    if not n[32 * k:32 * k + 32].any(): reg[32 * k:32 * k + 32] = 0
  return reg


def guide_palette(bam):
  global _pal32
  pal, reg = bam.palette.copy(), regions(bam)
  for k in map(int, sorted(set(reg) - {0})):
    if _pal32 is None: _pal32 = np.asarray(Image.open(io.BytesIO(S.read_res("PAL32", "BMP"))).convert("RGB"))
    last = bam.palette[32 * k + 31].astype(int)
    pal[32 * k:32 * k + 32] = _pal32[GUIDE[tuple(int(v > last.max() // 2) for v in last)]]
  return pal


def frame_cell(bam, i, cell):
  w, h, ax, ay = cell
  f, a = bam.frames[i], np.empty((h, w, 3), np.uint8)
  a[:] = BG
  ys, xs = np.nonzero(body(f.idx))
  a[ys - f.cy + ay, xs - f.cx + ax] = guide_palette(bam)[f.idx[ys, xs]]
  return a


def send(comfy, p, tag, frames):
  """LoadImage nodes for the frames; the PNGs' names on the server."""
  os.makedirs(TMP, exist_ok=True)
  names = []
  for i, f in enumerate(frames):
    buf = os.path.join(TMP, f"pstf_{tag}_{i:03d}.png")
    Image.fromarray(f).save(buf)
    names.append(comfy.upload(buf))
    p[f"L{i}"] = {"class_type": "LoadImage", "inputs": {"image": names[-1]}}
    os.remove(buf)
  return names


def join(p, tag, node, a, b, items, **more):
  """All items in one, two by two."""
  k = 0
  while len(items) > 1:
    nx = []
    for i in range(0, len(items) - 1, 2):
      k += 1
      p[f"{tag}{k}"] = {"class_type": node, "inputs": {a: items[i], b: items[i + 1], **more}}
      nx.append([f"{tag}{k}", 0])
    items = nx + ([items[-1]] if len(items) % 2 else [])
  return items[0]


def fetch(comfy, p, tag, n, sent):
  """Runs the job and brings its first n pictures back; nothing stays on the server's disk."""
  hist = comfy.run(p)
  ims = [i for o in hist["outputs"].values() for i in o.get("images", [])]
  if len(ims) < n: raise RuntimeError(f"{tag}: {len(ims)} images for {n} frames")
  out, tmp = [], os.path.join(TMP, f"{tag}.dl.png")
  for im in ims[:n]:
    comfy.download(im, tmp)
    out.append(np.asarray(Image.open(tmp).convert("RGB")))
  os.remove(tmp)
  comfy.forget(ims, sent)
  return np.stack(out)


def infer(comfy, tag, frames, model="7b"):
  """The frames as a video: four share one latent, so only for pictures held for four (see effects.infer)."""
  p = U.prompt("x", model, SCALE, f"pstf_sprites/{tag}")
  del p["1"], p["2"]
  sent = send(comfy, p, tag, frames)
  lv = [[f"L{i}", 0] for i in range(len(frames))]
  lv += [lv[-1]] * (-(-(len(frames) - 1) // 4) * 4 + 1 - len(frames))  # SeedVR2 takes 4n+1 frames
  p["3"]["inputs"]["input"] = join(p, "B", "ImageBatch", "image1", "image2", lv)
  return fetch(comfy, p, tag, len(frames), sent)


def infer_each(comfy, tag, frames, model="7b"):
  """One latent per frame, put in a row for the model, each decoded alone."""
  p = U.prompt("x", model, SCALE, f"pstf_sprites/{tag}")
  for k in ("1", "2", "4", "7", "10"): del p[k]
  n = len(frames)
  sent = send(comfy, p, tag, frames)
  p["3"]["inputs"]["input"] = join(p, "B", "ImageBatch", "image1", "image2", [[f"L{i}", 0] for i in range(n)])
  for i in range(n):
    p[f"I{i}"] = {"class_type": "ImageFromBatch", "inputs": {"image": ["3", 0], "batch_index": i, "length": 1}}
    p[f"P{i}"] = {"class_type": "SeedVR2Preprocess", "inputs": {"resized_images": [f"I{i}", 0]}}
    p[f"E{i}"] = {"class_type": "VAEEncode", "inputs": {"pixels": [f"P{i}", 0], "vae": ["5", 0]}}
    p[f"T{i}"] = {"class_type": "LatentCut", "inputs": {"samples": ["9", 0], "dim": "t", "index": i, "amount": 1}}
    p[f"D{i}"] = {"class_type": "VAEDecode", "inputs": {"samples": [f"T{i}", 0], "vae": ["5", 0]}}
  z = join(p, "C", "LatentConcat", "samples1", "samples2", [[f"E{i}", 0] for i in range(n)], dim="t")
  p["8"]["inputs"]["vae_conditioning"] = p["9"]["inputs"]["latent_image"] = z
  p["11"]["inputs"]["images"] = join(p, "J", "ImageBatch", "image1", "image2", [[f"D{i}", 0] for i in range(n)])
  return fetch(comfy, p, tag, n, sent)


# What farm.py asks of every kind of art: names(only), jobs(name) -> [(clip, x1 pixels)], clip_file, make(comfy, name, clip), build_job.
NOT_HERE = {"POSMAIN", "IGHEAD"}  # placed as area animations: area_anims.py makes them in their map


def names(only=""): return [n for n in bams("", only) if n not in NOT_HERE]


_heroes = None


def clip_file(name, c):
  global _heroes
  if _heroes is None: _heroes = set(heroes())
  return os.path.join(HERO_WORK if name in _heroes else WORK, f"{name}_{c:02d}.npz")


def jobs(name):
  bam, _ = S.load_bam(name)
  cell = cell_of(bam)
  out = []
  for c, f in enumerate(clips(bam, clip_cap(cell))):
    w, h, _, _ = cell_of(bam, [i for i, _ in f])
    out.append((c, len(f) * w * h))
  return out


def save_clip(fn, up, frames, cell):
  """frames: [(frame entry, keep)]."""
  if up.shape[1:] != (cell[1] * SCALE, cell[0] * SCALE, 3): raise RuntimeError(f"{fn}: {up.shape[1:]}, cell {cell}")
  keep = [j for j, (_, k) in enumerate(frames) if k]
  os.makedirs(os.path.dirname(fn), exist_ok=True)
  np.savez_compressed(fn + ".part.npz", rgb=up[keep], frame=np.array([frames[j][0] for j in keep]), cell=np.array(cell))
  os.replace(fn + ".part.npz", fn)


def make(comfy, name, c):
  bam, _ = S.load_bam(name)
  frames = clips(bam, clip_cap(cell_of(bam)))[c]
  cell = cell_of(bam, [i for i, _ in frames])  # an arm stretched to the left needs no room on the right
  up = infer_each(comfy, f"{name}_{c:02d}", [frame_cell(bam, i, cell) for i, _ in frames])
  save_clip(clip_file(name, c), up, frames, cell)
  return f"{len(frames)} frames of {cell[0]}x{cell[1]}"


def build_job(name, force=False): return build_one((name, os.path.join(OUT, f"{name}.HDS"), force))


def matte(up, m):
  """(RGB, alpha 0..1) of an upscaled cell. The outline is the upscale's own, not the x1 mask's staircase: the mask
  blurred over 3 texels says where the edge may lie (within about a x1 pixel), the difference from the floor
  brown where it does. Edge texels that are still floor take the colour of the nearest body texel."""
  soft = ndi.gaussian_filter(np.kron(m, np.ones((SCALE, SCALE))).astype(np.float32), 0.75 * SCALE)
  diff = ndi.gaussian_filter(np.abs(up.astype(np.float32) - np.array(BG, np.float32)).max(-1), 0.7)
  body = np.clip((diff - 8) / 18, 0, 1)
  v = ndi.gaussian_filter(soft + 0.5 * (body - 0.5) * (1 - np.abs(2 * soft - 1)), 0.8)
  slope = np.hypot(*np.gradient(v))
  alpha = np.clip((v - 0.5) / np.maximum(1.3 * slope, 0.06) + 0.5, 0, 1)  # about 1.3 texels of anti-aliasing
  alpha[soft < 0.04] = 0
  sure = (alpha > 0.9) & (body > 0.6)
  if not sure.any(): return up, alpha
  d, (iy, ix) = ndi.distance_transform_edt(~sure, return_indices=True)
  edge = ndi.distance_transform_edt(alpha > 0.5) < 3.5
  swap = (edge & (body < 0.6) & (d < 9)) | (alpha <= 0.5)
  return np.where(swap[..., None], up[iy, ix], up), alpha


def darken_rim(rgb, alpha):
  """The outermost texels are a blend of the dark outline with the floor brown. Recoloured, that brightness would pick
  a light shade of the block (a yellow rim on blonde hair): they take the texel just inside where that is darker."""
  depth = ndi.distance_transform_edt(alpha > 0.5)
  if (depth < 3).all(): return rgb
  d, (iy, ix) = ndi.distance_transform_edt(depth < 3, return_indices=True)
  src = rgb[iy, ix]
  lighter = rgb.astype(np.float32) @ LUMA > src.astype(np.float32) @ LUMA
  out = np.where(((depth < 3) & (d < 6) & lighter)[..., None], src, rgb).astype(np.float32)
  m = (alpha > 0.02).astype(np.float32)  # evened out along the rim, or it is light and dark dots
  soft = np.stack([ndi.gaussian_filter(out[..., c] * m, 1.2) for c in range(3)], -1)
  soft /= np.maximum(ndi.gaussian_filter(m, 1.2), 1e-4)[..., None]
  t = np.clip((4 - depth) / 2, 0, 1)[..., None] * m[..., None]
  return np.round(out + t * (soft - out)).astype(np.uint8)


def big(a): return np.repeat(np.repeat(a, SCALE, 0), SCALE, 1)


def even_borders(rgb, seg, alpha):
  """The upscale copies the x1 staircase into the dark line between two blocks (dots), and its edge is up to two texels
  off the block border (a strip of bright skin on the cloth's side). Near a border every texel becomes the mean of the
  texels of its block at the same depth from the border along it, the first two texels taking the third's; the dark
  line comes back as an even one (CONTOUR)."""
  body = alpha > 0.5
  lab = np.where(body, seg.astype(int) + 1, 0)
  depth = np.zeros(seg.shape, np.float32)
  for k in np.unique(lab[body]): depth = np.maximum(depth, ndi.distance_transform_edt(lab == k))
  inner = np.zeros(seg.shape, bool)  # the border to another block is near, not just the sprite's own outline
  for k in np.unique(lab[body]):
    inner |= (lab == k) & (ndi.distance_transform_edt(~(body & (lab != k))) < 6)
  want, src = np.maximum(depth, 2.5), rgb.astype(np.float32)
  # Floor brown the model saw through a gap (hand on the hip) that is cloth or hair in the BAM: the nearest cloth.
  floor = ndi.gaussian_filter(np.abs(src - np.array(BG, np.float32)).max(-1), 0.7) < 22
  for k in np.unique(seg[body]):
    if k in (0, SKIN): continue
    mine = body & (seg == k)
    hole = mine & ndi.binary_dilation(floor & mine, iterations=3)
    if hole.any() and (mine & ~hole).any():
      _, (iy, ix) = ndi.distance_transform_edt(~(mine & ~hole), return_indices=True)
      src = np.where(hole[..., None], src[iy, ix], src)
  s, n, R = np.zeros_like(src), np.zeros(seg.shape, np.float32), 8
  pad = lambda a, v=0: np.pad(a, ((R, R), (R, R)) + ((0, 0),) * (a.ndim - 2), constant_values=v)
  L, D, C, (h, w) = pad(lab), pad(depth), pad(src), seg.shape
  for j in range(-R, R + 1):
    for i in range(-R, R + 1):
      if i * i + j * j > R * R: continue
      sl = (slice(R + j, R + j + h), slice(R + i, R + i + w))
      m = np.exp(-(i * i + j * j) / (2 * 3.5 ** 2)) * (L[sl] == lab) * np.exp(-(D[sl] - want) ** 2 / (2 * 0.6 ** 2))
      s += m[..., None] * C[sl]
      n += m
  t = np.clip((6 - depth) / 2, 0, 1) * inner * (n > 0.02)
  out = src + t[..., None] * (s / np.maximum(n, 1e-6)[..., None] - src)
  other = np.full(seg.shape, 99, np.float32)  # texels to the nearest one of another block
  for k in np.unique(lab[body]):
    other = np.where(lab == k, ndi.distance_transform_edt(~(body & (lab != k))), other)
  return np.round(out * (1 - CONTOUR * np.exp(-(other / 2) ** 2) * body)[..., None]).astype(np.uint8)


def segment(rgb, r1, c1):
  """Palette block of every HD texel. The x1 blocks blurred over half a pixel say which ones may be there, the
  upscale's colour (mostly its hue) against the guide colour of each block nearby says which one it is."""
  ids, score = [k for k in np.unique(r1) if k != NO_REGION], []
  for k in ids:
    m = (r1 == k).astype(np.float32)
    near = ndi.gaussian_filter(big(m), 0.6 * SCALE)
    ref = np.stack([ndi.gaussian_filter(c1[..., c] * m, 1.0) for c in range(3)], -1)
    d = rgb - big(ref / np.maximum(ndi.gaussian_filter(m, 1.0), 1e-4)[..., None])
    y = d @ LUMA
    hue = ((d - y[..., None]) ** 2).sum(-1)
    score.append(np.where(near > 0.01, 1.5 * np.log(near + 1e-4) - hue / (2 * 14 ** 2) - y ** 2 / (2 * 45 ** 2), -99))
  p = np.exp(np.stack(score) - np.max(score, 0))
  p = np.stack([ndi.gaussian_filter(x, 2.0) for x in p / p.sum(0)])  # a smooth border line, no stray texels
  seg = np.array(ids, np.uint8)[p.argmax(0)]
  # A tip of hair the model drew loose from the rest, in the middle of the face, would be a goatee on a blonde: skin.
  if HAIR in ids and SKIN in ids:
    body = ndi.gaussian_filter(big((r1 != NO_REGION).astype(np.float32)), 0.6 * SCALE) > 0.5
    lab, n = ndi.label((seg == HAIR) & body)
    if n > 1:
      area = ndi.sum_labels(np.ones_like(lab), lab, range(1, n + 1))
      for j in range(1, n + 1):
        if area[j - 1] > 25 * SCALE ** 2 or area[j - 1] == area.max(): continue
        m = lab == j
        ring = ndi.binary_dilation(m, iterations=3) & ~m & body
        if ring.any() and (seg[ring] == SKIN).mean() > 0.8: seg[m] = SKIN
  return seg


def hd_frame(f, up, cell, pal, reg):
  """One BAM frame -> (RGBA x4, x1 texels, palette block x4), all with MARGIN x1 px on every side.
  Without recoloured blocks: x1 = the premultiplied low-pass, no block map. With: see sprite_file.h, version 2."""
  w, h, ax, ay = cell
  r1, c1 = np.full((h, w), NO_REGION, np.uint8), np.zeros((h, w, 3), np.float32)
  ys, xs = np.nonzero(body(f.idx))
  ix = f.idx[ys, xs]
  r1[ys - f.cy + ay, xs - f.cx + ax] = reg[ix]
  c1[ys - f.cy + ay, xs - f.cx + ax] = pal[ix]
  rgb, alpha = matte(up, r1 != NO_REGION)
  # cut to the frame
  x0, y0 = ax - f.cx - MARGIN, ay - f.cy - MARGIN
  fw, fh = f.w + 2 * MARGIN, f.h + 2 * MARGIN
  out = np.zeros((fh * SCALE, fw * SCALE, 4), np.uint8)
  sx0, sy0, sx1, sy1 = max(x0, 0), max(y0, 0), min(x0 + fw, w), min(y0 + fh, h)
  if sx1 > sx0 and sy1 > sy0:
    sl = (slice((sy0 - y0) * SCALE, (sy1 - y0) * SCALE), slice((sx0 - x0) * SCALE, (sx1 - x0) * SCALE))
    sr = (slice(sy0 * SCALE, sy1 * SCALE), slice(sx0 * SCALE, sx1 * SCALE))
    out[sl + (slice(0, 3),)] = rgb[sr]
    out[sl + (3,)] = np.round(alpha[sr] * 255)
  if reg.any():
    rgb = darken_rim(rgb, alpha)
    seg = segment(rgb.astype(np.float32), r1, c1)
    out[sl + (slice(0, 3),)] = even_borders(rgb, seg, alpha)[sr]
    x1 = np.dstack([c1, r1]).astype(np.uint8)
    low, blocks = np.zeros((fh, fw, 4), np.uint8), np.zeros((fh * SCALE, fw * SCALE), np.uint8)
    low[..., 3] = NO_REGION
    if sx1 > sx0 and sy1 > sy0:
      low[sy0 - y0:sy1 - y0, sx0 - x0:sx1 - x0] = x1[sy0:sy1, sx0:sx1]
      blocks[sl] = seg[sr]
    return out, low, blocks
  return out, low_pass(out), None


def low_pass(rgba):
  """The x4 image premultiplied, boxed down to x1 and blurred as the shader blurs the engine's own draw."""
  p = rgba.astype(np.float32)
  p[..., :3] *= p[..., 3:] / 255
  low = p.reshape(p.shape[0] // SCALE, SCALE, p.shape[1] // SCALE, SCALE, 4).mean((1, 3))
  k = np.exp(-np.arange(-2, 3) ** 2 / (2 * BLUR ** 2))
  k /= k.sum()
  low = ndi.convolve1d(ndi.convolve1d(low, k, 0, mode="constant"), k, 1, mode="constant")
  return np.clip(np.round(low), 0, 255).astype(np.uint8)


def bc3(rgba):
  buf = io.BytesIO()
  Image.fromarray(rgba, "RGBA").save(buf, format="DDS", pixel_format="DXT5")
  return buf.getvalue()[128:]


def write_hds(dst, bam, raw, frames, regions, margin=MARGIN, scale=SCALE):
  """frames: per BAM frame entry None or (RGBA x4, x1 texels, palette blocks or None). Returns the file size."""
  nf, nc, nl = len(bam.frames), len(bam.cycles), len(bam.lookup)
  o_fr = 32
  o_cy = o_fr + nf * 16
  o_lu = o_cy + nc * 4
  at = o_lu + nl * 2
  table, blobs = b"", []
  for f, fr in zip(bam.frames, frames):
    blob = b""
    if fr:
      rgba, low, blocks = fr
      blob = packing.pack(bc3(rgba) + low.tobytes() + (blocks.tobytes() if blocks is not None else b""))
    table += struct.pack("<HHhhII", f.w, f.h, f.cx, f.cy, at if blob else 0, len(blob))
    blobs.append(blob)
    at += len(blob)
  head = struct.pack("<4sHBBHHIIIII", b"HDS1", 2 if regions else 1, scale, margin, nf, nc, o_fr, o_cy, o_lu, nl, zlib.crc32(raw))
  body_ = head + table + b"".join(struct.pack("<HH", *c) for c in bam.cycles) + struct.pack(f"<{nl}H", *bam.lookup) + b"".join(blobs)
  with open(dst + ".part", "wb") as fo: fo.write(body_)
  os.replace(dst + ".part", dst)
  return len(body_)


def build_one(job):
  name, dst, force = job
  bam, raw = S.load_bam(name)
  cell = cell_of(bam)
  files = [clip_file(name, c) for c in range(len(clips(bam, clip_cap(cell))))]
  if not files: return name, ""  # a BAM with no picture
  if not all(os.path.exists(f) for f in files): return name, "missing"
  if not force and os.path.exists(dst) and os.path.getmtime(dst) >= max(map(os.path.getmtime, files)): return name, ""
  hd = {}
  for fn in files:
    z = np.load(fn)
    rgb, at = z["rgb"], tuple(int(v) for v in z["cell"])
    for j, i in enumerate(z["frame"]): hd[int(i)] = rgb[j], at
  pal, reg = guide_palette(bam), used_regions(bam)
  size = write_hds(dst, bam, raw, (hd_frame(f, *hd[i], pal, reg) if i in hd else None for i, f in enumerate(bam.frames)), reg.any())
  return name, f"{name}: {len(hd)}/{len(bam.frames)} frames, {size / 1048576:.1f} MB"


def build(a):
  os.makedirs(a.out, exist_ok=True)
  jobs = [(n, os.path.join(a.out, f"{n}.HDS"), a.force) for n in bams(a.who, a.only)]
  made = missing = bad = 0
  with ProcessPoolExecutor(a.jobs) as ex:
    for f in as_completed([ex.submit(build_one, j) for j in jobs]):
      try: _, msg = f.result()
      except Exception as e:  # one bad BAM does not stop the others
        bad += 1
        print(f"FAILED {e}", flush=True)
        continue
      missing += msg == "missing"
      if msg and msg != "missing":
        made += 1
        print(msg, flush=True)
  print(f"build: {made} files written, {missing} BAMs not upscaled yet, {bad} failed")
  return missing, bad


def status(a):
  tot = done = fr = 0
  for name in bams(a.who, a.only):
    bam, _ = S.load_bam(name)
    cell = cell_of(bam)
    cl = clips(bam, clip_cap(cell))
    tot += len(cl)
    fr += sum(kp for c in cl for _, kp in c)
    done += sum(os.path.exists(clip_file(name, c)) for c in range(len(cl)))
  print(f"{done}/{tot} clips done, {fr} frames in all")


if __name__ == "__main__":
  ap = argparse.ArgumentParser()
  ap.add_argument("cmd", choices=["build", "status", "list"])
  ap.add_argument("--who", default="Nameless One")
  ap.add_argument("--only", default="")
  ap.add_argument("--out", default=OUT)
  ap.add_argument("--force", action="store_true")
  ap.add_argument("--jobs", type=int, default=6, help="build: BAMs at a time")
  a = ap.parse_args()
  {"build": build, "status": status, "list": lambda a: list_ground()}[a.cmd](a)
