# SPDX-License-Identifier: GPL-2.0-or-later
"""Turn-strip and hover-card art for the turn-based HUD, in the Planescape: Torment UI style (worn bronze and iron,
dark umber, verdigris and blood-red accents, a thin dark rim), drawn 4x and box-filtered:

  PFACTOK.BAM  action available: a verdigris-green enamel gem in a bronze bezel (as the bar's round metal knobs)
  PFACTNO.BAM  no action left: the same bezel with a blood-garnet gem
  PFACTHG.BAM  action in progress: a bronze hourglass whose ivory sand runs down, then it turns over (24 frames,
               ~85 ms each: Lua picks the frame from Infinity_GetClockTicks)
  PFHPBAR.BAM  hover-card health bar (BG3's long enemy bar): frame 0 = the recessed track in an iron-and-bronze frame
               with spear-point ends, frame 1 = the glass over the fill (sheen, inner shadow, quarter ticks)
  PFHPFIL.BAM  its fill: 51 frames, frame i = i*2 % (no stretching of the texture: Lua picks the frame)
  PFMVBAR.BAM  movement bar track (frame 0) and glass (frame 1)
  PFMVFIL.BAM  its amber fill, 51 frames as above
  PFMODE.BAM   combat mode button plaque (150x22; frames 0 normal, 1 pressed, 2 = 1, 3 disabled); the words are an engine label
  PFSTRIP.BAM  turn order panel ends: bronze scrollwork from the panel's top corner (frame 0 left end, 1 right end)
  PFCARDTR.BAM the small ivory pointer under the active turn order card (12x7)
  PFCARDRD.BAM a dead creature's card: frame 0 the crimson face, frame 1 its rim (70x109, scaled to the card)
  PFVOICE.BAM  journal speaker: a bronze horn (frame 0), then 1, 2, 3 amber sound waves while its entry is read

  python -I tools/make_hud_bams.py [--only NAME,..] [--preview OUT.png]
"""
import argparse
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from make_dice_bams import OUT, write_bam  # noqa: E402

SS = 4
RIM = np.array((18, 12, 8), np.float64)
BRONZE = np.array((150, 110, 58), np.float64)
BRONZE_HI = np.array((226, 190, 124), np.float64)
BRONZE_LO = np.array((64, 44, 24), np.float64)
IRON = np.array((58, 54, 50), np.float64)
IVORY = np.array((236, 226, 202), np.float64)
UMBER = np.array((22, 15, 10), np.float64)


def value_noise(h, w, cell, seed):
  """Smooth value noise in 0..1 (bicubic-interpolated random lattice)."""
  rng = np.random.default_rng(seed)
  gh, gw = h // cell + 3, w // cell + 3
  g = rng.random((gh, gw))
  y = np.arange(h) / cell
  x = np.arange(w) / cell
  y0, x0 = y.astype(int), x.astype(int)
  fy, fx = y - y0, x - x0
  fy, fx = fy * fy * (3 - 2 * fy), fx * fx * (3 - 2 * fx)
  a = g[y0][:, x0]
  b = g[y0][:, x0 + 1]
  c = g[y0 + 1][:, x0]
  d = g[y0 + 1][:, x0 + 1]
  top = a + (b - a) * fx[None, :]
  bot = c + (d - c) * fx[None, :]
  return top + (bot - top) * fy[:, None]


def grain(h, w, seed, octaves=((6, 0.5), (14, 0.3), (40, 0.2))):
  n = np.zeros((h, w))
  for k, (cell, wgt) in enumerate(octaves):
    n += wgt * value_noise(h, w, cell, seed + k * 101)
  return n


class Canvas:
  """Premultiplied RGBA float canvas at 4x."""

  def __init__(self, w, h):
    self.w, self.h = w * SS, h * SS
    self.c = np.zeros((self.h, self.w, 3))
    self.a = np.zeros((self.h, self.w))

  def over(self, mask, col, alpha=1.0):
    m = np.clip(mask * alpha, 0, 1)
    col = np.broadcast_to(np.asarray(col, np.float64), self.c.shape) if np.ndim(col) == 1 else col
    self.c = self.c * (1 - m[..., None]) + col * m[..., None]
    self.a = self.a * (1 - m) + m

  def rgba(self):
    h, w = self.h // SS, self.w // SS
    c = self.c.reshape(h, SS, w, SS, 3).mean((1, 3))
    a = self.a.reshape(h, SS, w, SS).mean((1, 3))
    # c is "colour over transparent black" weighted by coverage: un-premultiply
    out = np.zeros((h, w, 4))
    nz = a > 1e-4
    out[..., :3][nz] = c[nz] / a[nz][:, None]
    out[..., 3] = a * 255
    return np.clip(out, 0, 255).astype(np.uint8)


