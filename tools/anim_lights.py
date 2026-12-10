# SPDX-License-Identifier: GPL-2.0-or-later
"""Area animations as light sources: what every ARE animation is, and which of them light the scene.

  python -I tools/anim_lights.py list [--only REGEX]          every BAM placed in an area: count, areas, ARE flags, colour
  python -I tools/anim_lights.py sheet OUT.png [--only REGEX]   each BAM's first frame where it stands (x1 map), for a look
  python -I tools/anim_lights.py offsets [--only REGEX]       mean spot of each BAM's bright pixels from its anchor (dx dy)
  python -I tools/anim_lights.py check                          data/animlights.tsv against the game: unknown or missing BAMs

ARE animation flags (IESDP, PSTEE): bit 0 enabled, bit 1 blended, bit 2 NOT self-illuminated, bit 8 alt. blending.
Self-illuminated + blended is the engine's own hint for "this glows"; the table (data/animlights.tsv) is decided by
looking at each one: gears and machines are self-lit art too, but cast no light.
"""
import argparse, os, re, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "sprite_depth"))
import numpy as np  # noqa: E402
import ieres  # noqa: E402
import sprite_depth as S  # noqa: E402

ROOT = os.path.dirname(HERE)
TABLE = os.path.join(ROOT, "data", "animlights.tsv")
MAPS = r"D:\hires\work"  # <WED>\<WED>-x1.png (tools/hires pipeline), only for the sheet


def placed():
  """{BAM: [(ARE, WED, x, y, cycle, flags, height), ...]}."""
  out = {}
  for n, e in sorted(ieres.load_key()):
    if e != "ARE":
      continue
    d = ieres.read(n, e)
    wed = d[8:16].split(b"\0")[0].decode("latin1").upper()
    c, o = struct.unpack_from("<II", d, 0xAC)
    for i in range(c):
      q = o + i * 76
      b = d[q + 0x28:q + 0x30].split(b"\0")[0].decode("latin1").upper()
      x, y = struct.unpack_from("<hh", d, q + 0x20)
      cyc, = struct.unpack_from("<H", d, q + 0x30)
      fl, = struct.unpack_from("<I", d, q + 0x34)
      h, = struct.unpack_from("<h", d, q + 0x38)
      if b:
        out.setdefault(b, []).append((n.upper(), wed, x, y, cyc, fl, h))
  return out


def bam(name):
  return S.decode_bam(S.read_res(name, "BAM"))


def frame0(b, cyc):
  c = min(cyc, len(b.cycles) - 1)
  fr = [j for j in b.cycle_frames(c) if 0 <= j < len(b.frames)] if c >= 0 else []
  return b.frames[fr[0]] if fr else (b.frames[0] if b.frames else None)


def colour(b):
  """Mean RGB of the bright pixels of all frames (max channel > 150), their share of the drawn ones."""
  tot, n, drawn = np.zeros(3), 0, 0
  for f in b.frames:
    px = b.palette[f.idx[f.idx > 1]].astype(float)
    drawn += len(px)
    br = px[px.max(1) > 150]
    tot += br.sum(0)
    n += len(br)
  return (tot / max(n, 1)).astype(int), n / max(drawn, 1)


def offsets(b):
  """Mean (x, y) of the bright pixels (max channel > 150) from the anchor, over all frames; None with none."""
  sx = sy = n = 0
  for f in b.frames:
    br = (f.idx > 1) & (b.palette[f.idx].max(2) > 150)
    ys, xs = np.nonzero(br)
    sx += float((xs - f.cx).sum())
    sy += float((ys - f.cy).sum())
    n += len(xs)
  return (sx / n, sy / n) if n else None


def cmd_offsets(a):
  for name in sorted(placed()):
    if a.only and not re.search(a.only, name, re.I):
      continue
    o = offsets(bam(name))
    print(f"{name:9} " + (f"dx {o[0]:6.1f} dy {o[1]:6.1f}" if o else "no bright pixels"))


