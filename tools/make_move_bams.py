# SPDX-License-Identifier: GPL-2.0-or-later
"""Hotbar icons of the turn-based maneuvers from the painted pictures in graphics/ (bone on black, as the Infinity
Engine's own action buttons): cut to the figure, aged and stained like the game's own
bone and metal, scaled down, put in a thin worn frame.

  PFTRIP.BAM    graphics/move_trip.jpg      kicking foot
  PFSPRINT.BAM  graphics/move_run.jpg       winged boot
  PFBLOCK.BAM   graphics/move_block.jpg     shield with arrows
  PFWITHDR.BAM  graphics/move_withdraw.jpg  running legs
  PFTURN.BAM    graphics/move_turn.jpg      burning skull (Turn Undead)

The weapon actions (kActs in src/modules/tbc/weapon_actions.h) come the same way from graphics/action_<name>.png: PFW*.BAM.

64x64 (about the size the bar shows them at on a 1440p screen), frames 0 normal, 1 pressed/lit, 2 = 1, 3 disabled.

    python -I tools/make_move_bams.py [--preview OUT.png]
"""
import argparse
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

sys.path.insert(0, str(Path(__file__).resolve().parent))
from make_hud_bams import grain, value_noise  # noqa: E402
from make_ui_bams import OUT, ROOT, write_bam_v1  # noqa: E402

SIZE = 64
SS = 6     # the figure is aged at this many times its size
EDGE = 3   # frame width
PAD = 2    # black between the frame and the figure
ICONS = {"PFTRIP": "trip", "PFSPRINT": "run", "PFBLOCK": "block", "PFWITHDR": "withdraw"}
ICONS = {n: f"move_{p}.jpg" for n, p in ICONS.items()}
# appended after the moves: an icon's place here seeds its wear, so the moves stay as they are
ICONS.update({n: f"action_{p}.png" for n, p in {
  "PFWCLEAV": "cleave", "PFWLACER": "lacerate", "PFWMIGHT": "mighty_strike", "PFWCONCS": "concussive_blow",
  "PFWSUNDR": "sunder_armor", "PFWFLARE": "flare", "PFWFIREB": "fire_blast", "PFWCHOMP": "chomp", "PFWREND": "rend",
  "PFWPRECS": "precise_strike", "PFWFLURR": "flurry_of_blows", "PFWSTEDY": "steady_shot", "PFWPIERC": "piercing_shot"}.items()})
ICONS["PFTURN"] = "move_turn.jpg"  # Turn Undead, last for the same reason

# shade 0..1 -> colour: the old bone and tarnished metal of the game's own interface
BONE = ((0.0, (4, 3, 2)), (0.2, (38, 29, 20)), (0.45, (104, 86, 62)), (0.7, (172, 152, 116)), (1.0, (234, 220, 186)))


def ramp(stops, t):
  xs = [x for x, _ in stops]
  return np.stack([np.interp(t, xs, [c[k] for _, c in stops]) for k in range(3)], -1)


def cracks(n, cell, seed, width):
  """Thin broken lines: where smooth noise crosses its middle, only in some places."""
  line = np.clip(1 - np.abs(value_noise(n, n, cell, seed) - 0.5) / width, 0, 1)
  return line * np.clip((value_noise(n, n, cell * 2, seed + 9) - 0.5) * 5, 0, 1)