def grid(cv):
  y, x = np.mgrid[0:cv.h, 0:cv.w].astype(np.float64)
  return (x + 0.5) / SS, (y + 0.5) / SS  # in 1x px


def soft(d, w=0.6):
  """Coverage of a signed distance (negative inside), anti-aliased over w px."""
  return np.clip(0.5 - d / w, 0, 1)


def lerp(a, b, t):
  t = np.clip(t, 0, 1)
  return a + (b - a) * t[..., None] if np.ndim(t) else a + (b - a) * t


# --- action gems ---------------------------------------------------------------------------------------------------
GEMS = {
    "ok": (np.array((10, 52, 30)), np.array((58, 150, 92)), np.array((150, 226, 170)), np.array((70, 140, 120))),
    "no": (np.array((44, 4, 4)), np.array((150, 22, 18)), np.array((236, 110, 86)), np.array((120, 30, 24))),
}


def bezel(cv, cx, cy, r_out, r_in, seed):
  x, y = grid(cv)
  dx, dy = x - cx, y - cy
  r = np.hypot(dx, dy)
  ring = soft(r - r_out) * (1 - soft(r - r_in + 0.2, 0.8))
  # bevel: lit from the top left; a worn, grainy bronze with verdigris in the low side
  ang = (-dx - dy) / np.maximum(r, 1e-3) / math.sqrt(2)  # +1 top-left .. -1 bottom-right
  mid = (r - r_in) / max(r_out - r_in, 1e-3)  # 0 inner edge .. 1 outer edge
  ridge = 1 - np.abs(mid - 0.45) * 2.2
  n = grain(cv.h, cv.w, seed)
  shade = 0.55 + 0.35 * ang * np.clip(ridge, 0, 1) + 0.25 * (n - 0.5)
  col = lerp(BRONZE_LO, BRONZE, np.clip(shade * 1.4, 0, 1)) + np.clip(shade - 0.7, 0, 1)[..., None] * (BRONZE_HI - BRONZE)
  verd = np.clip((n - 0.62) * 4, 0, 1) * np.clip(-ang, 0, 1) * 0.6
  col = lerp(col, np.array((70, 120, 96)), verd)
  cv.over(soft(r - r_out - 0.9), RIM)  # thin dark rim so it reads over anything
  cv.over(ring, col)
  # a dark groove between bezel and gem
  cv.over(soft(np.abs(r - r_in) - 0.45, 0.7), RIM, 0.85)


def gem(kind, size=20, seed=7):
  dark, mid, hi, glow = GEMS[kind]
  cv = Canvas(size, size)
  c = size / 2
  r_out, r_in = size * 0.47, size * 0.31
  bezel(cv, c, c, r_out, r_in, seed)
  x, y = grid(cv)
  dx, dy = x - c, y - c
  r = np.hypot(dx, dy)
  n = grain(cv.h, cv.w, seed + 5, ((3, 0.5), (7, 0.35), (16, 0.15)))
  # domed enamel: darker rim, light pooled low right (light passing through), crackled grain
  t = np.clip(1 - r / r_in, 0, 1)
  base = lerp(dark, mid, np.clip(t * 1.3 + 0.25 * (n - 0.5), 0, 1))
  pool = np.clip(1 - np.hypot(dx - r_in * 0.3, dy - r_in * 0.35) / (r_in * 0.9), 0, 1) ** 2
  base = base + pool[..., None] * (glow - dark) * 0.55
  crack = np.clip(1 - np.abs(n - 0.5) * 18, 0, 1) * 0.25
  base = base * (1 - crack[..., None])
  cv.over(soft(r - r_in + 0.35), base)
  # inner shadow under the bezel's top edge
  sh = soft(r - r_in + 0.35) * np.clip((r / r_in - 0.55) * 2.2, 0, 1) * np.clip((-dy) / r_in + 0.2, 0, 1)
  cv.over(sh, RIM, 0.55)
  # specular glint, top left: an ivory crescent and a small hot spot
  g1 = soft(np.hypot(dx + r_in * 0.32, dy + r_in * 0.36) - r_in * 0.36, 1.2)
  g2 = soft(np.hypot(dx + r_in * 0.12, dy + r_in * 0.18) - r_in * 0.42, 1.2)
  cv.over(np.clip(g1 - g2 * 0.85, 0, 1), hi, 0.75)
  cv.over(soft(np.hypot(dx + r_in * 0.38, dy + r_in * 0.42) - r_in * 0.13, 0.7), IVORY, 0.9)
  return cv.rgba()


