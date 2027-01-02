# SPDX-License-Identifier: GPL-2.0-or-later
r"""Art and sounds of the deaths module (src/modules/deaths): what is left of a body torn to pieces, rubble of ice and stone.

  python -I tools/death_art.py extract    data/deaths/{SPBLOOD,SPCHUNKS}.BAM from BG2:EE, data/override/PF{GIB,GIB2,ICEBRK,STNBRK}.WAV
  python -I tools/death_art.py atlas      data/deaths/gibs.bin: the original pictures, what the mod ships
  python -I tools/death_art.py check      the files are there and as the C++ side reads them
  D:\hires\venv\Scripts\python.exe -I tools/death_art.py hd [--server URL] [--out DIR] [--preview OUT.png]
                                          SPBLOOD.HDS, SPCHUNKS.HDS: four times as big (SeedVR2), part of the HD effects download

SPBLOOD = BG2's gibs (CGameSprite::Shatter, lin 553D70, throws them as animations 0x200..0x240): 5 pieces, 6 turning frames each.
SPCHUNKS = its lumps of ice and stone (0x100): 30, each its own. PST:EE ships neither. BG2 has no sound for them (CGameChunk is given an empty name),
so the wet burst is Icewind Dale's (GORE, GORE2), ice and stone are its hits on rock with the ringing of the splinters made here.

gibs.bin: "PFG1", u16 width, height, cell, columns, frames, then per frame i16 w, h, cx, cy (it lies at 1, 1 of its cell), then
packing.pack(RGBA8 rows, straight alpha). The HD files are drawn in its place while [hires] effects is on.
"""
import array
import math
import os
import random
import struct
import subprocess
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.append(HERE)  # after the standard library: tools/re.py must not shadow `re`
BG2 = "E:/Baldur's Gate II - Enhanced Edition"
IWD = "E:/Icewind Dale Enhanced Edition"
OUT = os.path.join(ROOT, "data", "deaths")
OVERRIDE = os.path.join(ROOT, "data", "override")
BAMS = ("SPBLOOD", "SPCHUNKS")
SOUNDS = ("PFGIB", "PFGIB2", "PFICEBRK", "PFSTNBRK")
COLUMNS, RATE = 10, 22050
GIB_LATE = 0.07  # s after the hit


def game(folder):
  import ieres
  ieres.GAME, ieres._bifs = folder, {}
  key = ieres.load_key()
  return lambda name, ext: ieres.from_bif(*key[(name, ext)])


def samples(wav):
  p = subprocess.run(["ffmpeg", "-v", "error", "-i", "-", "-f", "s16le", "-ac", "1", "-ar", str(RATE), "-"], input=wav, capture_output=True, check=True)
  a = array.array("h", p.stdout)
  return [x / 32768 for x in a]


def mix(n, parts):
  """parts: (samples, start s, gain, speed)."""
  out = [0.0] * n
  for s, at, gain, speed in parts:
    a = int(at * RATE)
    for i in range(int((len(s) - 1) / speed)):
      if a + i >= n: break
      p = i * speed
      j = int(p)
      out[a + i] += gain * (s[j] + (s[j + 1] - s[j]) * (p - j))
  return out


def ring(rng, n, count, lo, hi, first, spread, decay, gain):
  """Splinters that ring as they fly and land: short damped tones, dense at first."""
  out = [0.0] * n
  for _ in range(count):
    at = first + spread * rng.random() ** 2.2
    f0, d, g = lo * (hi / lo) ** rng.random(), decay * rng.uniform(0.4, 1.3), gain * rng.uniform(0.2, 1.0) * math.exp(-1.6 * at)
    a = int(at * RATE)
    for f, w in ((f0, 1.0), (f0 * 2.76, 0.45), (f0 * 5.4, 0.2)):  # a struck bar's partials
      if f > RATE * 0.46: continue
      ph = rng.random() * 6.28
      for i in range(min(n - a, int(5 * d * RATE))):
        t = i / RATE
        out[a + i] += g * w * math.exp(-t / d) * math.sin(6.2832 * f * t + ph) * min(1.0, t / 0.0008)
  return out


