# SPDX-License-Identifier: GPL-2.0-or-later
"""The wide bottom bar's background pieces (tools/make_bar_mos.py) cover the game's ACTBG without a gap or overlap."""
import os
import sys

ROOT = os.path.join(os.path.dirname(__file__), "..", "..")
sys.path.insert(0, os.path.join(ROOT, "tools"))
import make_bar_mos as m  # noqa: E402
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import needs  # noqa: E402


@needs.game
def test_pieces_are_the_games_bar():
  area, at = 0, 0
  for name, data in m.make().items():
    with open(os.path.join(ROOT, "data", "override", name + ".MOS"), "rb") as f:
      assert f.read() == data, name + ": run tools/make_bar_mos.py"
    w, h, bl = m.blocks(data)
    assert m.CUTS[name] == (at, at + w) and h == 239
    assert all(b[5] >= 0 and b[5] + b[3] <= w for b in bl)
    assert sum(b[3] * b[4] for b in bl) == w * h
    at += w
    area += w * h
  assert area == 2880 * 239