# --- hourglass ------------------------------------------------------------------------------------------------------
HG_FRAMES, HG_FLOW = 24, 18


def hourglass(i, size=20, seed=11):
  """Frame i: sand runs for HG_FLOW frames, then the glass turns over (180 deg) in the rest."""
  cv = Canvas(size, size)
  x, y = grid(cv)
  c = size / 2
  if i < HG_FLOW:
    ang, fill = 0.0, i / (HG_FLOW - 1)
  else:
    ang, fill = math.pi * (i - HG_FLOW + 1) / (HG_FRAMES - HG_FLOW + 1), 1.0
  ca, sa = math.cos(ang), math.sin(ang)
  # local coordinates (u across, v down) of the unrotated glass
  u = (x - c) * ca + (y - c) * sa
  v = -(x - c) * sa + (y - c) * ca
  H, W = size * 0.40, size * 0.30  # half height of the glass, half width of a bulb
  n = grain(cv.h, cv.w, seed)
  # glass: two bulbs pinched at the waist (|u| < W * profile(v))
  prof = 0.10 + 0.62 * np.clip(np.abs(v) / (H * 0.82), 0, 1) ** 0.8
  inside = soft(np.abs(u) - W * prof, 0.7) * soft(np.abs(v) - H * 0.82, 0.7)
  glass = np.array((60, 54, 46))
  cv.over(soft(np.abs(u) - W * prof - 0.9, 0.7) * soft(np.abs(v) - H * 0.82 - 0.6, 0.7), RIM, 0.9)
  cv.over(inside, glass, 0.45)
  # sand (in screen space: it lies at the bottom of each bulb whatever the turn): upper bulb empties, lower fills
  if i < HG_FLOW:
    top_lvl = -H * 0.82 + (H * 0.8) * fill  # the upper sand's surface moves down to the waist
    upper = inside * (v < 0) * np.clip((v - top_lvl) * 2, 0, 1)
    low_lvl = H * 0.82 - (H * 0.78) * fill
    lower = inside * (v > 0) * np.clip((v - low_lvl) * 2, 0, 1)
    stream = soft(np.abs(u) - 0.35, 0.5) * (v > -H * 0.1) * (v < H * 0.82) * (fill < 0.98)
    sand = np.clip(upper + lower + stream * 0.9, 0, 1)
  else:
    # turning over: all the sand in the (now upper) bulb that was the lower one
    sand = inside * (v > 0) * np.clip((v - H * 0.04) * 2, 0, 1)
  sand_col = lerp(np.array((170, 146, 104)), IVORY, n)
  cv.over(sand, sand_col)
  # glass sheen on the left of each bulb
  sheen = inside * soft(np.abs(u + W * prof * 0.55) - W * 0.12, 0.6) * (np.abs(v) > H * 0.25)
  cv.over(sheen, IVORY, 0.35)
  # bronze caps and posts
  cap = soft(np.abs(u) - W * 1.25, 0.6) * soft(np.abs(np.abs(v) - H * 0.92) - size * 0.055, 0.6)
  posts = soft(np.abs(np.abs(u) - W * 1.08) - size * 0.035, 0.5) * soft(np.abs(v) - H * 0.9, 0.6)
  metal = np.clip(cap + posts, 0, 1)
  lit = 0.55 + 0.35 * np.clip(-(x - c) / size - (y - c) / size, -1, 1) + 0.3 * (n - 0.5)
  mcol = lerp(BRONZE_LO, BRONZE_HI, np.clip(lit, 0, 1))
  rim = soft(np.abs(u) - W * 1.25 - 0.8, 0.6) * soft(np.abs(np.abs(v) - H * 0.92) - size * 0.055 - 0.8, 0.6)
  rim = np.clip(rim + soft(np.abs(np.abs(u) - W * 1.08) - size * 0.035 - 0.8, 0.5) * soft(np.abs(v) - H * 0.9 - 0.6, 0.6), 0, 1)
  cv.over(rim, RIM, 0.9)
  cv.over(metal, mcol)
  return cv.rgba()


