# SPDX-License-Identifier: GPL-2.0-or-later
"""How big the people are: the character maker's heroes against the game's own humans, measured in their standing pictures.

  python -I tools/sprite_sizes.py list                 a line per body: height, torso width, area (px; height also in % of the game's middle one)
  python -I tools/sprite_sizes.py sheet OUT.png [DIR]  everybody in a row on one floor line, from cycle DIR of the stand (default 0)
  python -I tools/sprite_sizes.py heads OUT.png        heads from the front and the side, a line every 5 px: count crown to chin by eye
  python -I tools/sprite_sizes.py shade                shading: darkest and brightest twentieth, contrast (spread / mean), grain (step between neighbours / mean)
       [--heroes FOLDER]                               other hero BAMs than data/chargen/heroes (a new build)

Height = the middle one over all pictures of the stand, from the top of the head to the lowest foot, floor shadow (palette entry 1) left out.
"""
from __future__ import annotations

import os
import sys

import numpy as np
from PIL import Image, ImageDraw

TOOLS = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.join(TOOLS, "sprite_depth"))
import sprite_depth as sd  # noqa: E402

HEROES = os.path.join(os.path.dirname(TOOLS), "data", "chargen", "heroes")
MEN = [("Nameless One", "NOF"), ("Dak'kon", "DKK"), ("Hive dweller m", "HLM"), ("Townie m", "HUM"), ("Thug", "CTH"), ("Dustman m", "DTM"),
       ("Curst m", "CTM"), ("Godsman", "GOD"), ("Merchant", "MHT"), ("Harmonium", "HAR"), ("Vhailor", "VHA")]
WOMEN = [("Annah", "ANN"), ("Grace", "FFG"), ("Hive dweller f", "HLF"), ("Townie f", "HUF"), ("Prostitute", "PRO"), ("Dustman f", "DTF"),
         ("Curst f", "CTF")]
OUR_MEN = [("* Barbarian", "BLF"), ("* Druid", "DLF"), ("* Necromancer", "NLF"), ("* Paladin", "PLF"), ("* Warlock", "WLF")]
OUR_WOMEN = [("* Amazon", "ALF"), ("* Assassin", "SLF"), ("* Sorceress", "CLF")]


def stand(code: str, folder: str):
  path = os.path.join(folder, f"DSTD{code}B.BAM")
  if os.path.exists(path):
    return sd.decode_bam(open(path, "rb").read())
  names = sd.all_bam_names()
  for n in (f"DSTD{code}B", f"CSTD{code}B", f"DSTC{code}B", f"CSTC{code}B"):
    if n in names:
      return sd.load_bam(n)[0]
  return None


def mask(f):
  return f.idx > 1  # 0 = nothing, 1 = shadow


def measure(bam) -> dict[str, float]:
  rows = []
  for f in bam.frames:
    m = mask(f)
    if m.sum() < 50:
      continue
    ys = np.where(m.sum(1) >= 2)[0]
    top, bottom = ys[0], ys[-1] + 1
    h = bottom - top
    w = m.sum(1)
    body = w[top + round(h * .2):top + round(h * .5)].mean()
    rows.append((h, body, m.sum(), bottom - f.cy))
  a = np.median(np.array(rows, float), 0)
  return dict(zip(("height", "torso", "area", "below"), a))


def everybody(folder):
  for title, people in (("men", MEN + OUR_MEN), ("women", WOMEN + OUR_WOMEN)):
    yield title, [(n, c, b) for n, c in people if (b := stand(c, folder)) is not None]


def cmd_list(folder):
  for title, people in everybody(folder):
    got = [(n, c, measure(b), len(b.cycles)) for n, c, b in people]
    own = [m for n, _, m, _ in got if n[0] != "*"]
    mid = {k: float(np.median([m[k] for m in own])) for k in own[0]}
    print(f"\n{title:16}{'code':5}{'height':>8}{'torso':>7}{'area':>7}{'feet under anchor':>19}{'height %':>10}  dirs")
    for n, c, m, d in got:
      print(f"{n:16}{c:5}{m['height']:8.0f}{m['torso']:7.1f}{m['area']:7.0f}{m['below']:19.0f}{100 * m['height'] / mid['height']:10.0f}  {d}")
    print(f"{'  middle, game':21}{mid['height']:8.0f}{mid['torso']:7.1f}{mid['area']:7.0f}")