def loudest(s):
  """RMS of the loudest 100 ms, in dB."""
  w = RATE // 10
  return 20 * math.log10(max(math.sqrt(sum(x * x for x in s[i:i + w]) / w) for i in range(0, len(s) - w + 1, w // 4)))


def louder(s, db):
  """Turned up until its loudest 100 ms are at db, the peaks rounded off (tanh), never clipped."""
  lo, hi = 0.1, 100.0
  for _ in range(30):
    k = math.sqrt(lo * hi)
    if loudest([0.95 * math.tanh(k * x) for x in s]) < db: lo = k
    else: hi = k
  return [0.95 * math.tanh(lo * x) for x in s]


def write(name, s, peak):
  """peak None = as it is."""
  top = max(abs(x) for x in s)
  if peak is None: peak = top
  tail = int(0.08 * RATE)
  s = [x * min(1.0, (len(s) - i) / tail) for i, x in enumerate(s)]
  pcm = array.array("h", [int(max(-1, min(1, x * peak / top)) * 32767) for x in s]).tobytes()
  subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "s16le", "-ar", str(RATE), "-ac", "1", "-i", "-", "-c:a", "libvorbis", "-q:a", "5", "-map_metadata", "-1",
                  "-fflags", "+bitexact", "-flags:a", "+bitexact", "-f", "ogg", os.path.join(OVERRIDE, name + ".WAV")], input=pcm, check=True)


def extract():
  os.makedirs(OUT, exist_ok=True)
  get = game(BG2)
  for n in BAMS:
    b = get(n, "BAM")
    if b[:4] == b"BAMC": b = zlib.decompress(b[12:])
    with open(os.path.join(OUT, n + ".BAM"), "wb") as f: f.write(b)
  get = game(IWD)
  wav = lambda n: samples(get(n, "WAV"))
  rng = random.Random(5)
  for out, src in (("PFGIB", "GORE"), ("PFGIB2", "GORE2")):
    # It starts on the same tick as the weapon's hit and the death cry. Plain, it was 7 dB under the hit and over in 0.2 s, so nobody
    # heard it: now it comes just behind the crack, with a slower copy under it for weight, as loud as the hit (-8 dB).
    s, n = wav(src), int(1.1 * RATE)
    write(out, louder(mix(n, [(s, GIB_LATE, 1, 1), (s, GIB_LATE + 0.03, 0.8, 0.62)]), -8.0), None)
  rock = [wav(f"H_RK_{k}") for k in ("CL2", "CL4", "BN1", "BN2", "BN4", "MM1")]
  n = int(1.5 * RATE)
  ice = mix(n, [(rock[0], 0, 0.8, 1.5), (rock[3], 0.0, 0.8, 1.9)] + [(rng.choice(rock), 0.05 + 0.9 * rng.random() ** 1.5, rng.uniform(0.06, 0.22), rng.uniform(2.0, 3.0)) for _ in range(14)])
  bell = ring(rng, n, 90, 1900, 6500, 0.0, 0.95, 0.035, 0.09)
  write("PFICEBRK", [a + b for a, b in zip(ice, bell)], 0.45)
  n = int(1.7 * RATE)
  stone = mix(n, [(rock[0], 0, 1.0, 0.55), (rock[1], 0.02, 1.0, 0.7), (rock[5], 0.05, 0.7, 0.6)] +
              [(rng.choice(rock), 0.08 + 1.1 * rng.random() ** 1.4, rng.uniform(0.12, 0.4), rng.uniform(0.7, 1.4)) for _ in range(26)])
  write("PFSTNBRK", stone, 0.5)
  print("extracted", ", ".join(BAMS + SOUNDS))


def frames_of(name):
  """[(w, h, cx, cy, rgba rows)] of a BAM V1; the transparent colour and the shadow entry are see-through."""
  b = open(os.path.join(OUT, name + ".BAM"), "rb").read()
  nf, _, cc = struct.unpack_from("<HBB", b, 8)
  fo, po, _ = struct.unpack_from("<III", b, 12)
  pal = [struct.unpack_from("<4B", b, po + i * 4) for i in range(256)]
  out = []
  for i in range(nf):
    w, h, cx, cy, d = struct.unpack_from("<HHhhI", b, fo + i * 12)
    o, px = d & 0x7FFFFFFF, []
    if d >> 31: px = list(b[o:o + w * h])
    else:
      while len(px) < w * h:
        c = b[o]
        o += 1
        px += [c] * (b[o] + 1) if c == cc else [c]
        o += c == cc
    out.append((w, h, cx, cy, [(0, 0, 0, 0) if p <= 1 else (pal[p][2], pal[p][1], pal[p][0], 255) for p in px[:w * h]]))
  return out


def atlas():
  """The original pictures, one per cell, for the mod itself."""
  import packing
  fr = [f for n in BAMS for f in frames_of(n)]
  side = max(max(f[0], f[1]) for f in fr) + 2
  side += -side % 4
  w, h = COLUMNS * side, -(-len(fr) // COLUMNS) * side
  px, head = bytearray(w * h * 4), b""
  for i, (fw, fh, cx, cy, p) in enumerate(fr):
    x0, y0 = i % COLUMNS * side + 1, i // COLUMNS * side + 1
    for y in range(fh):
      o = ((y0 + y) * w + x0) * 4
      px[o:o + fw * 4] = b"".join(bytes(c) for c in p[y * fw:(y + 1) * fw])
    head += struct.pack("<4h", fw, fh, cx, cy)
  with open(os.path.join(OUT, "gibs.bin"), "wb") as f:
    f.write(b"PFG1" + struct.pack("<5H", w, h, side, COLUMNS, len(fr)) + head + packing.pack(bytes(px)))
  print(f"gibs.bin: {w}x{h}, cell {side}")


def hd(a):
  """SPBLOOD.HDS and SPCHUNKS.HDS (src/modules/hires/sprite_file.h) for the HD effects download, made as the HD creatures are."""
  import numpy as np
  from PIL import Image
  sys.path.insert(1, os.path.join(HERE, "hires"))
  import effects as E
  P, M, k = E.P, E.MARGIN, E.SCALE
  comfy = P.U.Comfy(a.server)
  P.U.wait_for(comfy, print)
  os.makedirs(a.out, exist_ok=True)
  shown = []
  for name in BAMS:
    raw = open(os.path.join(OUT, name + ".BAM"), "rb").read()
    bam, px = P.S.decode_bam(raw), frames_of(name)
    side = max(max(f[0], f[1]) for f in px) + 2 * M
    side += -side % 4
    rows = -(-len(px) // COLUMNS)
    # The model wants a picture of some size: a sheet of all the pieces is one.
    sheet = np.zeros((rows * side, COLUMNS * side, 3), np.uint8) + np.array(P.BG, np.uint8)
    masks = np.zeros(sheet.shape[:2], np.uint8)
    at = lambda i, w, h: (i % COLUMNS * side + (side - w) // 2, i // COLUMNS * side + (side - h) // 2)
    for i, (w, h, _, _, p) in enumerate(px):
      x, y = at(i, w, h)
      v = np.array(p, np.uint8).reshape(h, w, 4)
      on = v[..., 3] > 0
      masks[y:y + h, x:x + w] = on
      sheet[y:y + h, x:x + w][on] = v[..., :3][on]
    infer = P.infer_soft if name == "SPBLOOD" else P.infer_each  # as it is, the model writes letters on the flesh; softened, ice gets rough
    rgb, al = P.matte(np.asarray(infer(comfy, "death_" + name.lower(), [sheet])[0]), masks)
    big = np.dstack([rgb, np.round(al * 255).astype(np.uint8)]).astype(np.uint8)
    frames = []
    for i, (w, h, _, _, _) in enumerate(px):
      x, y = at(i, w, h)
      f = big[(y - M) * k:(y + h + M) * k, (x - M) * k:(x + w + M) * k].copy()
      frames.append((f, P.low_pass(f), None))
    n = P.write_hds(os.path.join(a.out, name + ".HDS"), bam, raw, frames, False, M, k)
    print(f"{name}.HDS: {len(frames)} frames, {n} bytes")
    t = big[..., 3:] / 255.0
    shown += [np.kron(sheet, np.ones((k, k, 1), np.uint8)), (big[..., :3] * t + np.array(P.BG) * (1 - t)).astype(np.uint8)]
  if a.preview:
    wide = max(v.shape[1] for v in shown)
    Image.fromarray(np.vstack([np.pad(v, ((0, 0), (0, wide - v.shape[1]), (0, 0))) for v in shown])).save(a.preview)


def load():
  import packing
  b = open(os.path.join(OUT, "gibs.bin"), "rb").read()
  w, h, cell, cols, n = struct.unpack_from("<5H", b, 4)
  return b[:4], w, h, cell, cols, n, [struct.unpack_from("<4h", b, 14 + 8 * i) for i in range(n)], packing.unpack(b[14 + 8 * n:])


def check():
  bad = [n for n in BAMS if not os.path.exists(os.path.join(OUT, n + ".BAM"))] + [n for n in SOUNDS if not os.path.exists(os.path.join(OVERRIDE, n + ".WAV"))]
  magic, w, h, cell, cols, n, fr, px = load()
  if magic != b"PFG1" or n != 60 or len(px) != w * h * 4 or cols * cell != w: bad.append("gibs.bin")
  print("missing or wrong:", bad or "nothing")
  return 1 if bad else 0


if __name__ == "__main__":
  import argparse
  p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
  p.add_argument("what", choices=("extract", "atlas", "hd", "check"))
  p.add_argument("--server", default="http://127.0.0.1:8188")
  p.add_argument("--out", default="C:/GOG Games/Planescape Torment - Enhanced Edition/pst_forever/assets/hires/effects")
  p.add_argument("--preview")
  a = p.parse_args()
  sys.exit({"extract": extract, "atlas": atlas, "hd": lambda: hd(a), "check": check}[a.what]())
