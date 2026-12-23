# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/hires/palette_audit.py: which palette blocks the engine writes, and that the audit sees a wrong colour (hires venv)."""
import os, subprocess
import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PY = r"D:\hires\venv\Scripts\python.exe"
HDS = r"C:\GOG Games\Planescape Torment - Enhanced Edition\pst_forever\assets\hires\sprites\DSTDHLFB.HDS"
pytestmark = pytest.mark.skipif(not (os.path.exists(PY) and os.path.exists(HDS)), reason="no hires venv or HD sprites here")


def run(code):
  head = f"import sys; sys.path.insert(0, r'{ROOT}\\tools\\hires'); import palette_audit as A\n"
  r = subprocess.run([PY, "-I", "-c", head + code], capture_output=True, text=True)
  assert r.returncode == 0, r.stderr
  return r.stdout.split("\n")


def test_the_blocks_are_the_ones_the_engine_writes():
  """Slots packed in order and ending at entry 255; two colours on one slot (F00B, the Curst man): the last one wins."""
  out = run('''
an = A.animations()
for k in (0xF03D, 0xF00A, 0xF00B, 0xF014, 0xF031, 0xF032): print(A.slots(an[k][1]))
''')
  assert out[:6] == ["[(128, 0), (160, 1), (192, 2), (224, 3)]", "[(128, 3), (160, 1), (192, 2), (224, 0)]",
                     "[(160, 3), (192, 1), (224, 2)]", "[(192, 0), (224, 1)]", "[(224, 0)]", "[]"]


def test_a_good_file_passes_and_a_spoilt_one_does_not():
  """The Hive townie as built, then with her cloth filed as skin, then with the palette of somebody else."""
  out = run('''
import numpy as np
bam, _ = A.S.load_bam("DSTDHLFB")
h = A.read_hds(r"%s")
real, p = A.hds_frame, ((128, 5), (160, 72), (192, 39), (224, 75))
def bad(pal, shown=None):
  m = A.Model(bam, 0, h)
  if shown is not None:
    good, m.shown = m.shown, lambda _: good(shown)
  d, on, _ = A.compare(m, pal)
  return 100 * (d > A.FAR).sum() / on.sum(), m.swapped()
pal = A.painted(bam.palette, p)
b, s = bad(pal)
print(b < 2, s)
b, s = bad(pal, A.painted(bam.palette, ((128, 5), (160, 16), (192, 39), (224, 75))))
print(b > A.BAD_SHARE)
def spoilt(h, i):
  hd, low, seg = real(h, i)
  return hd, low, np.where(seg == 5, 6, seg).astype(np.uint8)
A.hds_frame = spoilt
b, s = bad(pal)
print(b > A.BAD_SHARE, any(x[:2] == (5, 6) and x[2] > 50 for x in s))
''' % HDS)
  assert out[:3] == ["True []", "True", "True True"]