def cmd_list(a):
  for name, l in sorted(placed().items()):
    if a.only and not re.search(a.only, name, re.I):
      continue
    try:
      b = bam(name)
    except Exception as e:  # noqa: BLE001
      print(f"{name:9} {len(l):3}  unreadable: {e}")
      continue
    fl = [p[5] for p in l]
    self_lit = sum(1 for f in fl if not f & 4)
    blend = sum(1 for f in fl if f & 0x102)
    rgb, share = colour(b)
    f0 = frame0(b, l[0][4])
    size = f"{f0.w}x{f0.h}" if f0 else "-"
    areas = ",".join(dict.fromkeys(p[0] for p in l))
    print(f"{name:9} {len(l):3}  self {self_lit:3} blend {blend:3}  frames {len(b.frames):3} {size:9} bright {share:4.0%} "
          f"rgb {rgb[0]:3},{rgb[1]:3},{rgb[2]:3}  {areas[:70]}")


def cmd_sheet(a):
  from PIL import Image, ImageDraw
  Image.MAX_IMAGE_PIXELS = None
  T = 200
  items = [(n, l) for n, l in sorted(placed().items()) if not a.only or re.search(a.only, n, re.I)]
  cols = 8
  sheet = Image.new("RGB", (cols * T, -(-len(items) // cols) * (T + 14)), (20, 20, 20))
  dr = ImageDraw.Draw(sheet)
  maps = {}
  for k, (name, l) in enumerate(items):
    are, wed, x, y, cyc, fl, h = l[0]
    try:
      b = bam(name)
      f = frame0(b, cyc)
    except Exception:  # noqa: BLE001
      f = None
    w, hh = (f.w, f.h) if f is not None else (40, 40)
    l0, t0 = (x - f.cx, y - f.cy) if f is not None else (x - 20, y - 20)
    side = max(w, hh) + 60  # the frame and some map round it
    cx0, cy0 = l0 + w // 2 - side // 2, t0 + hh // 2 - side // 2
    big = Image.new("RGB", (side, side), (40, 0, 40))
    p = os.path.join(MAPS, wed, f"{wed}-x1.png")
    if os.path.exists(p):
      if wed not in maps:
        maps = {wed: Image.open(p).convert("RGB")}
      big.paste(maps[wed].crop((cx0, cy0, cx0 + side, cy0 + side)), (0, 0))
    if f is not None:
      img = Image.fromarray(b.palette[f.idx].astype(np.uint8))
      mask = Image.fromarray(((f.idx > 0) * 255).astype(np.uint8))
      big.paste(img, (l0 - cx0, t0 - cy0), mask)
    ImageDraw.Draw(big).ellipse((x - cx0 - 2, y - cy0 - 2, x - cx0 + 2, y - cy0 + 2), outline=(0, 255, 255))
    tile = big.resize((T, T), Image.BILINEAR)
    cx, cy = (k % cols) * T, (k // cols) * (T + 14)
    sheet.paste(tile, (cx, cy))
    dr.text((cx + 2, cy + T), f"{name} x{len(l)} {'S' if not fl & 4 else 'n'}{'B' if fl & 0x102 else ''}", fill=(230, 230, 230))
  sheet.save(a.args[0])
  print(f"{len(items)} animations -> {a.args[0]}")


def read_table():
  rows = {}
  for line in open(TABLE, encoding="utf-8"):
    line = line.split("#", 1)[0].split()
    if line:
      if line[1] not in ("light", "none") or (line[1] == "light" and len(line) != 11):
        raise SystemExit(f"bad row: {' '.join(line)}")
      rows[line[0].upper()] = line
  return rows


def cmd_check(a):
  rows, bad = read_table(), 0
  names = placed()
  for n in sorted(names):
    if n not in rows:
      print(f"not in the table: {n} ({len(names[n])} placed)")
      bad += 1
  for p in rows:
    if p not in names:
      print(f"table row matches no placed animation: {p}")
      bad += 1
  print(f"{len(names)} animations, {len(rows)} rows, {bad} problems")
  return 1 if bad else 0


ap = argparse.ArgumentParser()
ap.add_argument("cmd", choices=["list", "sheet", "offsets", "check"])
ap.add_argument("args", nargs="*")
ap.add_argument("--only", default="")
a = ap.parse_args()
sys.exit({"list": cmd_list, "sheet": cmd_sheet, "offsets": cmd_offsets, "check": cmd_check}[a.cmd](a) or 0)