# --- combat mode button -----------------------------------------------------------------------------------------------
def mode_plate(state, W=150, H=22, seed=71):
  """The turn-based / real-time switch above the turn strip: a worn bronze plaque with an umber face; the words are an engine
  label on top (game font, sharp at any UI scale). state 0 normal, 1 pressed (lit face), 2 disabled (grey)."""
  cv = Canvas(W, H)
  x, y = grid(cv)
  cx, cy = W / 2, H / 2
  def rbox(hw, hh, r):  # signed distance of a rounded box
    qx, qy = np.abs(x - cx) - (hw - r), np.abs(y - cy) - (hh - r)
    return np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - r
  n = grain(cv.h, cv.w, seed, ((4, 0.45), (10, 0.35), (26, 0.2)))
  outer, inner = rbox(W / 2 - 1.0, H / 2 - 1.0, 5.0), rbox(W / 2 - 3.6, H / 2 - 3.6, 3.0)
  cv.over(soft(outer - 0.9), RIM)
  # bronze frame lit from the top left, verdigris in its low side
  lit = 0.55 + 0.35 * np.clip((cy - y) / (H / 2) * 0.8 + (cx - x) / (W / 2) * 0.2, -1, 1) + 0.3 * (n - 0.5)
  frame = lerp(BRONZE_LO, BRONZE_HI, np.clip(lit, 0, 1))
  frame = lerp(frame, np.array((70, 120, 96)), np.clip((n - 0.64) * 4, 0, 1) * np.clip((y - cy) / (H / 2), 0, 1) * 0.6)
  if state == 2:
    frame = frame @ np.array((0.3, 0.59, 0.11))[:, None] * np.ones(3) * 0.7
  cv.over(soft(outer), frame)
  cv.over(soft(np.abs(inner) - 0.45, 0.7), RIM, 0.85)  # groove between frame and face
  t = np.clip((y - (cy - H / 2 + 3)) / (H - 6), 0, 1)
  top, bot = {0: ((58, 40, 24), (20, 13, 8)), 1: ((96, 66, 34), (36, 24, 12)), 2: ((40, 38, 36), (16, 15, 14))}[state]
  face = lerp(np.array(top, np.float64), np.array(bot, np.float64), t) * (0.9 + 0.2 * n[..., None])
  cv.over(soft(inner + 0.3), face)
  # a thin ivory line just inside the face's top edge, the PST UI's bone trim
  cv.over(soft(np.abs(inner + 1.6) - 0.35, 0.6) * (y < cy) * soft(np.abs(x - cx) - (W / 2 - 9), 3), IVORY, 0.35)
  return cv.rgba()

# --- journal speaker --------------------------------------------------------------------------------------------------
def speaker(waves, size=30, seed=61):
  """A worn bronze ear-trumpet horn pointing right; `waves` amber arcs in front of it, none = silent (a duller horn)."""
  cv = Canvas(size, size)
  x, y = grid(cv)
  cy = size / 2
  n = grain(cv.h, cv.w, seed, ((5, 0.4), (12, 0.35), (30, 0.25)))
  x0, x1, x2 = size * 0.10, size * 0.28, size * 0.54  # back of the driver box, throat, mouth of the horn
  half = np.where(x < x1, size * 0.125, size * 0.125 + (np.clip((x - x1) / (x2 - x1), 0, 1) ** 1.35) * size * 0.235)
  body = np.maximum(np.abs(y - cy) - half, np.maximum(x0 - x, x - x2))
  lip = np.hypot((x - x2) * 2.4, (y - cy)) - size * 0.375  # the mouth, seen a little from the side
  cv.over(soft(np.minimum(body, lip) - 1.1, 0.9), RIM)
  lit = 0.62 + 0.55 * np.clip((cy - y) / (size * 0.36), -1, 1) * 0.75 + 0.45 * (n - 0.5)
  metal = lerp(BRONZE_LO, BRONZE_HI, np.clip(lit, 0, 1))
  verd = np.clip((n - 0.6) * 4, 0, 1) * np.clip((y - cy) / (size * 0.2), 0, 1) * 0.7
  cv.over(soft(body, 0.7), lerp(metal, np.array((70, 120, 96)), verd))
  cv.over(soft(np.abs(x - x1) - 0.45, 0.6) * soft(body, 0.7), RIM, 0.7)  # seam between box and horn
  cv.over(soft(lip, 0.7), lerp(BRONZE, BRONZE_HI, np.clip(lit, 0, 1)))
  cv.over(soft(lip + 1.5, 0.8), UMBER, 0.95)
  cv.over(soft(np.hypot((x - x2) * 2.0, y - cy) - size * 0.085, 0.8), IVORY if waves else BRONZE, 0.9)
  for k in range(3):
    r = size * (0.17 + 0.105 * k)
    dx = x - x2 - size * 0.04
    d = np.hypot(dx, y - cy)
    arc = soft(np.abs(d - r) - size * 0.022, 0.8) * np.clip((dx / np.maximum(d, 1e-3) - 0.62) * 8, 0, 1)
    if k < waves:
      cv.over(soft(np.abs(d - r) - size * 0.022 - 0.9, 0.9) * np.clip((dx / np.maximum(d, 1e-3) - 0.58) * 8, 0, 1), RIM, 0.8)
      cv.over(arc, np.array((250, 206, 112), np.float64))
  return cv.rgba()


