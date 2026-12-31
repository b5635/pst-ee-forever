# SPDX-License-Identifier: GPL-2.0-or-later
"""PLACEHOLDER hotbar icons of the weapon actions ([gameplay] weapon_actions): each action's initials in the frame of the
maneuver icons (make_move_bams.py), until there are painted pictures.

To replace one: put the picture (bone on black, like graphics/move_trip.jpg) at graphics/move_<id>.jpg, with the id from kActs
in src/modules/tbc/weapon_actions.h (graphics/move_cleave.jpg). This tool then uses it instead of the letters.

    python -I tools/make_weapon_action_bams.py [--preview OUT.png]
"""
import argparse
import re
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
from make_hud_bams import grain  # noqa: E402
from make_move_bams import BONE, EDGE, PAD, SIZE, figure, icon, ramp  # noqa: E402
from make_ui_bams import OUT, ROOT, write_bam_v1  # noqa: E402

TABLE = ROOT / "src" / "modules" / "tbc" / "weapon_actions.h"
LETTERS = {"cleave": "Cl", "lacerate": "La", "mighty": "Mi", "concussive": "Co", "sunder": "Su", "flare": "Fl", "fireblast": "Fi",
           "chomp": "Ch", "rend": "Re", "precise": "Pr", "flurry": "Fb", "steady": "St", "piercing": "Pi"}


def table():
  """(id, BAM) of every action, from the C++ table."""
  return re.findall(r'\{WeaponAct::\w+, "([a-z]+)",.*?"(PFWA[A-Z]{1,4})"', TABLE.read_text(encoding="utf-8"))


def letters(text, seed):
  n = SIZE - 2 * (EDGE + PAD)
  im = Image.new("L", (n * 4, n * 4))
  ImageDraw.Draw(im).text((n * 2, n * 2), text, fill=255, font=ImageFont.load_default(n * 2.6), anchor="mm")
  v = np.array(im.resize((n, n), Image.LANCZOS), np.float64) / 255
  return ramp(BONE, np.clip(v * (0.55 + 0.5 * grain(n, n, seed, ((2, 0.5), (7, 0.5)))), 0, 1))


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("--preview")
  a = ap.parse_args()
  made = {}
  for i, (name, bam) in enumerate(table()):
    seed = 1000 + 50 * i
    painted = (ROOT / "graphics" / f"move_{name}.jpg").is_file()
    made[bam] = icon(figure(name, seed) if painted else letters(LETTERS[name], seed), seed)
    write_bam_v1(OUT / f"{bam}.BAM", made[bam])
    print(bam, name, "painted" if painted else "placeholder")
  if a.preview:
    rows = np.concatenate([np.concatenate([fr[k] for fr in made.values()], 1) for k in (0, 1, 3)], 0)[..., :3]
    Image.fromarray(rows).resize((rows.shape[1] * 2, rows.shape[0] * 2), Image.BICUBIC).save(a.preview)


if __name__ == "__main__":
  main()
