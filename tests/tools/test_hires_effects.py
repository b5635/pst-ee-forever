# SPDX-License-Identifier: GPL-2.0-or-later
"""The HD effect build gives no soft edge to what data/vfxglow.tsv says does not glow (runs in the hires venv)."""
import os, subprocess
import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PY = r"D:\hires\venv\Scripts\python.exe"


@pytest.mark.skipif(not os.path.exists(PY), reason="no hires venv on this machine")
def test_solid_follows_the_glow_table():
  code = ("import sys; sys.path.insert(0, r'%s'); import effects as E; "
          "print([E.solid(n) for n in ('NDMAROE', 'AR1501_A', 'S056ITRL', 'S056FEXP', 'SP24SPHM')])" % os.path.join(ROOT, "tools", "hires"))
  out = subprocess.run([PY, "-I", "-c", code], capture_output=True, text=True, check=True).stdout
  assert out.strip() == "[True, True, True, False, False]"
