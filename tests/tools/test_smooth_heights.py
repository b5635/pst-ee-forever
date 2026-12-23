# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/smooth_heights.py: a wall on a staircase of search-map cells gets a straight foot, the floor stays."""
import os, struct, sys

import numpy as np
import pytest

sys.path.append(os.path.join(os.path.dirname(__file__), "..", "..", "tools"))
import packing
import smooth_heights as sh

T = 2


def stairs():
  """A wall whose foot drops 12 px every 16 px (8 texels), floor below; 100 x 120 texels."""
  h = np.zeros((100, 120), np.float32)
  y = np.arange(100) * T
  for x in range(120):
    foot = 60 + (x // 8) * 6
    h[:, x] = np.maximum(foot - y, 0)
  return h


def raw(magic, a, unit):
  return struct.pack("<4sIIIIf8x", magic, 1, a.shape[1], a.shape[0], T, unit) + a.tobytes()


def test_stairs_become_a_slope():
  h = stairs()
  out = sh.smooth(h, T)
  row_old, row = np.diff(h[2, 30:90]), np.diff(out[2, 30:90])
  assert row_old.max() == 6 and (row_old == 0).sum() > 40  # the staircase
  assert row.max() < 1.0 and row.min() > 0.5               # 6 px per 8 texels = 0.75 each
  assert np.abs(out - h)[:, 30:90].max() <= 6              # never more than one stair away
  assert (out[h == 0] == 0).all()                          # the floor is still the floor


def test_two_walls_stay_apart():
  h = np.zeros((200, 40), np.float32)
  y = np.arange(200) * T
  h[:, :20] = np.maximum(100 - y, 0)[:, None]
  h[:, 20:] = np.maximum(240 - y, 0)[:, None]
  assert np.array_equal(sh.smooth(h, T), h)


def test_flat_part_leans_to_the_wall_and_not_back():
  h = np.zeros((60, 80), np.float32)
  h[:, :40] = (180 - np.arange(60) * T)[:, None]
  h[:, 40:] = sh.FLAT
  out = sh.smooth(h, T)
  assert np.array_equal(out[:, :40], h[:, :40])
  assert abs(out[10, 40] - out[10, 39]) < 12 and h[10, 40] - h[10, 39] == 96
  assert out[10, 79] > out[10, 40] + 20


def test_flat_part_alone_stays_flat():
  h = np.zeros((90, 80), np.float32)
  h[20:, 30:] = sh.FLAT                                    # reaches the map's edge
  h[:40, :10] = (100 - np.arange(40) * T)[:, None]         # a wall somewhere else
  assert np.array_equal(sh.smooth(h, T), h)


def test_chance_runs_are_left_alone():
  h = np.zeros((60, 40), np.float32) + 50
  h[10:13, 20] = [54, 52, 50]                              # 3 texels that happen to fall 2 px each
  assert np.array_equal(sh.smooth(h, T), h)


def test_manifest_gets_the_new_size_and_crc(tmp_path):
  import json, zlib
  (tmp_path / "AR1").mkdir()
  (tmp_path / "AR1" / "height.bin").write_bytes(b"new map")
  entry = lambda n: json.dumps({"n": n, "c": 0, "s": 1, "crc": 2}, separators=(",", ":"))
  other = entry("pst_forever/assets/lighting/AR1/lights.txt")
  m = tmp_path / "lighting.json"
  text = '{\n  "entries": [\n    %s,\n    %s\n  ]\n}\n'
  m.write_text(text % (entry("pst_forever/assets/lighting/AR1/height.bin"), other), newline="\n")
  assert sh.update_manifest(str(m), str(tmp_path)) == 1
  got = json.loads(m.read_text())["entries"]
  assert (got[0]["s"], got[0]["crc"]) == (7, zlib.crc32(b"new map"))
  assert (got[1]["s"], got[1]["crc"]) == (1, 2)
  assert sh.update_manifest(str(m), str(tmp_path)) == 0


def test_files_keep_the_floor_and_are_marked():
  h = stairs()
  q = np.rint(h / 0.0625).astype("<u2")
  n = np.full(h.shape + (3,), 77, np.uint8)
  new_h, new_n, moved = sh.fix(raw(b"GLH1", q, 0.0625), raw(b"GLN1", n, 1.0))
  assert moved > 0 and new_h[24:28] == sh.MARK
  assert (np.frombuffer(new_n, np.uint8, offset=32).reshape(n.shape)[-1] == 77).all()  # floor normals untouched
  assert sh.fix(new_h, new_n) is None


def test_plain_maps_stay_plain(tmp_path):
  h = np.rint(stairs() / 0.0625).astype("<u2")
  files = {"height.bin": raw(b"GLH1", h, 0.0625), "normal.bin": raw(b"GLN1", np.full(h.shape + (3,), 77, np.uint8), 1.0)}
  for pack in (False, True):
    d = tmp_path / str(pack)
    d.mkdir()
    for n, b in files.items(): (d / n).write_bytes(packing.pack(b) if pack else b)
    assert "moved" in sh.area(str(d), False, None)
    assert ((d / "height.bin").read_bytes()[:4] == b"GLH1") != pack
    assert sh.area(str(d), False, None) == "smoothed before"


ROOT = os.path.join(packing.GAME, "pst_forever", "assets", "lighting")


@pytest.mark.skipif(not os.path.isfile(os.path.join(ROOT, "AR0400", "height.bin")), reason="no lighting pack")
def test_installed_ribs_have_no_stripes():
  """AR0400, the ribs above Ignus in the bug report: the foot line moved up to 23 px between two columns."""
  b = packing.unpack(open(os.path.join(ROOT, "AR0400", "height.bin"), "rb").read())
  q, _, unit = sh.read_map(b, b"GLH1", "<u2", 1)
  assert np.abs(np.diff(q[775, 140:198] * unit)).max() < 8


def test_every_installed_area_is_smoothed():
  if not os.path.isdir(ROOT): pytest.skip("no lighting pack")
  left = []
  for a in os.listdir(ROOT):
    p = os.path.join(ROOT, a, "height.bin")
    if not os.path.isfile(p): continue
    b = open(p, "rb").read()
    if (b if b[:4] == b"GLH1" else packing.unpack(b))[24:28] != sh.MARK: left.append(a)
  assert not left
