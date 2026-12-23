# SPDX-License-Identifier: GPL-2.0-or-later
r"""Colours of the finished HD creatures (.HDS in the game folder) against the original sprites, in every palette the game uses.

  D:\hires\venv\Scripts\python.exe -I tools/hires/palette_audit.py [--who REGEX] [--only REGEX] [--frames 3|0 = all] [--fixed]
      [--top 25] [--sheet OUT.png] [--sheet-of BAM[:FRAME[:ROWS]],..] [--json OUT.json] [--jobs 12]

Creatures the engine recolours: per animation the INI F0xx (clown, colorN, weapon_clown_range) says which palette blocks are
written, the CRE's colour bytes (+0x2C..) and the weapons' opcode 7 which PAL32 rows go there. Every such palette is put on the
original frame and through a model of our shader (kFsRegions / kFs in src/modules/hires/hires_sprites.cpp), with the real .HDS.
--fixed adds the creatures with one palette of their own.

Three parts: FILE lines (stale CRC, a missing file or frame, blocks of the file that are not the ones the engine writes),
one line per animation, then the worst BAMs. Numbers are Lab distances, both pictures blurred by one x1 pixel:
  bad%   share of the body further than FAR from the original's colour
  worst  the worst spot   block  the palette block whose mean colour is furthest off, and by how much
PARTS: small things (hair behind an arm, a blade) hide in bad%; here every palette block of every animation is ranked by how
far its mean colour is off: in how many BAMs over PART_FAR, and the worst. dL = lighter (+) or darker (-) than the original.
SWAPPED: spots the .HDS gives to another block than the original (hair filed as skin), whatever the palette: the blob's size in
x1 px, in how many of the frames looked at. Those texels take that block's colour in every palette.
--sheet: the worst ones, original | HD | where (red = FAR and more), --sort part = the worst parts. Exit 1 = a FILE problem or
a BAM over BAD_SHARE; the parts are for looking at, thin and tiny ones score high on their outline alone.
"""
import argparse, collections, json, os, re, struct, sys, zlib
from concurrent.futures import ProcessPoolExecutor
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import io
import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage as ndi, sparse
import sprites as P
import ieres, packing

S, LUM = P.S, P.LUMA
FAR, BAD_SHARE = 20.0, 10.0
PART_FAR, PART_PX = 15.0, 25  # a palette block's mean colour this far off, over at least so many x1 px
ZOOM = 2          # screen px per x1 px in the model (the game at 2560x1440: 2.15)
SPOT_PX = 8       # a spot in the wrong block counts from this many x1 px
WEAPON_PLACE = 21  # opcode 7's place for the weapon in hand


# ---------------------------------------------------------------- what the engine does with palettes

def slots(kv):
  """[(first palette entry, CRE colour byte 0..6)] of an animation. CGameAnimationTypePlanescapeCharacter::Unmarshal
  (lin 48F300): colorN = V with bit 7 set -> slot (V >> 4) & 7 takes colour byte N-1, the last one wins; DefineRanges
  (lin 68CD50) packs the slots in order, 32 entries each, and they end at entry 255."""
  s = {}
  if kv.get("weapon_clown_range", "-1") != "-1": s[0] = int(kv["weapon_clown_range"])
  if kv.get("clown", "0") != "0":
    for n in range(7):
      v = int(kv.get(f"color{n + 1}", "0"))
      if v & 0x80 and (v >> 4 & 7) < 7: s[v >> 4 & 7] = n
  return [(256 - 32 * (len(s) - i), s[k]) for i, k in enumerate(sorted(s))]


