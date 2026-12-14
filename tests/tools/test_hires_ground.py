# SPDX-License-Identifier: GPL-2.0-or-later
"""The loot piles' ground icons (tools/hires/ground_bams.txt): every ITM Ground icon field the game can draw
is listed, every listed BAM decodes, and the sprite farm picks them up (runs in the hires venv)."""
import os, subprocess
import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PY = r"D:\hires\venv\Scripts\python.exe"
pytestmark = pytest.mark.skipif(not os.path.exists(PY), reason="no hires venv on this machine")


def run(code):
  head = f"import sys; sys.path.insert(0, r'{ROOT}\\tools\\hires'); import sprites as P\n"
  return subprocess.run([PY, "-I", "-c", head + code], capture_output=True, text=True, check=True).stdout.split("\n")


def test_the_list_is_every_ground_icon_the_itms_point_at():
  """CItem::GetGroundIcon reads ITM +0x44; a resref the game has no BAM for draws nothing and is left out."""
  out = run('''
rows = P.ground_scan()
onfile = [line.split("\\t")[0] for line in open(P.GROUND_FILE, encoding="utf-8")
          if line[0] != "#" and "\\t" in line]
print([n for n, _ in rows] == onfile, len(rows))
print(all("ground icon" in src for _, src in rows))
''')
  assert out[0].split()[0] == "True"
  assert int(out[0].split()[1]) >= 5  # the five WMT* piles of PST:EE 3.2.2
  assert out[1] == "True"


def test_every_listed_bam_decodes_and_the_farm_picks_them_up():
  out = run('''
import sprite_depth as S
names = []
for line in open(P.GROUND_FILE, encoding="utf-8"):
  if line[0] == "#" or "\\t" not in line: continue
  bam, _ = S.load_bam(line.split("\\t")[0])
  assert len(bam.frames) >= 1 and len(bam.cycles) >= 1
  names.append(line.split("\\t")[0])
print(names == sorted(P.bams("", "^WMT")), names)
''')
  assert out[0].split()[0] == "True"