# --- turn order: end scrollwork and the active card's pointer ------------------------------------------------------
def _stroke(cv, pts, r0, r1, x, y):
  """Coverage of a tapered stroke through pts (1x px), radius r0 at the start to r1 at the end."""
  m = np.zeros((cv.h, cv.w))
  n = len(pts)
  for k, (px, py) in enumerate(pts):
    r = r0 + (r1 - r0) * k / max(n - 1, 1)
    m = np.maximum(m, soft(np.hypot(x - px, y - py) - r, 0.6))
  return m


def _curl(cx, cy, r0, turns, a0, sign, steps=70, grow=1.0):
  """A spiral from radius r0 inward (scroll end): points from the outside in."""
  out = []
  for k in range(steps):
    t = k / (steps - 1)
    a = a0 + sign * turns * 2 * math.pi * t
    r = r0 * (1 - 0.82 * t) * grow
    out.append((cx + r * math.cos(a), cy + r * math.sin(a)))
  return out


def _sweep(x0, y0, x1, y1, bend, steps=60):
  """A quadratic curve from (x0,y0) to (x1,y1), bent sideways by `bend` px."""
  mx, my = (x0 + x1) / 2, (y0 + y1) / 2
  dx, dy = x1 - x0, y1 - y0
  L = math.hypot(dx, dy) or 1
  cx, cy = mx - dy / L * bend, my + dx / L * bend
  return [((1 - t) ** 2 * x0 + 2 * (1 - t) * t * cx + t * t * x1, (1 - t) ** 2 * y0 + 2 * (1 - t) * t * cy + t * t * y1)
          for t in np.linspace(0, 1, steps)]


def strip_scroll(mirror, S=44, seed=91):
  """The turn order panel's end (BG3's gilt leaves, in PST bronze): from the panel's top corner (right edge, y 7) one
  tendril runs left along the top and curls, one runs down the side and curls, two short leaves between."""
  cv = Canvas(S, S)
  x, y = grid(cv)
  if mirror:
    x = S - x
  n = grain(cv.h, cv.w, seed, ((4, 0.45), (10, 0.35), (24, 0.2)))
  ox, oy = S - 4.5, 7.5  # where it meets the panel's corner
  top = _sweep(ox, oy, 9, 5.5, -3.0) + _curl(8.5, 9.5, 4.2, 1.15, -math.pi / 2, -1)
  side = _sweep(ox, oy, ox - 6, S - 9, 5.0) + _curl(ox - 9.5, S - 9.5, 3.6, 1.1, 0.0, 1)
  leaf1 = _sweep(ox - 2, oy + 1, 20, 17, 4.0, 40) + _curl(18.5, 20.0, 2.6, 0.9, -math.pi, -1, 40)
  leaf2 = _sweep(ox - 1, oy + 2, ox - 14, 30, -3.0, 40) + _curl(ox - 15.5, 31.5, 2.4, 0.9, -math.pi / 2, 1, 40)
  body = np.zeros((cv.h, cv.w))
  for pts, r0, r1 in ((top, 1.6, 0.55), (side, 1.6, 0.55), (leaf1, 1.2, 0.45), (leaf2, 1.2, 0.45)):
    body = np.maximum(body, _stroke(cv, pts, r0, r1, x, y))
  knot = soft(np.hypot(x - ox, y - oy) - 2.6, 0.7)
  body = np.maximum(body, knot)
  # a thin dark rim so it reads over any floor, then bronze lit from the top left with a bright edge
  rim = np.zeros((cv.h, cv.w))
  for pts, r0, r1 in ((top, 2.5, 1.3), (side, 2.5, 1.3), (leaf1, 2.1, 1.2), (leaf2, 2.1, 1.2)):
    rim = np.maximum(rim, _stroke(cv, pts, r0, r1, x, y))
  rim = np.maximum(rim, soft(np.hypot(x - ox, y - oy) - 3.5, 0.7))
  cv.over(rim, RIM, 0.8)
  lit = 0.55 + 0.45 * np.clip((S / 2 - y) / S + (S / 2 - x) / (2 * S), -1, 1) + 0.4 * (n - 0.5)
  metal = lerp(BRONZE_LO, BRONZE_HI, np.clip(lit, 0, 1))
  metal = lerp(metal, np.array((70, 120, 96)), np.clip((n - 0.66) * 4, 0, 1) * 0.45)  # a little verdigris
  cv.over(body, metal)
  cv.over(knot * soft(np.hypot(x - ox + 0.7, y - oy + 0.7) - 1.0, 0.6), BRONZE_HI, 0.8)
  return cv.rgba()