def animations():
  """{animation id: (name, INI keys, BAMs)} of PST's own creatures."""
  own, out = set(S.read_list()), {}
  for n in sorted(n for n, e in ieres.load_key() if e == "0x802" and re.match("F[0-9A-F]{3}$", n)):
    d = (ieres.read(n, "INI") or S.read_res(n, "0x802")).decode("latin1")
    if "[monster_planescape]" not in d.lower(): continue
    part = d.lower().split("[monster_planescape]")[1].split("[sounds]")[0]
    kv = dict((x.strip() for x in l.split("//")[0].split("=", 1)) for l in part.splitlines() if "=" in l)
    bams = []
    for k, v in kv.items():
      if not S.SEQ_KEY.match(k) or re.search("sound|frame|scale", k): continue
      for x in v.upper().split(","):
        x = x.strip()
        b = next((c for c in (x + "B", x, "D" + x[1:] + "B") if c in own), None)
        if b and b not in bams: bams.append(b)
    out[int(n, 16)] = (d.splitlines()[0].strip("/ \t"), kv, bams)
  return out


def all_names(ext):
  return sorted({n for n, e in ieres.load_key() if e == ext} |
                {f[:-4].upper() for f in os.listdir(os.path.join(S.GAME, "override")) if f.upper().endswith("." + ext)})


def cre_colours():
  """{animation id: {seven colour bytes: [CRE, ..]}}"""
  out = collections.defaultdict(lambda: collections.defaultdict(list))
  for n in all_names("CRE"):
    d = ieres.read(n, "CRE")
    if d and d[:4] == b"CRE " and len(d) > 0x34: out[struct.unpack_from("<I", d, 0x28)[0] & 0xFFFF][tuple(d[0x2C:0x33])].append(n)
  return out


def weapon_rows():
  """{PAL32 row: an item} of every item that colours the weapon in hand."""
  out = {}
  for n in all_names("ITM"):
    d = ieres.read(n, "ITM")
    if not d or d[:4] != b"ITM " or len(d) < 0x72: continue
    fx, first, cnt = struct.unpack_from("<IHH", d, 0x6A)
    for i in range(first, first + cnt):
      op, _, _, p1, p2 = struct.unpack_from("<HBBII", d, fx + 48 * i)
      if op == 7 and p2 == WEAPON_PLACE: out.setdefault(p1 & 255, n)
  return out


_pal32 = None
def pal32():
  global _pal32
  if _pal32 is None: _pal32 = np.asarray(Image.open(io.BytesIO(S.read_res("PAL32", "BMP"))).convert("RGB"))
  return _pal32


def palettes(kv, cres, rows):
  """[(label, ((first entry, PAL32 row), ..))]: every different palette the game puts on this animation."""
  sl, seen = slots(kv), {}
  if not sl: return [("own", ())]
  for col, who in sorted(cres.items()):
    seen.setdefault(tuple((at, col[n]) for at, n in sl), who[0] + (f"+{len(who) - 1}" if len(who) > 1 else ""))
  if sl[0][0] == 224 and len(sl) == 1:  # one block: the weapon
    for r, item in rows.items(): seen.setdefault(((224, r),), item)
  return [(who, p) for p, who in seen.items()]


def painted(pal, p):
  pal = pal.copy()
  for at, row in p: pal[at:at + 32] = pal32()[row]
  return pal


# ---------------------------------------------------------------- the .HDS file and the shader

def read_hds(path):
  d = open(path, "rb").read()
  magic, ver, scale, margin, nf, nc, ofr, _, _, _, crc = struct.unpack_from("<4sHBBHHIIIII", d)
  if magic != b"HDS1": raise ValueError(f"{path}: not an HDS file")
  return d, ver, scale, margin, [struct.unpack_from("<HHhhII", d, ofr + 16 * i) for i in range(nf)], crc


