# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/make_heights.py without the model: a made-up area whose heights are known."""
import os, sys

import pytest

np = pytest.importorskip("numpy")
pytest.importorskip("cv2")
sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import make_heights as mh


def scene():
  """240x320 texels: floor, and a cone 100 px high whose foot is the floor."""
  y, x = np.mgrid[0:240, 0:320].astype(np.float32)
  h = np.clip(100 - 2 * np.hypot(x - 160, y - 120), 0, None).astype(np.float32)
  return y * 2, h, h == 0


def test_camera_normals_become_the_shaders():
  s, c = mh.SIN, mh.COS
  floor, wall = [0, -c, -s], [0, s, -c]  # up and toward the viewer, as the camera sees them
  got = mh.to_area(np.array([[floor, wall, [1, 0, 0]]], np.float32))[0]
  assert np.allclose(got, [[0, 0, 1], [0, 1, 0], [1, 0, 0]], atol=1e-5)


def test_scale_comes_back_from_the_floor():
  y, h, floor = scene()
  d = -y - h * mh.T1
  near = (d - 40) / -1.3  # an unknown scale and offset, nearer = larger
  a, c = mh.fit_floor(near, y, floor)
  assert abs(a + 1.3) < 1e-3
  assert np.allclose((-y - (a * near + c)) / mh.T1, h, atol=0.05)


def test_level_takes_a_slow_tilt_out():
  y, h, floor = scene()
  x = np.arange(320, dtype=np.float32)[None] * 2
  got = mh.level(h + 0.03 * x + 5, floor)
  assert np.abs(got[floor]).max() < 4
  assert abs(got.max() - 100) < 6


def test_gap_between_wall_polygons_is_no_floor():
  up = np.zeros((60, 60, 3), np.float32)
  up[..., 2] = 1
  floor = np.zeros((60, 60), bool)
  floor[30:] = True
  floor[10:12] = True  # the hairline that drew a line across the cone in AR0200
  got = mh.true_floor(floor, up)
  assert not got[:28].any() and got[35:].all()
  assert not mh.true_floor(floor, up[..., ::-1]).any()  # a wall is no floor


def test_tiles_cover_and_join_smoothly():
  for n in (900, 1000, 1002, 3840, 5120):
    s = mh.starts(n, 1000, 400)
    assert s[0] == 0 and s[-1] + 1000 >= n
    assert all(0 < b - a <= 600 for a, b in zip(s, s[1:]))
  w = mh.window(100, 100, False, True, True, True)
  assert w[0, 50] < 0.01 and w[99, 50] > 0.99


def test_tile_detail_adds_no_slope_and_nothing_at_a_jump():
  _, x = np.mgrid[0:200, 0:200].astype(np.float32)
  whole = np.where(x > 100, 150, 0).astype(np.float32)
  assert np.abs(mh.detailed(whole + 7, whole, 24)).max() < 1e-3
  shifted = np.where(x > 103, 150, 0).astype(np.float32)  # the same edge, 3 texels off
  assert np.abs(mh.detailed(shifted, whole, 24)[:, 99:105]).max() < 1


def test_floor_is_zero():
  _, h, floor = scene()
  n = np.zeros(h.shape + (3,), np.float32)
  n[..., 1] = 1
  got, normal = mh.ground(h, n, floor)
  assert got[floor].max() == 0 and abs(got.max() - 100) < 0.5
  assert np.allclose(np.linalg.norm(normal, axis=-1), 1, atol=1e-4)


def test_void_is_big_black_patches_only():
  rgb = np.full((200, 200, 3), 60, np.uint8)
  rgb[:, :80] = 3
  rgb[100:120, 150:170] = 0  # a dark doorway
  floor = np.zeros((200, 200), bool)
  floor[50:70, 20:40] = True  # black floor one can walk on
  rgb[20:90, 110:180] = 0  # a black wall top, 90 px up
  rgb[130:195, 120:180] = 0  # a black pit
  h = np.zeros((200, 200), np.float32)
  h[20:90, 110:180] = 90
  got = mh.void(rgb, floor, h)
  assert got[5, 5] and got[150, 40] and not got[110, 160] and not got[60, 30] and not got[:95, 90:].any() and got[160, 150]


def test_wrong_tilt_is_turned_back():
  n = np.zeros((50, 50, 3), np.float32)
  n[:] = [0.1, 0.5, 0.86]
  got = mh.unit(n) @ mh.tilt(mh.unit(n), np.ones((50, 50), bool)).T
  assert np.allclose(got[0, 0], [0, 0, 1], atol=1e-4)


def test_plane_fit_keeps_the_cameras_scale():
  y, h, floor = scene()
  x = np.arange(320, dtype=np.float32)[None] * 2
  d = -y - h * mh.T1
  near = -(d + 0.4 * y - 0.1 * x + 30) * mh.VIEW  # seen at a wrong angle
  a, c = mh.fit_plane(near, y, floor)
  assert np.allclose((-y - (a * near + c)) / mh.T1, h, atol=0.5)


def test_search_map_that_calls_the_void_walkable():
  dark = np.zeros((100, 100), bool)
  dark[:, :40] = True
  assert mh.useless_walkmap(np.ones((100, 100), bool), dark)
  assert not mh.useless_walkmap(~dark, dark)
  assert mh.useless_walkmap(np.zeros((100, 100), bool), dark)  # nothing walkable
  assert not mh.useless_walkmap(np.ones((100, 100), bool), np.zeros((100, 100), bool))  # an outdoor area