def figure(name, seed):
  """The picture cut to a square round its figure, aged (old bone: soot in the hollows, stains, cracks, rust and
  verdigris) and scaled to what fits inside the frame."""
  im = Image.open(ROOT / "graphics" / name).convert("RGB")
  ys, xs = np.nonzero(np.array(im.convert("L").filter(ImageFilter.GaussianBlur(3))) > 60)
  x0, x1, y0, y1 = xs.min(), xs.max() + 1, ys.min(), ys.max() + 1
  s = max(x1 - x0, y1 - y0)
  left, top = (x0 + x1 - s) // 2, (y0 + y1 - s) // 2
  n = SIZE - 2 * (EDGE + PAD)
  k = n * SS
  im = im.crop((left, top, left + s, top + s)).resize((k, k), Image.LANCZOS).convert("L")  # outside the picture = black
  v = np.array(im, np.float64) / 255
  wide = np.array(im.filter(ImageFilter.GaussianBlur(3.2 * SS)), np.float64) / 255
  y, x = np.mgrid[0:k, 0:k] / k
  stain = grain(k, k, seed, ((3 * SS, 0.35), (8 * SS, 0.4), (18 * SS, 0.25)))
  fine = grain(k, k, seed + 3, ((SS // 2, 0.4), (SS, 0.6))) - 0.5
  t = v ** 1.35 * 1.02
  t *= 0.62 + 0.38 * np.clip(wide * 1.25, 0, 1)                  # soot toward the edges and in the hollows
  t *= 1.12 - 0.42 * (x * 0.45 + y * 0.55)                       # lit from the top left
  t *= 1 - 0.75 * np.clip((stain - 0.47) * 4, 0, 1) * 0.5        # stains
  t *= 1 - 0.55 * np.maximum(cracks(k, 11 * SS, seed + 20, 0.035), cracks(k, 6 * SS, seed + 40, 0.05))
  t = np.clip(t + fine * 0.34 * v, 0, 1)
  c = ramp(BONE, t)
  low = np.clip(1 - np.abs(t - 0.36) / 0.34, 0, 1) * np.clip(v * 2, 0, 1)
  rust = np.clip((value_noise(k, k, 9 * SS, seed + 60) - 0.55) * 4, 0, 1) * low * 0.45
  verd = np.clip((value_noise(k, k, 8 * SS, seed + 80) - 0.6) * 4, 0, 1) * low * 0.4
  c = c * (1 - rust[..., None]) + np.array((104, 46, 24)) * rust[..., None]
  c = c * (1 - verd[..., None]) + np.array((62, 88, 74)) * verd[..., None]
  c = Image.fromarray(np.clip(c, 0, 255).astype(np.uint8)).resize((n, n), Image.BOX)
  return np.array(c.filter(ImageFilter.UnsharpMask(0.8, 90, 0)), np.float64)


def icon(fig, seed):
  """The four frames of a button round a figure (SIZE minus frame and padding, RGB floats)."""
  y, x = np.mgrid[0:SIZE, 0:SIZE]
  f = np.array((10, 8, 6)) * (1.6 * grain(SIZE, SIZE, seed + 7, ((2, 0.5), (9, 0.5))) - 0.2)[..., None]
  m = EDGE + PAD
  f[m:-m, m:-m] = np.maximum(f[m:-m, m:-m], fig)
  d = np.minimum(np.minimum(x, SIZE - 1 - x), np.minimum(y, SIZE - 1 - y))
  lit = np.minimum(x, y) < np.minimum(SIZE - 1 - x, SIZE - 1 - y)  # top and left catch the light
  wear = grain(SIZE, SIZE, seed + 11, ((2, 0.45), (6, 0.55)))
  shade = np.where(lit, 0.74, 0.46) * np.array((0.3, 1.0, 0.55))[np.minimum(d, 2)] * np.clip(2.3 * wear - 0.2, 0.15, 1.5)
  metal = np.where((wear < 0.42)[..., None], np.array((138, 92, 62)), np.array((158, 152, 124)))  # rust in the pits of grey-green iron
  f = np.where((d < EDGE)[..., None], shade[..., None] * metal, f)
  glow = np.exp(-((x - SIZE / 2 + 0.5) ** 2 + (y - SIZE / 2 + 0.5) ** 2) / 260)[..., None]
  hot = np.where((d >= EDGE)[..., None], f * 1.1 + glow * np.array((80, 62, 38)), f * 1.2)
  grey = np.repeat(f.mean(2, keepdims=True), 3, 2) * 0.45
  alpha = np.full((SIZE, SIZE), 255, np.uint8)
  return [np.dstack([np.clip(a, 0, 255).astype(np.uint8), alpha]) for a in (f, hot, hot, grey)]


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("--preview")
  a = ap.parse_args()
  made = {n: icon(figure(p, 100 + 200 * i), 100 + 200 * i) for i, (n, p) in enumerate(ICONS.items())}
  for n, fr in made.items():
    write_bam_v1(OUT / f"{n}.BAM", fr)
    print(n, (OUT / f"{n}.BAM").stat().st_size)
  if a.preview:
    # normal, lit and disabled, six icons a row
    frames = list(made.values())
    frames += [[np.zeros_like(frames[0][0])] * 4] * (-len(frames) % 6)
    rows = np.concatenate([np.concatenate([fr[k] for fr in frames[i:i + 6]], 1)
                           for k in (0, 1, 3) for i in range(0, len(frames), 6)], 0)[..., :3]
    Image.fromarray(rows).resize((rows.shape[1] * 4, rows.shape[0] * 4), Image.BICUBIC).save(a.preview)


if __name__ == "__main__":
  main()