def hds_frame(h, i):
  """(RGBA x4, x1 texels, blocks x4 or None)"""
  d, ver, sc, mg, fr, _ = h
  w, hh, _, _, at, n = fr[i]
  if not n: return None
  b, w, hh = packing.unpack(d[at:at + n]), w + 2 * mg, hh + 2 * mg
  W, H = w * sc, hh * sc
  nb, nl = ((W + 3) // 4) * ((H + 3) // 4) * 16, w * hh * 4
  buf = io.BytesIO()
  Image.new("RGBA", (W, H)).save(buf, format="DDS", pixel_format="DXT5")
  hd = np.asarray(Image.open(io.BytesIO(buf.getvalue()[:128] + bytes(b[:nb]))).convert("RGBA"))
  low = np.frombuffer(b, np.uint8, nl, nb).reshape(hh, w, 4)
  return hd, low, np.frombuffer(b, np.uint8, W * H, nb + nl).reshape(H, W) if ver >= 2 else None


def box(a, n): return a.reshape(a.shape[0] // n, n, a.shape[1] // n, n, *a.shape[2:]).mean((1, 3))


def blur(a, s): return ndi.gaussian_filter(a, (s, s) + (0,) * (a.ndim - 2), mode="constant", truncate=2.5)


class Model:
  """One frame ready for any palette: the shader's weights do not depend on it, so each palette is one product."""

  def __init__(self, bam, i, hds):
    f, mg = bam.frames[i], hds[3]
    self.idx = np.pad(f.idx, mg)
    self.body = np.pad(P.body(f.idx), mg)
    self.hd, self.low, self.seg = hds_frame(hds, i)
    n = hds[2] // ZOOM
    a = self.hd[..., 3] / 255.0
    self.alpha = box(a, n)
    if self.seg is None:
      self.hc = box(self.hd[..., :3] / 255.0 * a[..., None], n) / np.maximum(self.alpha, 1e-3)[..., None]
      return
    H, W = self.body.shape
    y4, G, r1 = self.hd[..., :3] @ LUM / 255, self.low[..., :3] @ LUM / 255, self.low[..., 3]
    py, px = np.meshgrid((np.arange(H * ZOOM) + .5) / ZOOM, (np.arange(W * ZOOM) + .5) / ZOOM, indexing="ij")
    self.parts = []
    for b in np.unique(self.seg[a > 0]):
      m = a * (self.seg == b)
      cover = box(m, n)
      y = box(m * y4, n) / np.maximum(cover, 1e-5)
      on = np.nonzero(cover.ravel() > 1e-3)[0]
      ys, xs, yy = py.ravel()[on], px.ravel()[on], y.ravel()[on]
      ri, ci, wi, ng = [], [], [], np.zeros(len(on))
      for j in range(-2, 3):
        for k in range(-2, 3):
          qy, qx = np.floor(ys).astype(int) + j, np.floor(xs).astype(int) + k
          ok = (qy >= 0) & (qy < H) & (qx >= 0) & (qx < W)
          cy, cx = qy.clip(0, H - 1), qx.clip(0, W - 1)
          ok &= (np.minimum(r1[cy, cx], 7) == b) & (r1[cy, cx] < 253)
          g = G[cy, cx]
          w = ok * np.exp(-((qy + .5 - ys) ** 2 + (qx + .5 - xs) ** 2) / 2) * (np.exp(-((g - yy) / .1) ** 2 / 2) + 1e-3)
          at = np.nonzero(w)[0]
          ri.append(at); ci.append(self.idx[cy[at], cx[at]]); wi.append(w[at])
          ng += w * g
      sw = np.bincount(np.concatenate(ri), np.concatenate(wi), len(on))
      mix = sparse.csr_matrix((np.concatenate(wi), (np.concatenate(ri), np.concatenate(ci))), (len(on), 256))
      mix = sparse.diags(1 / np.maximum(sw, 1e-12)) @ mix
      gain = np.clip((yy + .02) / (ng / np.maximum(sw, 1e-12) + .02), .5, 1.8)
      self.parts.append((on, cover.ravel()[on] * (sw > 0), mix, gain))

  def swapped(self):
    """[(block, block the file has there, x1 px)]: connected spots of SPOT_PX and more."""
    if self.seg is None: return []
    own = np.where(self.body, self.low[..., 3], 255)
    n, a = self.hd.shape[0] // own.shape[0], self.hd[..., 3] / 255.0
    ids = [int(b) for b in np.unique(own) if b < 8]
    share = np.stack([box(a * (self.seg == b), n) for b in ids])
    has, out = np.where(share.max(0) > .5, np.array(ids)[share.argmax(0)], own), []
    for b in ids:
      for c in ids:
        if b == c: continue
        lab, k = ndi.label((own == b) & (has == c))
        if k: out += [(b, c, int(v)) for v in np.bincount(lab.ravel())[1:] if v >= SPOT_PX]
    return out

  def original(self, pal):
    """x1 (RGB 0..1, mask)"""
    return pal[self.idx] / 255.0 * self.body[..., None], self.body.astype(float)

  def shown(self, pal):
    """The HD picture at ZOOM: (RGB 0..1 premultiplied, alpha)"""
    if self.seg is None:
      e, m = self.original(pal)
      up = lambda t: ndi.zoom(blur(t, P.BLUR), [ZOOM, ZOOM] + [1] * (t.ndim - 2), order=1, grid_mode=True, mode="nearest")
      ec = up(e) / np.maximum(up(m), .02)[..., None]
      l = ndi.zoom(self.low / 255.0, (ZOOM, ZOOM, 1), order=1, grid_mode=True, mode="nearest")
      lc = l[..., :3] / np.maximum(l[..., 3:], .02)
      gain = np.clip((ec @ LUM) / np.maximum(lc @ LUM, .03), 0, 2)[..., None]
      return np.clip(ec + (self.hc - lc) * gain, 0, 1) * self.alpha[..., None], self.alpha
    n = self.alpha.size
    col, got = np.zeros((n, 3)), np.zeros(n)
    for on, cover, mix, gain in self.parts:
      col[on] += cover[:, None] * np.clip(mix @ (pal / 255.0) * gain[:, None], 0, 1)
      got[on] += cover
    col = (col / np.maximum(got, 1e-5)[:, None]).reshape(*self.alpha.shape, 3)
    return col * self.alpha[..., None], self.alpha


def lab(rgb):
  c = np.clip(rgb, 0, 1)
  c = np.where(c > .04045, ((c + .055) / 1.055) ** 2.4, c / 12.92)
  x = c @ np.array([[.4124, .3576, .1805], [.2126, .7152, .0722], [.0193, .1192, .9505]]).T / np.array([.9505, 1, 1.089])
  f = np.where(x > .008856, np.cbrt(x), 7.787 * x + 16 / 116)
  return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])], -1)