def cmd_sheet(out, direction, folder, zoom=3):
  rows = []
  for _, people in everybody(folder):
    cell, high, foot = 62, 118, 100
    img = Image.new("RGB", (cell * len(people), high), (96, 84, 70))
    for i, (_, _, b) in enumerate(people):
      f = b.frames[b.cycle_frames(direction % len(b.cycles))[0]]
      m = mask(f)
      bottom = np.where(m.sum(1) >= 2)[0][-1] + 1
      rgb = Image.fromarray(b.palette[f.idx])
      img.paste(rgb, (i * cell + cell // 2 - f.cx, foot - int(bottom)), Image.fromarray((m * 255).astype("uint8")))
    img = img.resize((img.width * zoom, img.height * zoom), Image.NEAREST)
    d = ImageDraw.Draw(img)
    h = measure(people[0][2])["height"]
    for y in (foot, foot - h):  # the floor, and the first one's height
      d.line((0, y * zoom, img.width, y * zoom), fill=(200, 60, 50))
    for i, (n, _, b) in enumerate(people):
      d.text((i * cell * zoom + 6, (foot + 4) * zoom), f"{n}\n{measure(b)['height']:.0f} px", fill=(255, 255, 255))
    rows.append(img)
  sheet = Image.new("RGB", (max(r.width for r in rows), sum(r.height for r in rows)))
  y = 0
  for r in rows:
    sheet.paste(r, (0, y))
    y += r.height
  sheet.save(out)


# the game's people whose own colours are in the BAM; the townies are in guide colours, which say nothing about light and dark
TRUE_COLOUR = [("Nameless One", "NOF"), ("Dak'kon", "DKK"), ("Annah", "ANN"), ("Grace", "FFG"), ("Harmonium", "HAR"), ("Vhailor", "VHA")]


def shade(bam) -> dict[str, float]:
  light = bam.palette @ np.array([.299, .587, .114])
  all_, grain = [], []
  for f in bam.frames:
    m = mask(f)
    if m.sum() < 50:
      continue
    v = light[f.idx]
    all_.append(v[m])
    grain.append(np.abs(np.diff(v, axis=1))[m[:, 1:] & m[:, :-1]].mean() / v[m].mean())
  v = np.concatenate(all_)
  return {"mean": v.mean(), "dark": np.percentile(v, 5), "bright": np.percentile(v, 95), "contrast": v.std() / v.mean(), "grain": np.mean(grain)}


def cmd_shade(folder):
  print(f"{'':16}{'mean':>6}{'dark':>6}{'bright':>8}{'contrast':>10}{'grain':>7}")
  for name, code in TRUE_COLOUR + OUR_MEN + OUR_WOMEN:
    s = shade(stand(code, folder))
    print(f"{name:16}{s['mean']:6.0f}{s['dark']:6.0f}{s['bright']:8.0f}{s['contrast']:10.2f}{s['grain']:7.2f}")


def cmd_heads(out, folder, zoom=11, n=26):
  sheets = []
  for _, people in everybody(folder):
    img = Image.new("RGB", ((n + 4) * zoom * len(people), (n * zoom + 16) * 2), (120, 60, 120))
    d = ImageDraw.Draw(img)
    for i, (name, code, b) in enumerate(people):
      for j, direction in enumerate((0, 2)):
        f = b.frames[b.cycle_frames(direction)[0]]
        m = mask(f)
        top = int(np.where(m.sum(1) >= 2)[0][0]) + (14 if code == "DKK" and j == 0 else 0)  # Dak'kon's blade is over his head
        left = int(np.median(np.where(m[top:top + 10])[1])) - n // 2
        pic = Image.fromarray(np.dstack([b.palette[f.idx], (m * 255).astype("uint8")]))
        pic = pic.crop((left, top, left + n, top + n)).resize((n * zoom, n * zoom), Image.NEAREST)
        x, y = i * (n + 4) * zoom + 3 * zoom, j * (n * zoom + 16) + 14
        img.paste(pic, (x, y), pic)
        for k in range(n + 1):
          d.line((x - (16 if k % 5 == 0 else 6), y + k * zoom, x + (n * zoom if k % 5 == 0 else 0), y + k * zoom), fill=(255, 255, 255))
        d.text((x + 30, y - 14), name, fill=(255, 255, 0))
    sheets.append(img)
  both = Image.new("RGB", (max(s.width for s in sheets), sum(s.height for s in sheets)))
  both.paste(sheets[0], (0, 0))
  both.paste(sheets[1], (0, sheets[0].height))
  both.save(out)


def main(a):
  folder = HEROES
  if "--heroes" in a:
    i = a.index("--heroes")
    folder = a[i + 1]
    del a[i:i + 2]
  if a and a[0] == "sheet" and len(a) > 1:
    cmd_sheet(a[1], int(a[2]) if len(a) > 2 else 0, folder)
  elif a and a[0] == "heads" and len(a) > 1:
    cmd_heads(a[1], folder)
  elif a and a[0] == "shade":
    cmd_shade(folder)
  elif a and a[0] == "list":
    cmd_list(folder)
  else:
    print(__doc__)


if __name__ == "__main__":
  main(sys.argv[1:])