def dead_card(part, W=70, H=109, seed=101):
  """A dead creature's turn order card (BG3: it turns crimson, then falls). Drawn as a BAM, not a fill: the fall menu's
  opacity fades BAMs, never fills. part 0 = the crimson face (a soft light from the top, faint grain; no rim, so it can be
  drawn at any height while it rises), part 1 = its rim (dark burgundy, 2 px, empty inside)."""
  cv = Canvas(W, H)
  x, y = grid(cv)
  if part == 0:
    n = grain(cv.h, cv.w, seed, ((6, 0.5), (16, 0.3), (40, 0.2)))
    t = np.clip(y / H, 0, 1)
    col = lerp(np.array((214, 44, 62), np.float64), np.array((150, 20, 38), np.float64), t)
    col = col * (0.94 + 0.12 * n)[..., None]
    cv.over(np.ones((cv.h, cv.w)), col, 0.94)
  else:
    inside = (x > 2) & (x < W - 2) & (y > 2) & (y < H - 2)
    cv.over(1.0 - inside.astype(np.float64), np.array((96, 22, 30), np.float64))
    edge = ((x > 2) & (x < 3)) | ((y > 2) & (y < 3))
    cv.over(edge.astype(np.float64) * inside.astype(np.float64), np.array((240, 120, 120), np.float64), 0.35)
  return cv.rgba()


def card_pointer(W=12, H=7):
  """The small ivory triangle under the active turn order card, point up, with a thin dark rim."""
  cv = Canvas(W, H)
  x, y = grid(cv)
  cx = W / 2
  # inside the triangle (apex at the top): distance to its two slanted sides and the base
  half = (y - 0.8) / (H - 1.6) * (W / 2 - 1.2)
  d = np.maximum(np.abs(x - cx) - half, np.maximum(0.8 - y, y - (H - 0.8)))
  cv.over(soft(d - 0.9, 0.7), RIM, 0.85)
  cv.over(soft(d, 0.6), IVORY)
  return cv.rgba()


# --- bars -----------------------------------------------------------------------------------------------------------
def bar_frame(W, H, ends, seed, track_col, ornate):
  """Frame 0 of a bar: a recessed dark track (bar W x H at (ends, pad)) in an iron frame with a bronze lip and, if
  ornate, BG3-like spear-point ends of `ends` px each side."""
  pad = 4 if ornate else 2
  TW, TH = W + 2 * ends, H + 2 * pad
  cv = Canvas(TW, TH)
  x, y = grid(cv)
  n = grain(cv.h, cv.w, seed)
  bx0, bx1, by0, by1 = ends, ends + W, pad, pad + H
  cy = (by0 + by1) / 2
  # box distance to the bar rect
  def box(m):
    qx = np.maximum(np.abs(x - (bx0 + bx1) / 2) - ((bx1 - bx0) / 2 + m), 0)
    qy = np.maximum(np.abs(y - cy) - ((by1 - by0) / 2 + m), 0)
    return np.hypot(qx, qy) - 0.01
  if ornate:
    # spear points: a long thin bronze shaft from each end, a leaf-shaped blade, a small ring at the bar
    for side in (-1, 1):
      ex = bx0 if side < 0 else bx1
      tip = ex + side * (ends - 1.5)
      t = (x - ex) * side  # 0 at the bar end .. ends at the tip
      shaft = soft(np.abs(y - cy) - 0.75, 0.5) * (t > 0) * (t < ends * 0.62)
      # leaf blade from 0.5 .. 1.0 of the length: width bulges then points
      s = np.clip((t - ends * 0.48) / (ends * 0.52), 0, 1)
      half = (H * 0.42) * np.sin(np.pi * np.clip(s, 0, 1)) ** 0.9 * (1 - s) ** 0.35 + 0.3
      blade = soft(np.abs(y - cy) - half, 0.6) * (t > ends * 0.48) * ((x - tip) * side < 0.5)
      ring = soft(np.abs(np.hypot(x - (ex + side * 3.2), y - cy) - 2.4) - 0.8, 0.5)
      m = np.clip(shaft + blade + ring, 0, 1)
      outline = np.clip(soft(np.abs(y - cy) - 1.7, 0.5) * (t > 0) * (t < ends * 0.62) +
                        soft(np.abs(y - cy) - half - 1.0, 0.6) * (t > ends * 0.46) * ((x - tip) * side < 1.4) +
                        soft(np.abs(np.hypot(x - (ex + side * 3.2), y - cy) - 2.4) - 1.8, 0.5), 0, 1)
      cv.over(outline, RIM, 0.95)
      lit = 0.6 + 0.6 * np.clip((cy - y) / (H * 0.5), -1, 1) * 0.5 + 0.35 * (n - 0.5)
      cv.over(m, lerp(BRONZE_LO, BRONZE_HI, np.clip(lit, 0, 1)))
      # a central ridge line on the blade
      cv.over(blade * soft(np.abs(y - cy) - 0.3, 0.4), BRONZE_HI, 0.7)
  # the frame: dark rim, iron band, bronze lip on top edge, then the track
  cv.over(soft(box(2.6), 0.7), RIM)
  iron = lerp(IRON * 0.7, IRON * 1.5, np.clip(0.5 + (cy - y) / (H + 4) + 0.4 * (n - 0.5), 0, 1))
  cv.over(soft(box(1.8), 0.7), iron)
  lip = soft(box(1.8), 0.7) * (1 - soft(box(0.9), 0.6)) * np.clip((cy - y) / (H * 0.5) + 0.2, 0, 1)
  cv.over(lip, BRONZE_HI, 0.55)
  cv.over(soft(box(0.6), 0.6), RIM)
  # recessed track: very dark, a little lighter at the bottom, faint grain
  tr = track_col * (0.65 + 0.5 * np.clip((y - by0) / max(H, 1), 0, 1))[..., None] * (0.85 + 0.3 * n)[..., None]
  cv.over(soft(box(0.0), 0.6), tr)
  return cv.rgba(), (bx0, by0)


