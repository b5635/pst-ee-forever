# SPDX-License-Identifier: GPL-2.0-or-later
"""Art of the read-aloud panel (src/modules/voice/narration_lua.cpp), in the Planescape: Torment UI style: a dark,
grainy umber plate in a worn rust-bronze frame with rivets (as the game's dialogue plate), bronze buttons with ivory
glyphs, drawn 4x and box-filtered:

  PFNQPNL.BAM  the plate, 470x140: picture window at 14,14 (74x112), title rule under the title row
  PFNQBOOK.BAM the journal's picture (74x112): a worn leather journal with bronze corners and a ring sigil
  PFNQPAU.BAM  Pause    (28x28; frame 0 normal, 1 pressed)
  PFNQPLY.BAM  Go on
  PFNQNXT.BAM  Next lines
  PFNQSKP.BAM  Skip to the next entry
  PFNQCLS.BAM  Close
  PFBIOFR.BAM  the Biography window's picture plate, 196x290 (src/modules/menu/bio_picture.h): the same frame
               and rivets, picture window at 14,14 (168x262, the bestiary art's shape)

  python -I tools/make_narration_bams.py [--only NAME,..] [--preview OUT.png]
"""
import argparse
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from make_dice_bams import OUT, write_bam  # noqa: E402
from make_hud_bams import (BRONZE, BRONZE_HI, BRONZE_LO, IVORY, RIM, UMBER, Canvas, bezel, grain, grid, lerp,  # noqa: E402
                           soft)

W, H = 470, 140          # plate (narration_lua.cpp PSTF_NQ)
PIC = (14, 14, 74, 112)  # picture window x, y, w, h
RULE_Y = 57              # title rule
RUST = np.array((112, 48, 26), np.float64)


def rbox(x, y, x0, y0, x1, y1, r):
  """Signed distance to a rounded rect (negative inside)."""
  cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
  qx = np.abs(x - cx) - ((x1 - x0) / 2 - r)
  qy = np.abs(y - cy) - ((y1 - y0) / 2 - r)
  return np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - r


def seg(x, y, ax, ay, bx, by):
  """Distance to a segment."""
  px, py, dx, dy = x - ax, y - ay, bx - ax, by - ay
  t = np.clip((px * dx + py * dy) / max(dx * dx + dy * dy, 1e-6), 0, 1)
  return np.hypot(px - t * dx, py - t * dy)


def tri(x, y, pts):
  """Signed distance-ish to a convex polygon given clockwise (screen) points: max of edge half-planes."""
  d = None
  n = len(pts)
  for i in range(n):
    (ax, ay), (bx, by) = pts[i], pts[(i + 1) % n]
    ex, ey = bx - ax, by - ay
    ln = max(np.hypot(ex, ey), 1e-6)
    e = ((x - ax) * ey - (y - ay) * ex) / ln
    d = e if d is None else np.maximum(d, e)
  return d


def metal(n, lit):
  col = lerp(BRONZE_LO, BRONZE, np.clip(lit * 1.3, 0, 1)) + np.clip(lit - 0.72, 0, 1)[..., None] * (BRONZE_HI - BRONZE)
  return lerp(col, RUST, np.clip((n - 0.58) * 3, 0, 1) * 0.55)


