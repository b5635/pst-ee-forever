# SPDX-License-Identifier: GPL-2.0-or-later
"""Compares finished HD art with the original it was made from: shrunk back to x1, where is it another picture?

  D:\\hires\\venv\\Scripts\\python.exe -I tools/hires/audit.py sprites|effects|anims|areas [--only REGEX] [--top 25] [--sheet OUT.png] [--jobs 4]

Per frame (per map for areas) the worst spot: the difference of old and new, both blurred over a few x1 pixels, so fine detail does
not count and a missing limb, a ghost, a wrong colour or a black patch does. Levels of 255; about 10 to 20 is normal for dotted or
noisy art. --sheet: the worst ones, old | new | where. Every checked file is remembered in D:\\hires\\work\\audit_<kind>.json
(by its date), so a run over a growing batch only looks at what is new.
"""
import argparse, importlib, json, os, re, sys
from concurrent.futures import ProcessPoolExecutor

os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import numpy as np  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402
from scipy import ndimage as ndi  # noqa: E402

Image.MAX_IMAGE_PIXELS = None
WORK = r"D:\hires\work"
MODULE = {"sprites": "sprites", "effects": "effects", "anims": "area_anims"}
BLUR = 2.0


def spot(old, new):
  """(worst blurred difference, y, x, mean difference): both x1 RGB."""
  g = lambda v: ndi.gaussian_filter(v.astype(np.float32), (BLUR, BLUR, 0))
  d = np.abs(g(old) - g(new)).max(-1)
  y, x = np.unravel_index(d.argmax(), d.shape)
  return float(d[y, x]), int(y), int(x), float(d.mean())