def bar_glass(W, H, ends, seed, ornate, ticks):
  pad = 4 if ornate else 2
  cv = Canvas(W + 2 * ends, H + 2 * pad)
  x, y = grid(cv)
  bx0, bx1, by0, by1 = ends, ends + W, pad, pad + H
  inside = (x > bx0) & (x < bx1) & (y > by0) & (y < by1)
  inside = inside.astype(np.float64)
  # top sheen band and a soft inner shadow along the top and both ends
  t = (y - by0) / H
  sheen = inside * np.clip(1 - np.abs(t - 0.22) / 0.14, 0, 1) ** 1.5
  cv.over(sheen, IVORY, 0.22)
  shadow = inside * np.clip(1 - t / 0.22, 0, 1)
  cv.over(shadow, RIM, 0.35)
  edge = inside * np.clip(1 - np.minimum(x - bx0, bx1 - x) / 3.0, 0, 1)
  cv.over(edge, RIM, 0.45)
  bottom = inside * np.clip((t - 0.8) / 0.2, 0, 1)
  cv.over(bottom, RIM, 0.3)
  for k in range(1, ticks):
    tx = bx0 + W * k / ticks
    cv.over(inside * soft(np.abs(x - tx) - 0.45, 0.5) * (t > 0.12) * (t < 0.88), RIM, 0.55)
  return cv.rgba()


def bar_fills(W, H, cols, seed, frames=51):
  """Fill frames: frame i covers i/(frames-1) of the bar. cols = (dark, mid, light) from the bottom to the top band.
  Brushed horizontal streaks, a brighter leading edge, the texture fixed in bar space (no stretching)."""
  dark, mid, light = (np.array(c, np.float64) for c in cols)
  base = Canvas(W, H)
  x, y = grid(base)
  t = y / H
  n = grain(base.h, base.w, seed, ((10, 0.35), (30, 0.25), (80, 0.15)))
  streak = value_noise(base.h, base.w * 1, 1 * SS, seed + 3)  # fine horizontal streaks
  streak = np.repeat(streak[:, :1], base.w, 1) * 0.5 + streak * 0.5
  # vertical profile: dark bottom, mid body, light band near the top, darker very top line
  prof = np.where(t < 0.18, 0.55 + t * 2.2, np.where(t < 0.36, 1.0, 0.95 - (t - 0.36) * 0.75))
  col = lerp(dark, mid, np.clip(prof, 0, 1))
  col = col + np.clip(1 - np.abs(t - 0.27) / 0.09, 0, 1)[..., None] * (light - mid) * 0.8
  col = col * (0.88 + 0.22 * n + 0.10 * (streak - 0.5))[..., None]
  out = []
  for i in range(frames):
    cv = Canvas(W, H)
    fw = W * i / (frames - 1)
    if fw > 0:
      m = soft(x - fw, 0.8)
      cv.over(m, col)
      # leading edge: a bright sliver and a dark cut right behind it
      cv.over(m * soft(np.abs(x - (fw - 1.2)) - 0.6, 0.6), light, 0.55)
    out.append(cv.rgba())
  return out