def plate(W=W, H=H, PIC=PIC, rule=True, seed=301):
  cv = Canvas(W, H)
  x, y = grid(cv)
  n = grain(cv.h, cv.w, seed)
  fine = grain(cv.h, cv.w, seed + 1, ((2, 0.5), (5, 0.3), (11, 0.2)))
  outer = rbox(x, y, 1, 1, W - 1, H - 1, 10)
  inner = rbox(x, y, 6, 6, W - 6, H - 6, 6)
  cv.over(soft(outer - 0.8, 0.8), RIM)
  # frame band: bevel lit from the top left
  lit = 0.55 + 0.35 * np.clip(((H - y) / H - x / W) * 0.6, -1, 1) + 0.3 * (n - 0.5)
  edge = np.clip(-outer / 5, 0, 1)
  lit = lit + 0.25 * np.sin(edge * np.pi)
  cv.over(soft(outer), metal(fine, lit))
  cv.over(soft(np.abs(inner) - 0.6, 0.7), RIM, 0.9)  # groove
  # plate: dark umber stone with grain and a soft vignette
  vig = np.clip(1 - (((x - W / 2) / (W / 2)) ** 2 + ((y - H / 2) / (H / 2)) ** 2) * 0.35, 0, 1)
  stone = UMBER * (0.9 + 0.9 * vig)[..., None] * (0.8 + 0.45 * n)[..., None] + (fine - 0.5)[..., None] * 10
  stone = lerp(stone, RUST * 0.45, np.clip((n - 0.7) * 2, 0, 1) * 0.5)
  cv.over(soft(inner + 0.6), stone, 0.94)
  # inner shadow along the top
  cv.over(soft(inner + 0.6) * np.clip(1 - (y - 6) / 9, 0, 1), RIM, 0.45)
  # rivets in the corners of the band
  for rx, ry in ((7.5, 7.5), (W - 7.5, 7.5), (7.5, H - 7.5), (W - 7.5, H - 7.5)):
    d = np.hypot(x - rx, y - ry)
    cv.over(soft(d - 3.4, 0.7), RIM)
    cv.over(soft(d - 2.6, 0.7), metal(fine, 0.5 + 0.5 * np.clip((ry - y + rx - x) / 4, -1, 1)))
    cv.over(soft(np.hypot(x - rx + 0.9, y - ry + 0.9) - 0.8, 0.6), BRONZE_HI, 0.9)
  # picture window: recessed, bronze lip, very dark inside
  px, py, pw, ph = PIC
  win = rbox(x, y, px, py, px + pw, py + ph, 3)
  cv.over(soft(win - 2.4, 0.7), RIM)
  lip = soft(win - 1.6, 0.6) * (1 - soft(win + 0.4, 0.6))
  cv.over(lip, metal(fine, 0.5 + 0.4 * np.clip((py + ph / 2 - y) / ph * 2, -1, 1)))
  cv.over(soft(win + 0.4, 0.6), np.array((8, 6, 4), np.float64))
  if not rule:
    return cv.rgba()
  # title rule: a thin bronze line with diamond ends
  x0, x1 = 102, W - 14
  line = soft(seg(x, y, x0 + 4, RULE_Y, x1 - 4, RULE_Y) - 0.55, 0.5)
  cv.over(soft(seg(x, y, x0 + 4, RULE_Y + 1, x1 - 4, RULE_Y + 1) - 0.6, 0.6), RIM, 0.8)
  cv.over(line, metal(fine, 0.75 - 0.5 * np.abs((x - (x0 + x1) / 2) / ((x1 - x0) / 2))))
  for ex in (x0 + 2.5, x1 - 2.5):
    dia = (np.abs(x - ex) + np.abs(y - RULE_Y)) - 2.6
    cv.over(soft(dia - 0.9, 0.6), RIM)
    cv.over(soft(dia, 0.6), BRONZE_HI)
  return cv.rgba()