def compare(m, pal):
  """(distance per x1 px, where it counts, {block: (n, distance of the means, dL)}) of the HD picture to the original."""
  e, em = m.original(pal)
  h, ha = m.shown(pal)
  h, ha = box(h, ZOOM), box(ha, ZOOM)
  ew, hw = blur(em, 1.0), blur(ha, 1.0)
  le, lh = lab(blur(e, 1.0) / np.maximum(ew, .02)[..., None]), lab(blur(h, 1.0) / np.maximum(hw, .02)[..., None])
  on = m.body & (ew > .55) & (hw > .4)
  d = np.sqrt(((le - lh) ** 2).sum(-1)) * on
  solid, blocks = on & (ha > .9), {}
  for b in np.unique(m.idx[solid] // 32):
    k = solid & (m.idx // 32 == b)
    if k.sum() < PART_PX: continue
    a, c = lab(e[k].mean(0)), lab((h[k] / ha[k][:, None]).mean(0))
    blocks[int(b)] = (int(k.sum()), float(np.sqrt(((a - c) ** 2).sum())), float(c[0] - a[0]))
  return d, on, blocks


# ---------------------------------------------------------------- the sweep

def pick(bam, h, n):
  """n frames spread over the file, from those with a body worth measuring."""
  ok = [i for i, f in enumerate(bam.frames) if h[4][i][5] and P.body(f.idx).sum() > 30]
  if not n or len(ok) <= n: return ok
  return [ok[int((k + .5) * len(ok) / n)] for k in range(n)]


def file_problems(name, bam, raw, h, written, clown):
  """What is wrong with the file before any colour is compared. written: palette entries the engine paints over."""
  out, used = [], np.zeros(256, int)
  for f in bam.frames: used += np.bincount(f.idx.ravel(), minlength=256)
  if h[5] != zlib.crc32(raw): out.append("made from another BAM (CRC)")
  gone = [i for i, f in enumerate(bam.frames) if P.body(f.idx).sum() > 4 and not h[4][i][5]]
  if gone: out.append(f"{len(gone)} frames with no HD picture (first {gone[0]})")
  key = {k for k in map(int, set(P.regions(bam)) - {0}) if used[32 * k:32 * k + 32].any()}
  eng = {at // 32 for at in written if used[at:at + 32].any()}
  if clown and eng - key: out.append(f"the engine recolours block {sorted(eng - key)}, which holds no key colours (the original is off too)")
  if key - eng: out.append(f"key colours in block {sorted(key - eng)} that the engine never recolours (the original shows them raw)")
  if (key & eng) and h[1] < 2: out.append("recoloured, but the file has no block map")
  return out


def check(job):
  name, anims, nframes, folder = job  # anims: [(animation id, palettes, slots)]
  path = os.path.join(folder, f"{name}.HDS")
  if not os.path.exists(path): return name, ["no HD file"], []
  bam, raw = S.load_bam(name)
  h, probs, rows = read_hds(path), [], []
  for a, _, sl in anims:
    for p in file_problems(name, bam, raw, h, [at for at, _ in sl], len(sl) > 0):
      if p not in probs: probs.append(p)
  for i in pick(bam, h, nframes):
    m, done = Model(bam, i, h), {}
    swapped = m.swapped()
    for a, pals, _ in anims:
      for who, p in pals:
        if p not in done:
          d, on, blocks = compare(m, painted(bam.palette, p))
          n = max(int(on.sum()), 1)
          b = max(blocks.items(), key=lambda x: x[1][1], default=(0, (0, 0.0, 0.0)))
          done[p] = dict(bad=100 * float((d > FAR).sum()) / n, mean=float(d.sum()) / n, worst=float(d.max()), px=n,
                         block=b[0], block_n=b[1][0], block_d=b[1][1], block_dl=b[1][2],
                         blocks=blocks)
        rows.append(dict(done[p], anim=a, bam=name, frame=i, who=who, rows=[r for _, r in p], swapped=swapped))
  return name, probs, rows


def picture(row, zoom=4):
  """original | HD | where"""
  bam, _ = S.load_bam(row["bam"])
  m = Model(bam, row["frame"], read_hds(os.path.join(P.OUT, row["bam"] + ".HDS")))
  pal = painted(bam.palette, row["pal"])
  e, em = m.original(pal)
  h, ha = m.shown(pal)
  d, on, _ = compare(m, pal)
  bg = np.array(P.BG) / 255
  big = lambda a, k: np.repeat(np.repeat(a, k, 0), k, 1)
  heat = np.stack([.25 + .75 * np.clip(d / FAR, 0, 1), .25 * (1 - np.clip(d / FAR, 0, 1)), .25 * (1 - np.clip(d / FAR, 0, 1))], -1) * on[..., None]
  ims = [big(e + bg * (1 - em[..., None]), zoom), big(h + bg * (1 - ha[..., None]), zoom // ZOOM), big(heat, zoom)]
  ys, xs = np.nonzero(m.body)  # some frames are mostly empty
  y0, x0, y1, x1 = max(ys.min() - 3, 0), max(xs.min() - 3, 0), ys.max() + 4, xs.max() + 4
  ims = [i[y0 * zoom:y1 * zoom, x0 * zoom:x1 * zoom] for i in ims]
  return Image.fromarray((np.concatenate(ims, 1).clip(0, 1) * 255).astype(np.uint8))


def sheet(rows, out, cols=3):
  ims = []
  for r in rows:
    im = picture(r)
    o = Image.new("RGB", (max(im.width, 330), im.height + 26))
    o.paste(im, (0, 26))
    t = ImageDraw.Draw(o)
    t.text((2, 1), f"{r['bam']}/{r['frame']} {r['who']} {r['rows']}", fill=(255, 255, 0))
    t.text((2, 13), f"bad {r['bad']:.0f}% worst {r['worst']:.0f} block {r['block']}: {r['block_d']:.0f} (dL {r['block_dl']:+.0f})", fill=(255, 255, 0))
    ims.append(o)
  h, at = [0] * cols, []
  w = max(i.width for i in ims) + 6
  for i in ims:
    c = h.index(min(h)); at.append((c * w, h[c])); h[c] += i.height + 6
  o = Image.new("RGB", (w * cols, max(h)))
  for i, p in zip(ims, at): o.paste(i, p)
  o.save(out)


def main():
  ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
  ap.add_argument("--who", default="", help="animation name")
  ap.add_argument("--only", default="", help="BAM name")
  ap.add_argument("--frames", type=int, default=3)
  ap.add_argument("--fixed", action="store_true")
  ap.add_argument("--top", type=int, default=25)
  ap.add_argument("--sheet", default="")
  ap.add_argument("--sort", choices=["bad", "part"], default="bad", help="what --sheet shows")
  ap.add_argument("--sheet-of", default="")
  ap.add_argument("--json", default="")
  ap.add_argument("--dir", default=P.OUT, help="the .HDS files (x4 or x2)")
  ap.add_argument("--jobs", type=int, default=12)
  a = ap.parse_args()
  P.OUT = a.dir
  an, cres, weapons = animations(), cre_colours(), weapon_rows()
  want = [x.split(":") for x in a.sheet_of.split(",") if x]
  only = "|".join(f"^{x[0]}$" for x in want) or a.only
  jobs, pals = collections.defaultdict(list), {}
  for k, (name, kv, bams) in an.items():
    sl = slots(kv)
    if (not sl and not a.fixed) or (a.who and not re.search(a.who, name, re.I)): continue
    pals[k] = palettes(kv, cres.get(k, {}), weapons)
    for b in bams:
      if not only or re.search(only, b, re.I): jobs[b].append((k, pals[k], sl))
  jobs = [(b, x, a.frames, a.dir) for b, x in jobs.items() if b not in P.NOT_HERE]
  rows, probs = [], []
  with ProcessPoolExecutor(a.jobs) as ex:
    for name, p, r in ex.map(check, jobs, chunksize=2):
      probs += [(name, x) for x in p]
      rows += r
  look = {(k, who): p for k, v in pals.items() for who, p in v}
  for r in rows: r["pal"] = look[r["anim"], r["who"]]
  if a.json: json.dump(rows, open(a.json, "w"))
  by = collections.defaultdict(list)
  for n, p in probs: by[p].append(n)
  for p, n in sorted(by.items()): print(f"FILE {p}: {' '.join(sorted(n))}")
  if not rows: sys.exit("nothing compared (an animation no CRE uses has no palettes)")
  idle = [f"{k:04X} {an[k][0]}" for k, v in pals.items() if not v]
  if idle: print("no CRE uses: " + ", ".join(idle))
  print(f"\n{len(jobs)} BAMs, {len({(r['bam'], r['frame']) for r in rows})} frames, {len(rows)} comparisons")
  print(f"{'animation':42} pal  mean  bad%: median  95%   max   worst BAM/frame, creature, rows")
  per = collections.defaultdict(list)
  for r in rows: per[r["anim"]].append(r)
  for k, v in sorted(per.items(), key=lambda x: -np.percentile([r["bad"] for r in x[1]], 95)):
    b, w = [r["bad"] for r in v], max(v, key=lambda r: r["bad"])
    print(f"{k:04X} {an[k][0][:36]:37}{len(pals[k]):4} {np.mean([r['mean'] for r in v]):5.1f} {np.median(b):12.1f} {np.percentile(b, 95):5.1f} {max(b):5.1f}"
          f"   {w['bam']}/{w['frame']} {w['who']} {w['rows']}")
  worst = {}
  for r in rows:
    if r["bad"] > worst.get(r["bam"], r)["bad"] or r["bam"] not in worst: worst[r["bam"]] = r
  worst = sorted(worst.values(), key=lambda r: -r["bad"])
  over = [r for r in worst if r["bad"] > BAD_SHARE]
  print(f"\n{len(over)} of {len(worst)} BAMs over {BAD_SHARE:.0f} % in their worst palette")
  for r in worst[:a.top]:
    print(f"{r['bam']}/{r['frame']:<4} {r['who']:12} {str(r['rows']):22} bad {r['bad']:5.1f}%  worst {r['worst']:5.1f}  block {r['block']}: {r['block_d']:.1f} (dL {r['block_dl']:+.1f})")
  part = {}  # (animation, block) -> BAM -> its worst row
  for r in rows:
    for b, (n, d, dl) in r["blocks"].items():
      q = part.setdefault((r["anim"], b), {})
      if r["bam"] not in q or d > q[r["bam"]]["block_d"]: q[r["bam"]] = dict(r, block=b, block_n=n, block_d=d, block_dl=dl)
  part = [(k, sum(r["block_d"] > PART_FAR for r in q.values()), len(q), max(q.values(), key=lambda r: r["block_d"])) for k, q in part.items()]
  part = sorted((x for x in part if x[1]), key=lambda x: -x[3]["block_d"])
  print(f"\nPARTS: palette blocks whose mean colour is over {PART_FAR:.0f} off somewhere")
  for (k, b), n, of, r in part[:a.top]:
    print(f"{k:04X} {an[k][0][:32]:33} block {b}: {n:2} of {of:2} BAMs  {r['block_d']:5.1f} (dL {r['block_dl']:+5.1f}) over {r['block_n']:4} px  {r['bam']}/{r['frame']} {r['who']} {r['rows']}")
  seen, spots = set(), collections.defaultdict(dict)  # (animation, block, block shown) -> (BAM, frame) -> row
  looked = collections.defaultdict(set)
  for r in rows:
    looked[r["anim"]].add((r["bam"], r["frame"]))
    if (r["anim"], r["bam"], r["frame"]) in seen: continue
    seen.add((r["anim"], r["bam"], r["frame"]))
    for b, c, n in r["swapped"]:
      q = spots[r["anim"], b, c]
      q[r["bam"], r["frame"]] = max(n, q.get((r["bam"], r["frame"]), 0))
  print(f"\nSWAPPED: spots of {SPOT_PX}+ x1 px in another palette block than the original's")
  for (k, b, c), q in sorted(spots.items(), key=lambda x: -len(x[1]) * np.mean(list(x[1].values())))[:a.top]:
    (bam, f), n = max(q.items(), key=lambda x: x[1])
    print(f"{k:04X} {an[k][0][:32]:33} block {b} shown as {c}: {len(q):3} of {len(looked[k]):3} frames, largest {n:3} px  {bam}/{f}")
  show = worst[:a.top] if a.sort == "bad" else [x[3] for x in part[:a.top]]
  if want:
    show = []
    for w in want:
      v = [r for r in rows if r["bam"] == w[0].upper() and (len(w) < 2 or not w[1] or r["frame"] == int(w[1])) and
           (len(w) < 3 or r["rows"] == [int(x) for x in w[2].split("-")])]
      if v: show.append(max(v, key=lambda r: r["bad"]))
  if a.sheet and show: sheet(show, a.sheet)
  sys.exit(1 if over or any("off too" not in p and "raw)" not in p for p in by) else 0)


if __name__ == "__main__": main()