def make_all(only):
  made = {}
  def want(n): return not only or n in only
  if want("PFACTOK"): made["PFACTOK"] = [gem("ok")]
  if want("PFACTNO"): made["PFACTNO"] = [gem("no")]
  if want("PFACTHG"): made["PFACTHG"] = [hourglass(i) for i in range(HG_FRAMES)]
  if want("PFVOICE"): made["PFVOICE"] = [speaker(k) for k in range(4)]
  if want("PFMODE"): made["PFMODE"] = [mode_plate(0), mode_plate(1), mode_plate(1), mode_plate(2)]
  if want("PFSTRIP"): made["PFSTRIP"] = [strip_scroll(False), strip_scroll(True)]
  if want("PFCARDTR"): made["PFCARDTR"] = [card_pointer()]
  if want("PFCARDRD"): made["PFCARDRD"] = [dead_card(0), dead_card(1)]
  HPW, HPH, HPE = 340, 14, 30
  if want("PFHPBAR"):
    f0, _ = bar_frame(HPW, HPH, HPE, 21, np.array((40, 10, 8), np.float64), True)
    made["PFHPBAR"] = [f0, bar_glass(HPW, HPH, HPE, 21, True, 4)]
  if want("PFHPFIL"):
    made["PFHPFIL"] = bar_fills(HPW, HPH, ((70, 6, 6), (168, 22, 20), (240, 104, 84)), 31)
  MVW, MVH = 170, 18
  if want("PFMVBAR"):
    f0, _ = bar_frame(MVW, MVH, 3, 41, np.array((28, 20, 12), np.float64), False)
    made["PFMVBAR"] = [f0, bar_glass(MVW, MVH, 3, 41, False, 1)]
  if want("PFMVFIL"):
    made["PFMVFIL"] = bar_fills(MVW, MVH, ((92, 58, 14), (186, 136, 44), (250, 214, 120)), 51)
  return made


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("--only", help="comma list of BAM names")
  ap.add_argument("--preview", help="PNG sheet (3x) of every BAM over a dark floor and over the bar's umber")
  a = ap.parse_args()
  only = set(a.only.upper().split(",")) if a.only else None
  made = make_all(only)
  for name, fr in made.items():
    write_bam(OUT / f"{name}.BAM", fr)
    print(f"{name}.BAM: {len(fr)} frame(s) {fr[0].shape[1]}x{fr[0].shape[0]}")
  if a.preview:
    z = 3
    rows = []
    for name, fr in made.items():
      pick = fr if len(fr) <= 24 else [fr[k] for k in (0, 10, 25, 40, 50)]
      if name in ("PFHPBAR", "PFMVBAR"):  # track + half fill + glass together
        fill = made.get("PFHPFIL" if name == "PFHPBAR" else "PFMVFIL")
        comp = Image.fromarray(fr[0], "RGBA")
        if fill:
          ends = 30 if name == "PFHPBAR" else 3
          pad = 4 if name == "PFHPBAR" else 2
          for k in (30,):
            f = Image.fromarray(fill[k], "RGBA")
            comp.alpha_composite(f, (ends, pad))
        comp.alpha_composite(Image.fromarray(fr[1], "RGBA"))
        pick = [fr[0], np.array(comp)]
      w = sum(p.shape[1] for p in pick) * z + 8 * len(pick)
      h = max(p.shape[0] for p in pick) * z
      row = Image.new("RGB", (w, h * 2 + 4), (0, 0, 0))
      xx = 0
      for p in pick:
        im = Image.fromarray(p, "RGBA").resize((p.shape[1] * z, p.shape[0] * z), Image.NEAREST)
        for k, bg in enumerate(((52, 44, 36), (24, 18, 13))):
          tile = Image.new("RGB", im.size, bg)
          tile.paste(im, (0, 0), im)
          row.paste(tile, (xx, k * (h + 4)))
        xx += im.size[0] + 8
      rows.append(row)
    W = max(r.size[0] for r in rows)
    sheet = Image.new("RGB", (W, sum(r.size[1] + 10 for r in rows)), (90, 90, 90))
    yy = 0
    for r in rows:
      sheet.paste(r, (0, yy))
      yy += r.size[1] + 10
    sheet.save(a.preview)
    print("preview", a.preview)


if __name__ == "__main__":
  main()