def book():
  pw, ph = PIC[2], PIC[3]
  cv = Canvas(pw, ph)
  x, y = grid(cv)
  n = grain(cv.h, cv.w, 401)
  fine = grain(cv.h, cv.w, 402, ((2, 0.5), (4, 0.3), (9, 0.2)))
  bx0, by0, bx1, by1 = 13, 22, pw - 11, ph - 20
  cover = rbox(x, y, bx0, by0, bx1, by1, 3)
  # pages showing on the right, a dark spine on the left
  pages = rbox(x, y, bx0 + 4, by0 + 3, bx1 + 3, by1 - 3, 2)
  cv.over(soft(pages - 0.9, 0.7), RIM)
  cv.over(soft(pages), lerp(np.array((150, 128, 92)), IVORY * 0.85, np.clip(np.sin(y * 2.2) * 0.3 + 0.5, 0, 1)))
  cv.over(soft(cover - 0.9, 0.7), RIM)
  leather = lerp(np.array((38, 20, 12)), np.array((96, 54, 30)), np.clip(0.45 + 0.5 * (n - 0.5) + 0.3 * (fine - 0.5)
                                                                             + 0.2 * (by1 - y) / (by1 - by0), 0, 1))
  cv.over(soft(cover), leather)
  cv.over(soft(cover) * soft(np.abs(x - (bx0 + 4)) - 1.6, 0.6), RIM, 0.6)  # spine crease
  # bronze corners
  for cx, cy, sx, sy in ((bx1, by0, -1, 1), (bx1, by1, -1, -1), (bx0, by0, 1, 1), (bx0, by1, 1, -1)):
    c = tri(x, y, [(cx, cy), (cx + sx * 9, cy), (cx, cy + sy * 9)] if sx * sy < 0 else
            [(cx, cy), (cx, cy + sy * 9), (cx + sx * 9, cy)])
    cv.over(soft(c - 0.8, 0.6) * soft(cover - 0.5), RIM)
    cv.over(soft(c, 0.6) * soft(cover), metal(fine, 0.6 + 0.3 * (n - 0.5)))
  # ring sigil, embossed: a ring with four short spokes
  mx, my = (bx0 + bx1) / 2 + 2, (by0 + by1) / 2
  r = np.hypot(x - mx, y - my)
  sig = soft(np.abs(r - 9) - 1.2, 0.6)
  for a in range(4):
    ang = a * np.pi / 2 + np.pi / 4
    sig = np.maximum(sig, soft(seg(x, y, mx + 6 * np.cos(ang), my + 6 * np.sin(ang), mx + 14 * np.cos(ang),
                                   my + 14 * np.sin(ang)) - 0.9, 0.6))
  cv.over(soft(np.abs(r - 9) - 2.2, 0.8) * 0.6, RIM, 0.5)
  cv.over(sig, metal(fine, 0.7 + 0.3 * np.clip((my - y) / 10, -1, 1)))
  # clasp
  cl = rbox(x, y, bx1 - 4, my - 3, bx1 + 4, my + 3, 1.5)
  cv.over(soft(cl - 0.8, 0.6), RIM)
  cv.over(soft(cl), metal(fine, 0.75))
  return cv.rgba()


def glyph(kind, x, y, c):
  """Signed distance of a button glyph around centre c (px)."""
  if kind == "pause":
    return np.minimum(rbox(x, y, c - 4.5, c - 5, c - 1.5, c + 5, 0.6), rbox(x, y, c + 1.5, c - 5, c + 4.5, c + 5, 0.6))
  if kind == "play":
    return tri(x, y, [(c - 3.2, c - 5.5), (c + 5, c), (c - 3.2, c + 5.5)]) - 0.3
  if kind == "next":  # two down chevrons: more lines below
    d = None
    for oy in (-2.8, 1.8):
      e = np.minimum(seg(x, y, c - 4.5, c + oy - 2, c, c + oy + 2), seg(x, y, c, c + oy + 2, c + 4.5, c + oy - 2)) - 1.05
      d = e if d is None else np.minimum(d, e)
    return d
  if kind == "skip":
    return np.minimum(tri(x, y, [(c - 5, c - 5), (c + 2.2, c), (c - 5, c + 5)]) - 0.3,
                      rbox(x, y, c + 2.8, c - 5, c + 5.2, c + 5, 0.5))
  if kind == "close":
    return np.minimum(seg(x, y, c - 4.2, c - 4.2, c + 4.2, c + 4.2), seg(x, y, c - 4.2, c + 4.2, c + 4.2, c - 4.2)) - 1.15
  raise ValueError(kind)


