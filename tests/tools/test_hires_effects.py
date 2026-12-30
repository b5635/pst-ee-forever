# SPDX-License-Identifier: GPL-2.0-or-later
"""The HD effect build gives no soft edge to what data/vfxglow.tsv says does not glow (runs in the hires venv)."""
import os, subprocess
import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PY = r"D:\hires\venv\Scripts\python.exe"


@pytest.mark.skipif(not os.path.exists(PY), reason="no hires venv on this machine")
def test_solid_follows_the_glow_table():
  code = ("import sys; sys.path.insert(0, r'%s'); import effects as E; "
          "print([E.solid(n) for n in ('NDMAROE', 'AR1501_A', 'S056ITRL', 'T_FBLD03', 'A13XXDE', 'S056FEXP', 'SP24SPHM', 'S030SWAT')])" % os.path.join(ROOT, "tools", "hires"))
  out = subprocess.run([PY, "-I", "-c", code], capture_output=True, text=True, check=True).stdout
  assert out.strip() == "[True, True, True, True, True, False, False, True]"


@pytest.mark.skipif(not os.path.exists(PY), reason="no hires venv on this machine")
def test_dim_shaft_between_two_glows_stays_and_the_dim_disc_fades():
  """An arrow (S113BWAR): the rim fade, as deep as the glow is thick, took the thin shaft away, or cut it off where it meets the glows."""
  code = r"""
import sys; sys.path.insert(0, r'%s'); import effects as E, numpy as np
yy, xx = np.mgrid[:160, :400]
disc = np.maximum(50 - np.hypot(yy - 80, xx - 60), 50 - np.hypot(yy - 80, xx - 340))
shaft = (abs(yy - 80) <= 4) & (xx > 60) & (xx < 340)
on = (disc > 0) | shaft
rgb = np.zeros((160, 400, 3), np.uint8); rgb[on] = (30, 40, 0); rgb[shaft] = (60, 80, 0)
a = E.soft_rim(rgb, on.astype(np.float32))
print(bool(a[80, 90:310].min() > 0.9), bool(a[32, 60] < 0.1))
""" % os.path.join(ROOT, "tools", "hires")
  out = subprocess.run([PY, "-I", "-c", code], capture_output=True, text=True, check=True).stdout
  assert out.strip() == "True True"
