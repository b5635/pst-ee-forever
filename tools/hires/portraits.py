# SPDX-License-Identifier: GPL-2.0-or-later
"""HD portraits: paperdolls (IVP*.MOS), character sheet portraits (STP*.MOS) and the animated faces of the bottom bar
(WMP*.BAM), upscaled with SeedVR2 7B INT8 and built as bigger MOS V2 / BAM V2 files with the same names. The engine stretches
all three into their place on the screen, so they need no drawing code of ours.

  D:\\hires\\venv\\Scripts\\python.exe -I tools/hires/portraits.py run    [--only REGEX] [--server URL,URL,..]
  D:\\hires\\venv\\Scripts\\python.exe -I tools/hires/portraits.py tween  [--only REGEX] [--server URL]
  D:\\hires\\venv\\Scripts\\python.exe -I tools/hires/portraits.py build  [--only REGEX] [--out DIR]
  D:\\hires\\venv\\Scripts\\python.exe -I tools/hires/portraits.py sheet OUT.png [--only REGEX]        old | new
  D:\\hires\\venv\\Scripts\\python.exe -I tools/hires/portraits.py status
  --heroes with any of them: the character maker's heroes instead (never in a release zip, docs/HERO_ART.md)

run starts ComfyUI where it is off (upscale.KeepAlive) and shares the work among the servers; finished pieces stay in
D:\\hires\\work\\portraits. Recipe (docs/HIRES_PLAN.md phase 6):
- STP (150 px): one still at x4.
- IVP: EE blew the 1999 figure up about 4.1 times (the Nameless One 5) over a new, sharp background. The picture is shrunk
  back by that factor (SHRINK: where less is truer) and upscaled x4: the figure comes from there, the background stays EE's own.
- WMP (65x51): one clip per cycle, every frame held for four (the video model squeezes four frames into one; heads that turn
  fast would ghost), idle cycle and its animation together so the face does not change between them.
- In-between frames for the faces (tween, after run): FILM in ComfyUI (models/frame_interpolation/film_net_fp16.safetensors, from
  huggingface.co/Comfy-Org/Frame-Interpolation), TWEEN steps per frame. build puts them
  into ten more cycles of the BAM (10 + cycle), which only our DLL shows ([smooth] portraits, src/modules/smooth/portrait_anim.h);
  the engine plays the first ten as ever.
"""
import argparse, hashlib, io, os, re, struct, sys, threading, time, zlib

sys.path.append(os.path.dirname(os.path.abspath(__file__)))
import mos, upscale as U, sprites as P  # noqa: E402

import numpy as np  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402
from scipy import ndimage as ndi, signal  # noqa: E402

WORK = r"D:\hires\work\portraits"
OUT = os.path.join(mos.ieres.GAME, "pst_forever", "assets", "hires", "portraits")
WHO = ["ANN", "DKK", "FFG", "IGY", "MRT", "NDM", "VHA"]
NOONE = ["NOA", "NOC", "NOD", "NOF", "NOH", "NOM", "NOS", "NOZ"]  # the Nameless One by weapon, Dustman robe, zombie
NAMES = [k + w for k in ("STP", "IVP") for w in WHO + NOONE] + ["WMP" + w for w in WHO + ["NAM1"]]
SETS = [h + look + w for h in "ABCDNPSW" for look in "LCP" for w in "FACDH"]  # the character maker's heroes (docs/HERO_ART.md)
HERO_FACES = ["AMZ", "BRB", "SOR", "DRU", "NEC", "PAL", "ASN", "WRL"]  # in the order of their letters
HEROES = ["IVP" + s for s in SETS] + ["STP" + s for s in SETS] + ["WMP" + f for f in HERO_FACES]
SCALE = 4
SHRINK = {"IVPNDM": 3.0, **{"IVP" + w: 4.6 for w in NOONE}}  # less than EE's factor: Nordom lost his eyes, TNO his long hair
SOFT = {"STPANN", "STPDKK", "STPFFG"}  # the 256 colour dither came out as speckle: mixed half and half with a denoised take
FACE = 3          # WMP: 195x153 texels for at most ~210 px on a 4K screen (no mipmaps: bigger would shimmer at 1080p)
FIRST_PAGE = 9600  # MOS9600.PVRZ on; the game's own end at MOS1072
HERO_PAGE = 9200  # MOS9200 to 9343: every paperdoll one, then a sheet portrait and two for the face per hero
HERO_SHRINK = 4.1  # faces.py EE: the heroes' figures were blown up as EE's own
PAGE, PAD = 2048, 4
TWEEN = 4         # shown steps per engine frame: 15 frames/s become 60 (portrait_anim.h kTween)
FILM = "film_net_fp16.safetensors"