def button(kind, pressed, size=28, seed=501):
  cv = Canvas(size, size)
  c = size / 2
  bezel(cv, c, c, size * 0.47, size * 0.35, seed)
  x, y = grid(cv)
  r = np.hypot(x - c, y - c)
  n = grain(cv.h, cv.w, seed + 3, ((3, 0.5), (7, 0.35), (16, 0.15)))
  disc = lerp(np.array((18, 12, 8)), np.array((62, 40, 24)), np.clip(0.6 - (y - c) / size + 0.3 * (n - 0.5), 0, 1))
  if pressed:
    disc = disc * 0.6
  cv.over(soft(r - size * 0.35 + 0.3), disc)
  cv.over(soft(r - size * 0.35 + 0.3) * np.clip((c - y) / (size * 0.35), 0, 1) * 0.6, RIM, 0.5)
  off = 0.8 if pressed else 0
  g = glyph(kind, x, y - off, c)
  cv.over(soft(g - 0.9, 0.8), RIM, 0.9)
  ivory = lerp(np.array((170, 150, 112)), IVORY, np.clip(0.75 - (y - c) / size + 0.2 * (n - 0.5), 0, 1))
  cv.over(soft(g, 0.6), ivory * (0.85 if pressed else 1.0))
  return cv.rgba()


BIO_W, BIO_H = 196, 290        # bio_picture.h kBioPlate*
BIO_PIC = (14, 14, 168, 262)    # bio_picture.h kBioPic*


def bio_plate():
  return plate(BIO_W, BIO_H, BIO_PIC, rule=False, seed=311)


BUTTONS = {"PFNQPAU": "pause", "PFNQPLY": "play", "PFNQNXT": "next", "PFNQSKP": "skip", "PFNQCLS": "close"}


def make_all(only):
  made = {}
  def want(nm): return not only or nm in only
  if want("PFNQPNL"): made["PFNQPNL"] = [plate()]
  if want("PFNQBOOK"): made["PFNQBOOK"] = [book()]
  if want("PFBIOFR"): made["PFBIOFR"] = [bio_plate()]
  for nm, k in BUTTONS.items():
    if want(nm): made[nm] = [button(k, False), button(k, True)]
  return made


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("--only", help="comma list of BAM names")
  ap.add_argument("--preview", help="PNG (2x): the panel put together as the game shows it, then every frame")
  a = ap.parse_args()
  only = set(a.only.upper().split(",")) if a.only else None
  made = make_all(only)
  for name, fr in made.items():
    write_bam(OUT / f"{name}.BAM", fr)
    print(f"{name}.BAM: {len(fr)} frame(s) {fr[0].shape[1]}x{fr[0].shape[0]}")
  if a.preview:
    full = make_all(None) if only else made
    floor = Image.new("RGBA", (W + 40, H + 40), (70, 66, 60, 255))
    panel = Image.fromarray(full["PFNQPNL"][0], "RGBA")
    panel.alpha_composite(Image.fromarray(full["PFNQBOOK"][0], "RGBA"), PIC[:2])
    for i, nm in enumerate(("PFNQPAU", "PFNQNXT", "PFNQSKP", "PFNQCLS")):
      panel.alpha_composite(Image.fromarray(full[nm][0], "RGBA"), (330 + 32 * i, 16))
    floor.alpha_composite(panel, (20, 20))
    row = Image.new("RGBA", (40 + 34 * 10, 40), (70, 66, 60, 255))
    for i, nm in enumerate(BUTTONS):
      for k in range(2):
        row.alpha_composite(Image.fromarray(full[nm][k], "RGBA"), (20 + (2 * i + k) * 34, 6))
    bio = Image.new("RGBA", (BIO_W + 40, BIO_H + 40), (70, 66, 60, 255))
    bio.alpha_composite(Image.fromarray(full["PFBIOFR"][0], "RGBA"), (20, 20))
    sheet = Image.new("RGBA", (max(floor.width, bio.width), floor.height + row.height + bio.height), (0, 0, 0, 255))
    sheet.paste(floor, (0, 0))
    sheet.paste(row, (0, floor.height))
    sheet.paste(bio, (0, floor.height + row.height))
    sheet.resize((sheet.width * 2, sheet.height * 2), Image.NEAREST).convert("RGB").save(a.preview)
    print("preview:", a.preview)


if __name__ == "__main__":
  main()
