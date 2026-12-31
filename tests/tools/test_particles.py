# SPDX-License-Identifier: GPL-2.0-or-later
"""data/particles.tsv: every area of the game has a row of its own, and every painted fire lies on its map."""
import os
import struct
import sys

import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import needs  # noqa: E402

KINDS = {"dust", "ash", "sparks", "sand", "spores", "wisps"}


def rows():
  areas, fires = {}, []
  for line in open(os.path.join(ROOT, "data", "particles.tsv"), encoding="utf-8"):
    f = line.split("#", 1)[0].split()
    if not f:
      continue
    if f[0] == "fire":
      fires.append((f[1], *map(float, f[2:])))
    else:
      assert f[0] not in areas, f"{f[0]} twice"
      areas[f[0]] = f[1:]
  return areas, fires


def test_rows_are_well_formed():
  areas, fires = rows()
  for wed, f in areas.items():
    assert f == ["none"] or (len(f) % 2 == 0 and set(f[::2]) <= KINDS and all(0 < int(v) <= 200 for v in f[1::2])), wed
  assert all(len(f) == 5 for f in fires)


@needs.game
def test_every_area_has_a_row():
  sys.path.insert(0, os.path.join(ROOT, "tools"))
  import ieres
  areas, _ = rows()
  missing = set()
  for name, ext in ieres.load_key():
    if ext != "ARE" or not name.upper().startswith("AR"):  # other mods' areas go by their type
      continue
    wed = ieres.read(name, ext)[8:16].split(b"\0")[0].decode("latin1").upper()
    if not any(len(p) == len(wed) and all(a in ("?", b) for a, b in zip(p, wed)) for p in areas):
      missing.add(wed)
  assert not missing, f"no row in data/particles.tsv: {sorted(missing)}"


@needs.game
@pytest.mark.parametrize("fire", rows()[1], ids=lambda f: f"{f[0]}-{f[1]:.0f}")
def test_painted_fires_are_on_the_map(fire):
  sys.path.insert(0, os.path.join(ROOT, "tools"))
  import ieres
  wed = ieres.read(fire[0], "WED")
  w, h = struct.unpack_from("<HH", wed, struct.unpack_from("<I", wed, 0x10)[0])
  assert 0 < fire[1] < w * 64 and 0 < fire[2] < h * 64
