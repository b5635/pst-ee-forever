# SPDX-License-Identifier: GPL-2.0-or-later
"""data/animlights.tsv has one well-formed row for every animation an area places (tools/anim_lights.py check)."""
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import needs  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


@needs.game
def test_every_placed_animation_has_a_row():
  r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "anim_lights.py"), "check"],
                     capture_output=True, text=True, cwd=ROOT)
  assert r.returncode == 0, r.stdout + r.stderr
  assert ", 0 problems" in r.stdout


def test_mortuary_torches_light_and_gears_do_not():
  rows = {}
  for line in open(os.path.join(ROOT, "data", "animlights.tsv"), encoding="utf-8"):
    f = line.split("#", 1)[0].split()
    if f:
      rows[f[0]] = f
  assert rows["AR0202F1"][1] == "light" and rows["AR0202F1"][7] == "fire"
  assert rows["GEARS1"][1] == "none" and rows["CRATEYE1"][1] == "none"
