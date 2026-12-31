# SPDX-License-Identifier: GPL-2.0-or-later
"""A creature must never hide its own effects: every shader that compares the draw place in the creature map with the owner's leaves a
margin. The place comes out of an 8 bit texture, k / 255 * 255 is not always k, and without the margin a creature at some places covered
the fire on itself (in game: tests/ingame/own_effects.lua)."""
import glob
import os
import re

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def test_margin():
  seen = 0
  for path in glob.glob(os.path.join(ROOT, "src", "**", "*"), recursive=True):
    if not path.endswith((".h", ".cpp", ".inl", ".inc")): continue
    for line in re.findall(r".*> u_owner\b.*", open(path, encoding="utf-8").read()):
      seen += 1
      assert "> u_owner + 0.5" in line, f"{path}: {line.strip()}"
  assert seen >= 7