def box(v): return v.astype(np.float32).reshape(v.shape[0] // 4, 4, v.shape[1] // 4, 4, 3).mean((1, 3))


def old_frame(kind, name, i, cell):
  m = importlib.import_module(MODULE[kind])
  if kind == "anims": return m.picture(name, i)[0]
  return m.frame_cell((m.load_bam if kind == "effects" else m.S.load_bam)(name)[0], i, cell)


def check_clip(job):
  kind, name, c, fn = job
  z = np.load(fn)
  rgb, cell, worst = z["rgb"], tuple(int(v) for v in z["cell"]), (0, 0, 0, 0)
  at = 0
  for j, i in enumerate(z["frame"]):
    s = spot(old_frame(kind, name, int(i), cell), box(rgb[j]))
    if s[0] > worst[0]: worst, at = s, int(i)
  return f"{name}_{c:02d}", [os.path.getmtime(fn), round(worst[0], 1), at, worst[1], worst[2], round(worst[3], 2)]


def check_area(job):
  wed, x1, x4 = job
  a = np.asarray(Image.open(x1).convert("RGB"))
  b = Image.open(x4).convert("RGB")
  if b.size != (a.shape[1] * 4, a.shape[0] * 4): return wed, [os.path.getmtime(x4), 999.0, 0, 0, 0, 0]
  worst, total, n = (0, 0, 0, 0), 0.0, 0
  for y in range(0, a.shape[0], 512):
    h = min(512, a.shape[0] - y)
    s = spot(a[y:y + h], box(np.asarray(b.crop((0, y * 4, b.width, (y + h) * 4)))))
    total, n = total + s[3] * h, n + h
    if s[0] > worst[0]: worst = (s[0], s[1] + y, s[2], 0)
  return wed, [os.path.getmtime(x4), round(worst[0], 1), 0, worst[1], worst[2], round(total / n, 2)]


def jobs(kind, only):
  if kind == "areas":
    for w in sorted(os.listdir(WORK)):
      x1, x4 = (os.path.join(WORK, w, f"{w}-{k}.png") for k in ("x1", "master-x4"))
      if os.path.exists(x4) and os.path.exists(x1) and (not only or re.search(only, w, re.I)): yield w, x4, check_area, (w, x1, x4)
    return
  m = importlib.import_module(MODULE[kind])
  have = {f for d in (m.WORK, getattr(m, "HERO_WORK", "")) if os.path.isdir(d) for f in os.listdir(d)}  # the heroes' clips are in a folder of their own
  for n in m.names(only):
    c = 0
    while os.path.basename(m.clip_file(n, c)) in have or (c == 0 and any(f.startswith(n + "_") for f in have)):
      fn = m.clip_file(n, c)
      if os.path.exists(fn): yield f"{n}_{c:02d}", fn, check_clip, (kind, n, c, fn)
      c += 1


def picture(kind, key, r):
  if kind == "areas":
    a = np.asarray(Image.open(os.path.join(WORK, key, f"{key}-x1.png")).convert("RGB"))
    y, x = max(0, min(r[3] - 80, a.shape[0] - 160)), max(0, min(r[4] - 80, a.shape[1] - 160))
    old = a[y:y + 160, x:x + 160]
    new = np.asarray(Image.open(os.path.join(WORK, key, f"{key}-master-x4.png")).convert("RGB").crop((x * 4, y * 4, x * 4 + 640, y * 4 + 640)))
  else:
    name, c = key.rsplit("_", 1)
    z = np.load(importlib.import_module(MODULE[kind]).clip_file(name, int(c)))
    j = list(z["frame"]).index(r[2])
    old, new = old_frame(kind, name, r[2], tuple(int(v) for v in z["cell"])), z["rgb"][j]
  old = np.repeat(np.repeat(old, 4, 0), 4, 1)
  d = np.abs(np.repeat(np.repeat(ndi.gaussian_filter(box(old), (BLUR, BLUR, 0)) - ndi.gaussian_filter(box(new), (BLUR, BLUR, 0)), 4, 0), 4, 1))
  return np.hstack([old, new, np.clip(d * 4, 0, 255).astype(np.uint8)])


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("kind", choices=["areas", *MODULE])
  ap.add_argument("--only", default="")
  ap.add_argument("--top", type=int, default=25)
  ap.add_argument("--sheet", default="")
  ap.add_argument("--jobs", type=int, default=4)
  a = ap.parse_args()
  store = os.path.join(WORK, f"audit_{a.kind}.json")
  seen = json.load(open(store)) if os.path.exists(store) else {}
  todo, keys = [], []
  for key, fn, f, j in jobs(a.kind, a.only):
    keys.append(key)
    if key not in seen or seen[key][0] != os.path.getmtime(fn): todo.append((f, j))
  with ProcessPoolExecutor(a.jobs) as ex:
    for x in [ex.submit(f, j) for f, j in todo]:
      try: k, r = x.result()
      except Exception as e: print(f"FAILED {str(e)[-200:]}"); continue
      seen[k] = r
  json.dump(seen, open(store, "w"))
  rows = sorted(((seen[k], k) for k in keys if k in seen), key=lambda r: -r[0][1])
  v = [r[0][1] for r in rows]
  if not v: return print("nothing there yet")
  print(f"{a.kind}: {len(rows)} checked ({len(todo)} new), worst spot: median {np.median(v):.0f}, 95% {np.percentile(v, 95):.0f}, max {max(v):.0f}")
  for r, k in rows[:a.top]: print(f"{k:14} {r[1]:6.1f}  frame {r[2]:4d} at {r[4]},{r[3]}  mean {r[5]}")
  if a.sheet:
    im = [Image.fromarray(picture(a.kind, k, r)) for r, k in rows[:a.top]]
    im = [i.resize((960, int(i.height * 960 / i.width))) for i in im]
    for i, (r, k) in zip(im, rows): ImageDraw.Draw(i).text((4, 4), f"{k} {r[1]:.0f}", fill=(255, 255, 0))
    cols, y = [0, 0], []
    for i in im:
      c = cols.index(min(cols)); y.append((i, c * 966, cols[c])); cols[c] += i.height + 6
    o = Image.new("RGB", (1926, max(cols)))
    for i, x, t in y: o.paste(i, (x, t))
    o.save(a.sheet)


if __name__ == "__main__": main()