def on_black(im):
  out = Image.new("RGB", im.size)
  out.paste(im, (0, 0), im)
  return np.asarray(out)


def padded(a, side=16):
  """The picture in the middle of a cell whose sides are multiples of 16, its edge carried on."""
  h, w = a.shape[:2]
  H, W = (-(-(n + 8) // side) * side for n in (h, w))
  y, x = (H - h) // 2, (W - w) // 2
  return np.pad(a, ((y, H - h - y), (x, W - w - x), (0, 0)), "edge"), x, y


def denoise(a, sigma=0.9, tone=28, k=2):
  """Bilateral filter: evens out dither, keeps edges."""
  n, m = a.shape[:2]
  p = np.pad(a.astype(np.float32), ((k, k), (k, k), (0, 0)), "edge")
  g = ndi.gaussian_filter(p, (0.6, 0.6, 0))
  c, num, den = g[k:k + n, k:k + m], 0, 0
  for y in range(2 * k + 1):
    for x in range(2 * k + 1):
      w = np.exp(-((x - k) ** 2 + (y - k) ** 2) / (2 * sigma ** 2)
                 - ((g[y:y + n, x:x + m] - c) ** 2).sum(-1, keepdims=True) / (2 * tone ** 2))
      num, den = num + w * p[y:y + n, x:x + m], den + w
  return np.round(num / den).astype(np.uint8)


def infer(comfy, tag, frames, hold=False):
  cells = [padded(f) for f in frames]
  h, w = frames[0].shape[:2]
  _, x, y = cells[0]
  c = [x[0] for x in cells]
  if hold: up = P.infer(comfy, tag, c[:1] + [f for f in c[1:] for _ in range(4)])[np.r_[0, 3:4 * len(c) - 3:4]]
  else: up = P.infer(comfy, tag, c)
  return up[:, y * SCALE:(y + h) * SCALE, x * SCALE:(x + w) * SCALE]


# ---------------------------------------------------------------- faces (WMP)

def face_frames(name):
  """(RGB frames, cycles). Some frames have transparent pixels in the key green: they take their neighbour's colour."""
  fr, _, cyc = mos.bam(name)
  out = []
  for f in fr:
    a = np.asarray(f)
    hole = (a[..., 3] == 0) | (a[..., :3] == (0, 255, 0)).all(-1)
    if hole.any() and not hole.all():
      iy, ix = ndi.distance_transform_edt(hole, return_distances=False, return_indices=True)
      a = a[iy, ix]
    out.append(a[..., :3])
  return out, cyc


def face_clips(cyc):
  """Cycles 0..5 are three moods of an idle and an animated cycle: one clip each. The rest are single pictures."""
  clips, seen = [], set()
  for group in [cyc[0] + cyc[1], cyc[2] + cyc[3], cyc[4] + cyc[5]] + cyc[6:]:
    ids = [i for k, i in enumerate(group) if i not in seen and i not in group[:k]]
    seen.update(ids)
    if ids: clips.append(ids)
  return clips


def dense_cycles(cyc):
  """The frame numbers our ten extra cycles go through. Idle cycles 0, 2, 4: their own frames. Animations 1, 3, 5: from the idle
  picture through their frames and back to it, so the start and the end glide too. Single pictures: themselves."""
  return [cyc[c - 1][:1] + cyc[c] + cyc[c - 1][:1] if c in (1, 3, 5) else cyc[c] for c in range(len(cyc))]


def tween_file(name): return os.path.join(WORK, f"{name}_tween.npz")


def tween(a):
  comfy = U.Comfy(a.server)
  say = lambda m: print(f"{time.strftime('%H:%M:%S')} {m}", flush=True)
  os.makedirs(P.TMP, exist_ok=True)
  for n in names(a):
    if n[:3] != "WMP": continue
    if os.path.exists(tween_file(n)): continue
    _, cyc = face_frames(n)
    big = {i: f for p in pieces(n) for i, f in load(p).items()}
    out, t0 = {}, time.time()
    for c, ids in enumerate(dense_cycles(cyc)):
      if len(ids) < 2: continue
      up = film(comfy, f"film_{n}_{c}", [big[i] for i in ids])
      for k in range(len(up)):
        if k % TWEEN: out[f"{c}_{k}"] = np.asarray(Image.fromarray(up[k]).resize((65 * FACE, 51 * FACE), Image.LANCZOS))
    np.savez_compressed(tween_file(n) + ".part.npz", **out)
    os.replace(tween_file(n) + ".part.npz", tween_file(n))
    say(f"{n}: {len(out)} in-between frames in {time.time() - t0:.0f} s")


def film(comfy, tag, frames):
  """FILM on a run of pictures: TWEEN * (n - 1) + 1 pictures."""
  g, lv = {}, []
  for i, f in enumerate(frames):
    buf = os.path.join(P.TMP, f"pstf_{tag}_{i:03d}.png")
    Image.fromarray(f).save(buf)
    g[f"L{i}"] = {"class_type": "LoadImage", "inputs": {"image": comfy.upload(buf)}}
    os.remove(buf)
    if not lv: lv = [f"L{i}", 0]
    else:
      g[f"B{i}"] = {"class_type": "ImageBatch", "inputs": {"image1": lv, "image2": [f"L{i}", 0]}}
      lv = [f"B{i}", 0]
  g["M"] = {"class_type": "FrameInterpolationModelLoader", "inputs": {"model_name": FILM}}
  g["I"] = {"class_type": "FrameInterpolate", "inputs": {"interp_model": ["M", 0], "images": lv, "multiplier": TWEEN}}
  g["S"] = {"class_type": "SaveImage", "inputs": {"filename_prefix": f"pstf_portraits/{tag}", "images": ["I", 0]}}
  ims = [i for o in comfy.run(g)["outputs"].values() for i in o.get("images", [])]
  if len(ims) != TWEEN * (len(frames) - 1) + 1: raise RuntimeError(f"{tag}: {len(ims)} pictures for {len(frames)}")
  out, buf = [], os.path.join(P.TMP, f"{tag}.dl.png")
  for im in ims:
    comfy.download(im, buf)
    out.append(np.asarray(Image.open(buf).convert("RGB")))
  os.remove(buf)
  return out


# ---------------------------------------------------------------- paperdolls (IVP)

def doll(name):
  """(EE's picture RGBA, shrink factor, figure mask in its own size 0..1). IVP*.BMP is the 1999 paperdoll on one flat colour:
  it is laid over EE's picture where the two fit best, and says what is figure."""
  big = mos.mos(name)
  if name in HEROES: return big, HERO_SHRINK, np.ones((big.height, big.width), np.float32), 1.0  # one soft picture, fire and all
  rgb = on_black(big).astype(np.float32).mean(-1)
  b = np.asarray(Image.open(io.BytesIO(mos.vanilla(name, "BMP"))).convert("RGB")).astype(np.float32)
  key = (b == (0, 255, 0)).all(-1)
  flat = b[~key & (b.max(-1) > 0)].astype(np.uint8)
  cols, cnt = np.unique(flat, axis=0, return_counts=True)
  bg = cols[cnt.argmax()].astype(np.float32)
  h, w = key.shape
  yy, xx = np.mgrid[:h, :w]
  r = np.hypot((xx - w / 2) / (w / 2), (yy - h / 2) / (h / 2))
  t = np.clip((b @ bg) / (bg @ bg), 0, 1)  # the dark rim is the flat colour fading out
  rim = np.abs(b - t[..., None] * bg).max(-1) < 14
  fig = ~key & (np.abs(b - bg).max(-1) > 10) & ~(rim & ((r > 0.8) | (t > 0.6)))
  lab, n = ndi.label(fig, np.ones((3, 3)))
  size = ndi.sum_labels(fig, lab, range(1, n + 1))
  fig = np.isin(lab, 1 + np.flatnonzero(size > 12))
  ys, xs = np.nonzero(fig)
  y0, y1, x0, x1 = max(0, ys.min() - 3), ys.max() + 4, max(0, xs.min() - 3), xs.max() + 4
  tm = b.mean(-1)[y0:y1, x0:x1]
  tm = tm - tm.mean()
  best = (-1,)
  for d in np.arange(3.9, 5.25, 0.025):
    s = np.asarray(Image.fromarray(rgb).resize((round(rgb.shape[1] / d), round(rgb.shape[0] / d)), Image.BOX))
    if s.shape[0] < tm.shape[0] or s.shape[1] < tm.shape[1]: continue
    one = np.ones_like(tm)
    c = signal.fftconvolve(s, tm[::-1, ::-1], "valid")
    v = signal.fftconvolve(s * s, one, "valid") - signal.fftconvolve(s, one, "valid") ** 2 / tm.size
    z = c / np.sqrt(np.maximum(v, 1) * (tm ** 2).sum())
    j = np.unravel_index(z.argmax(), z.shape)
    if z.max() > best[0]: best = (z.max(), d, j[1] - x0, j[0] - y0)
  score, d, dx, dy = best
  if score < 0.5: raise RuntimeError(f"{name}: the old figure is not found in the new picture ({score:.2f})")
  H, W = rgb.shape  # the mask in the big picture: x = (xs + dx) * d
  fx, fy = W / round(W / d), H / round(H / d)
  Y, X = np.mgrid[:H, :W]
  wide = ndi.binary_dilation(fig, iterations=1).astype(np.float32)  # EE's blow-up is blurred over a pixel
  m = ndi.map_coordinates(wide, [(Y + 0.5) / fy - dy - 0.5, (X + 0.5) / fx - dx - 0.5], order=1)
  return big, d, np.clip((ndi.gaussian_filter(m, 0.35 * d) - 0.2) / 0.6, 0, 1), score


# ---------------------------------------------------------------- run

def pieces(name):
  """[(work file, frames RGB, hold, frame numbers)]. The file is named after the picture: the same picture is done once."""
  kind = name[:3]
  if kind == "WMP":
    fr, cyc = face_frames(name)
    return [(f"{name}_{k:02d}.npz", [fr[i] for i in ids], len(ids) > 1, ids) for k, ids in enumerate(face_clips(cyc))]
  if kind == "STP":
    if name in HEROES:  # the render itself: the .MOS is DXT5, and its 4x4 blocks came out as steps round the head
      a = np.asarray(Image.open(os.path.join(P.S.HERO_DIR, "x1", f"STP{name[3]}.png")).convert("RGB"))
    else: a = on_black(mos.mos(name))
    takes = [a]
    if name in SOFT:
      takes = [np.round(ndi.gaussian_filter(a.astype(np.float32), (0.6, 0.6, 0))).astype(np.uint8), denoise(a)]
  else:
    big = mos.mos(name)
    d = SHRINK.get(name) or doll(name)[1]
    w, h = big.size
    a = np.asarray(Image.fromarray(on_black(big)).resize((round(w / d), round(h / d)), Image.LANCZOS))
    takes = [a]
  return [(f"{kind}_{hashlib.sha1(a.tobytes()).hexdigest()[:12]}.npz", [a], False, [0]) for a in takes]


def names(a): return [n for n in (HEROES if a.heroes else NAMES) if re.search(a.only, n)]


def first_page(n):
  """Two page numbers each: a file keeps its pages whatever else is built. A hero's sheet portraits are one picture on one page."""
  if n not in HEROES: return FIRST_PAGE + 2 * NAMES.index(n)
  if n[:3] == "IVP": return HERO_PAGE + SETS.index(n[3:])
  at = HERO_PAGE + len(SETS)
  return at + SETS.index(n[3:]) // 15 if n[:3] == "STP" else at + 8 + 2 * HERO_FACES.index(n[3:])


def run(a):
  """One thread per server takes the next piece; a server that goes away gives its piece back and is waited for."""
  os.makedirs(WORK, exist_ok=True)
  os.makedirs(P.TMP, exist_ok=True)
  say = lambda m: print(f"{time.strftime('%H:%M:%S')} {m}", flush=True)
  todo, seen = [], set()
  for n in names(a):
    for p in pieces(n):
      if p[0] in seen or os.path.exists(os.path.join(WORK, p[0])): continue
      seen.add(p[0])
      todo.append((n, p))
  todo.sort(key=lambda t: len(t[1][1]))  # longest first, taken from the end
  total, lock, busy, fails, left = len(todo), threading.Lock(), [0], {}, []
  say(f"{total} pieces to do on {a.server}")

  def work(server):
    comfy = U.Comfy(server)
    while True:
      U.wait_for(comfy, say)
      with lock:
        job = todo.pop() if todo else None
        busy[0] += job is not None
        done = job is None and not busy[0]
      if done: return
      if job is None:  # the others may still give one back
        time.sleep(2)
        continue
      n, (fn, frames, hold, ids) = job
      t0 = time.time()
      try:
        up = infer(comfy, "port_" + fn[:-4], frames, hold)
        part = os.path.join(WORK, fn + ".part.npz")
        np.savez_compressed(part, rgb=up, frame=np.array(ids))
        os.replace(part, os.path.join(WORK, fn))
        say(f"{n} {fn}: {len(frames)} frames in {time.time() - t0:.0f} s on {server}")
      except Exception as ex:
        say(f"{n} {fn}: FAILED on {server}: {str(ex)[-300:]}")
        with lock:
          if not U.lost_server(ex): fails[fn] = fails.get(fn, 0) + 1
          if fails.get(fn, 0) < 3: todo.append(job)
          else: left.append(fn)
      finally:
        with lock: busy[0] -= 1

  ts = [threading.Thread(target=work, args=(s,), daemon=True) for s in a.server.split(",")]
  for t in ts: t.start()
  while any(t.is_alive() for t in ts):  # a server that never comes back does not hold the end up
    with lock:
      if not todo and not busy[0]: break
    time.sleep(1)
  say(f"run: {total - len(left)} pieces done, {len(left)} failed {left}")
  return 1 if left else 0


def load(p):
  z = np.load(os.path.join(WORK, p[0]))
  return {int(i): z["rgb"][k] for k, i in enumerate(z["frame"])}


# ---------------------------------------------------------------- build

def hd_picture(name):
  """The finished STP or IVP picture, RGBA."""
  up = np.mean([load(p)[0].astype(np.float32) for p in pieces(name)], 0)
  up = Image.fromarray(np.round(up).astype(np.uint8))
  if name[:3] == "STP":
    m = np.asarray(mos.mos(name).getchannel("A")).astype(np.float32) / 255
    soft = ndi.zoom(np.pad(m, 4, "edge"), SCALE, order=1, grid_mode=True, mode="nearest")[4 * SCALE:-4 * SCALE, 4 * SCALE:-4 * SCALE]
    a = np.clip((ndi.gaussian_filter(soft, 0.5 * SCALE) - 0.5) * 2.5 + 0.5, 0, 1)  # the frame's notches without stairs
    return Image.fromarray(np.dstack([np.asarray(up), np.round(a * 255).astype(np.uint8)]))
  big, _, m, _ = doll(name)
  src = np.asarray(big)
  fig = np.asarray(up.resize(big.size, Image.LANCZOS)).astype(np.float32)
  rgb = src[..., :3] * (1 - m[..., None]) + fig * m[..., None]
  return Image.fromarray(np.dstack([np.round(rgb).astype(np.uint8), src[..., 3]]))


def hd_faces(name):
  """(RGBA frames by key, cycles of keys): the engine's ten cycles, then our ten with the in-between frames."""
  _, cyc = face_frames(name)
  out = {}
  for p in pieces(name):
    for i, f in load(p).items(): out[i] = Image.fromarray(f).resize((65 * FACE, 51 * FACE), Image.LANCZOS).convert("RGBA")
  dense, z = [], np.load(tween_file(name))
  for c, ids in enumerate(dense_cycles(cyc)):
    keys = ids[:1]
    for k, i in enumerate(ids[1:]):
      for t in range(1, TWEEN):
        key = f"{c}_{k * TWEEN + t}"
        out[key] = Image.fromarray(z[key]).convert("RGBA")
        keys.append(key)
      keys.append(i)
    dense.append(keys)
  return out, cyc + dense


class Pages:
  """Pictures side by side on DXT5 pages, with a border of their own edge (the engine filters linearly). Each resource starts
  its own page, so a screen that shows one portrait loads no other."""

  def __init__(self, first): self.first, self.n, self.files = first, first, []

  def put(self, images):
    """[(page, x, y)] for images of one size"""
    w, h = images[0].size
    cols, rows = PAGE // (w + 2 * PAD), PAGE // (h + 2 * PAD)
    at = []
    for s in range(0, len(images), cols * rows):
      part = images[s:s + cols * rows]
      side = lambda n: next(k for k in (256, 512, 1024, PAGE) if k >= n)
      W = side(min(len(part), cols) * (w + 2 * PAD))
      H = side(-(-len(part) // cols) * (h + 2 * PAD))
      page = np.zeros((H, W, 4), np.uint8)
      for k, im in enumerate(part):
        y, x = (k // cols) * (h + 2 * PAD), (k % cols) * (w + 2 * PAD)
        page[y:y + h + 2 * PAD, x:x + w + 2 * PAD] = np.pad(np.asarray(im), ((PAD, PAD), (PAD, PAD), (0, 0)), "edge")
        at.append((self.n, x + PAD, y + PAD))
      buf = io.BytesIO()
      Image.fromarray(page).save(buf, format="DDS", pixel_format="DXT5")
      pvr = struct.pack("<13I", mos.ie.PVR_MAGIC, 0, 11, 0, 0, 0, H, W, 1, 1, 1, 1, 0) + buf.getvalue()[128:]
      self.files.append((f"MOS{self.n:04d}.PVRZ", struct.pack("<I", len(pvr)) + zlib.compress(pvr, 9)))
      self.n += 1
    return at


def mos_v2(at, size):
  w, h = size
  return struct.pack("<8s4I", b"MOS V2  ", w, h, 1, 24) + struct.pack("<7I", *at, w, h, 0, 0)


def bam_v2(at, size, cycles):
  """at: frame number -> (page, x, y). V2 has no lookup table: every cycle gets its own run of frame entries."""
  w, h = size
  order = list(at)
  entries = [i for c in cycles for i in c]
  fr_at, cyc_at = 32, 32 + 12 * len(entries)
  out = struct.pack("<8s6I", b"BAM V2  ", len(entries), len(cycles), len(order), fr_at, cyc_at, cyc_at + 4 * len(cycles))
  for i in entries: out += struct.pack("<HHhhHH", w, h, 1, 1, order.index(i), 1)  # centre 1,1 as the original: screen px
  s = 0
  for c in cycles:
    out += struct.pack("<HH", len(c), s)
    s += len(c)
  for i in order: out += struct.pack("<7I", *at[i], w, h, 0, 0)
  return out


def ready(n):
  return all(os.path.exists(os.path.join(WORK, p[0])) for p in pieces(n)) and \
      (n[:3] != "WMP" or os.path.exists(tween_file(n)))


def build(a):
  os.makedirs(a.out, exist_ok=True)
  missing = total = made = 0
  for n in names(a):
    if not ready(n):
      missing += 1
      print(f"{n}: not upscaled yet (run, tween)")
      continue
    pg = Pages(first_page(n))
    if n[:3] == "WMP":
      fr, cyc = hd_faces(n)
      size = next(iter(fr.values())).size
      res = (f"{n}.BAM", bam_v2(dict(zip(fr, pg.put(list(fr.values())))), size, cyc))
    else:
      im = hd_picture(n)
      size = im.size
      res = (f"{n}.MOS", mos_v2(pg.put([im])[0], size))
    if pg.n > first_page(n) + (2 if n not in HEROES or n[:3] == "WMP" else 1): raise SystemExit(f"{n}: more than two pages")
    for fn, data in pg.files + [res]:
      with open(os.path.join(a.out, fn), "wb") as f: f.write(data)
      total += len(data)
    made += 1
    print(f"{n}: {size[0]}x{size[1]}, {len(pg.files)} page(s)", flush=True)
  print(f"build: {made} files written to {a.out}, {total / 1048576:.1f} MB, {missing} not upscaled yet")
  return 1 if missing else 0


def sheet(a):
  rows = []
  for n in names(a):
    if not ready(n): continue
    if n[:3] == "WMP":
      old, cyc = face_frames(n)
      new, _ = hd_faces(n)
      ids = [c[len(c) // 2] for c in cyc[:7]]
      row = Image.new("RGB", (7 * 200, 2 * 158), (90, 60, 60))
      for x, i in enumerate(ids):
        row.paste(Image.fromarray(old[i]).resize((195, 153), Image.NEAREST), (x * 200, 0))
        row.paste(new[i].convert("RGB"), (x * 200, 158))
    else:
      h = 600 if n[:3] == "STP" else 790
      row = Image.new("RGB", (1210, h), (90, 60, 60))
      for x, im in enumerate((mos.mos(n), hd_picture(n))):
        im = im.resize((round(im.width * h / im.height), h), Image.BICUBIC)
        row.paste(im, (x * 605, 0), im)
    ImageDraw.Draw(row).text((4, 4), n, (255, 255, 255))
    rows.append(row)
  out = Image.new("RGB", (max(r.width for r in rows), sum(r.height + 6 for r in rows)))
  y = 0
  for r in rows:
    out.paste(r, (0, y))
    y += r.height + 6
  out.save(a.file)
  print(f"{a.file}: {out.size}")


def status(a):
  ps = {p[0]: n for n in names(a) for p in pieces(n)}
  done = sum(os.path.exists(os.path.join(WORK, f)) for f in ps)
  print(f"{done}/{len(ps)} pieces done")


if __name__ == "__main__":
  ap = argparse.ArgumentParser()
  ap.add_argument("cmd", choices=["run", "tween", "build", "sheet", "status"])
  ap.add_argument("file", nargs="?")
  ap.add_argument("--only", default="")
  ap.add_argument("--heroes", action="store_true", help="the character maker's heroes (data/chargen/heroes) in place of the game's people")
  ap.add_argument("--server", default="http://127.0.0.1:8188")
  ap.add_argument("--out", default=OUT)
  a = ap.parse_args()
  sys.exit({"run": run, "tween": tween, "build": build, "sheet": sheet, "status": status}[a.cmd](a))
