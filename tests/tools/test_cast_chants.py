# SPDX-License-Identifier: GPL-2.0-or-later
"""Spell chants: every PST:EE spell is in the generated table and all 48 BG2 chants are in data/override
(tools/cast_chants.py check)."""
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import needs  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


@needs.game
def test_every_spell_mapped_and_every_chant_shipped():
  r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "cast_chants.py"), "check"],
                     capture_output=True, text=True, cwd=ROOT)
  assert r.returncode == 0, r.stdout + r.stderr
  assert ", 0 problems" in r.stdout


def test_chants_are_ogg_the_engine_reads():
  for g in "MFS":
    for t in "MP":
      for i in range(1, 9):
        with open(os.path.join(ROOT, "data", "override", f"PFCH{g}{t}{i:02d}.WAV"), "rb") as f:
          assert f.read(4) == b"OggS"


def test_bg2_names_decide_the_cures():
  table = dict(re.findall(r'\{"([A-Z0-9_#]+)", (\d)\}',
                          open(os.path.join(ROOT, "src", "modules", "sound", "cast_chant_table.h"), encoding="utf-8").read()))
  assert table["SPPR102"] == "7" and table["SPPR601"] == "7"  # Cure Light Wounds, Heal: necromancy as in BG2
  assert table["SPWI107"] == "6"  # Magic Missile: invocation
  assert table["SPIN101"] == "0"  # Litany of Curses: no chant
