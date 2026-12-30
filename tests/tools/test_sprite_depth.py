# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/sprite_depth: BAM decode, the SPD1 file, the dome. No GPU needed; the decode test needs the game."""
import os, struct, sys, zlib

import numpy as np
import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.append(os.path.join(ROOT, "tools", "sprite_depth"))
import sprite_depth as sd  # noqa: E402

needs_game = pytest.mark.skipif(not os.path.exists(os.path.join(sd.GAME, "chitin.key")), reason="game not installed")


@needs_game
def test_decode_known_bam():
  # Abishai walk: 144 frame entries, 9 cycles (directions) of 16, first frame 70x92 centre (27, 79)
  bam, raw = sd.load_bam("CWLKABSB")
  assert len(raw) == 485285 and raw[:8] == b"BAM V1  "
  assert len(bam.frames) == 144
  assert bam.cycles == [(16, i * 16) for i in range(9)]
  f = bam.frames[0]
  assert (f.w, f.h, f.cx, f.cy) == (70, 92, 27, 79)
  assert f.idx.shape == (92, 70)
  assert int((f.idx == 0).sum()) == 3697
  assert bam.lookup[:3] == [112, 113, 114]
  assert tuple(bam.palette[0]) == (0, 255, 0)  # the transparent green


@needs_game
def test_character_list():
  names = sd.read_list()
  assert len(names) == 1154 and len(set(names)) == len(names)
  for n in ("CWLKABSB", "DWLKNOAB", "DAT1BAUB", "DVHSTDB", "IGHEAD", "POSMAIN"):
    assert n in names
  for n in ("POSSHAD", "GEARS1", "CWLKNOFB"):
    assert n not in names


def frame(idx, cx=0, cy=0):
  idx = np.asarray(idx, np.uint8)
  return sd.Frame(idx.shape[1], idx.shape[0], cx, cy, idx)


def disc(n=41, rad=15, inner=9):
  yy, xx = np.mgrid[:n, :n] - n // 2
  rr = np.hypot(xx, yy)
  return np.where(rr <= rad, inner, 0).astype(np.uint8), rr


def test_synthetic_disc_is_a_dome():
  idx, rr = disc()
  bam = sd.Bam([frame(idx)], [(1, 0)], [0], np.zeros((256, 3), np.uint8))
  h = sd.bam_heights(bam, None).heights[0]
  c = idx.shape[0] // 2
  inside = idx > 1
  assert h[c, c] == h.max() and h[c, c] > 10  # centre highest (r = 14: the disc's own radius minus the edge ring)
  edge = inside & (rr > 14.5)
  assert edge.any() and np.all(h[edge] == 0)  # outermost ring 0
  assert np.all(h[~inside] == 0)
  # monotone toward the centre along a ray
  ray = h[c, c:c + 16]
  assert np.all(np.diff(ray) <= 1e-5)


def test_dome_formula():
  d = np.array([0, 2.5, 5, 10, 20], np.float32)
  np.testing.assert_allclose(sd.dome(d, 10), [0, 10 * np.sqrt(1 - 0.75 ** 2), 10 * np.sqrt(0.75), 10, 10], rtol=1e-6)


def test_transparent_and_shadow_pixels_are_zero():
  idx, _ = disc()
  idx = idx.copy()
  idx[18:23, 18:23] = 1      # shadow spot inside the body
  idx[35:39, 5:30] = 1       # ground shadow outside it
  f = frame(idx)
  bam = sd.Bam([f], [(1, 0)], [0], np.zeros((256, 3), np.uint8))
  h = sd.bam_heights(bam, None).heights[0]
  assert np.all(h[idx == 0] == 0) and np.all(h[idx == 1] == 0)
  # the inner shadow spot does not dent the dome around it: its neighbours stay near the top
  assert h[17, 20] > 0.9 * h.max()
  # and through the file
  blob = sd.encode_dep([f], [h], bam.cycles, bam.lookup, 1, 2)
  back = sd.decode_dep(blob).heights[0]
  assert np.all(back[idx <= 1] == 0)


def test_fit_to_dome_recovers_scale():
  idx, _ = disc()
  m = sd.surface_mask(idx)
  dm = sd.dome(sd.edge_distance(m), 14.0)
  p = dm * 0.01 + 3.0  # model disparity with another scale and offset
  np.testing.assert_allclose(sd.fit_to_dome(p, dm, m)[m], dm[m], atol=1e-3)


@pytest.mark.parametrize("u16", [True, False])
def test_file_round_trip(u16):
  rng = np.random.default_rng(1)
  frames = [frame(rng.integers(0, 6, (7, 5)), 3, -2), frame(np.zeros((4, 9))), frame(np.zeros((0, 0)))]
  hs = [np.where(frames[0].idx > 1, rng.random((7, 5)) * 20, 0).astype(np.float32),
        np.zeros((4, 9), np.float32), np.zeros((0, 0), np.float32)]
  cycles, lookup = [(2, 0), (1, 2)], [0, 1, 1]
  blob = sd.encode_dep(frames, hs, cycles, lookup, 0xDEADBEEF, 0x1234, u16)
  assert blob[:4] == b"SPD1" and struct.unpack_from("<H", blob, 4)[0] == 1
  assert sd.HDR.size == 32 and sd.FRM.size == 20
  d = sd.decode_dep(blob)
  assert (d.u16, d.bam_crc, d.params, d.cycles, d.lookup) == (u16, 0xDEADBEEF, 0x1234, cycles, lookup)
  assert [fr[:4] for fr in d.frames] == [(5, 7, 3, -2), (9, 4, 0, 0), (0, 0, 0, 0)]
  step = hs[0].max() / (65535 if u16 else 255)
  np.testing.assert_allclose(d.heights[0], hs[0], atol=step / 2 + 1e-6)
  assert np.all(d.heights[0][hs[0] == 0] == 0)
  assert d.heights[1].shape == (4, 9) and not d.heights[1].any()


def test_flicker_counts_only_static_pixels():
  a = frame(np.full((4, 4), 5))
  b = frame(np.full((4, 4), 5))
  b.idx[0, 0] = 6  # one pixel changed colour: excluded from the static metric
  ha = np.ones((4, 4), np.float32)
  hb = np.ones((4, 4), np.float32) * 2
  hb[0, 0] = 100
  s, n = sd.flicker([ha, hb], [a.idx > 1, b.idx > 1], [a, b], [0, 1], static=True)
  assert n == 1 and s == pytest.approx(1.0)
  s, n = sd.flicker([ha, hb], [a.idx > 1, b.idx > 1], [a, b], [0, 1], static=False)
  assert s == pytest.approx((15 * 1 + 99) / 16)


@needs_game
def test_shadows_off_entry_1():
  # data/bamshadow.tsv is what the tool finds; after load_bam the shadow is entry 1 as in every other creature.
  rows = sd.read_shadows()
  mods = {l.split()[0] for l in sd.mod_shadows().splitlines() if l.strip() and l[0] != "#"}
  assert len(set(rows) - mods) == 59
  assert rows["CWLKABSB"] == (250, 2) and rows["CWLKMDRB"] == (255, 0) and rows["CWLKTRZB"] == (0, 222)
  raw = {n: sd.decode_bam(sd.read_res(n, "BAM")) for n in ("CWLKABSB", "CSTDEBBB", "CWLKMDRB", "CWLKTRZB")}
  for n, b in raw.items():
    assert sd.find_shadow(n, b) == rows[n]
  count = lambda b, i: sum(int((f.idx == i).sum()) for f in b.frames)
  assert count(raw["CWLKABSB"], 250) == 79344 and count(raw["CWLKABSB"], 1) == 58
  b, _ = sd.load_bam("CWLKABSB")
  assert count(b, 1) == 79344 and count(b, 250) == 0  # the green one's walk has 79391
  assert count(sd.load_bam("CWLKTRZB")[0], 1) == 0


def test_mod_shadows_are_in_the_table():
  # bamshadow.tsv ends with data/bamshadow_mods.tsv as is (write_shadows copies it): the game reads only the one file
  text = open(sd.SHADOW_FILE, encoding="utf-8").read()
  mods = sd.mod_shadows()
  assert mods and text.endswith(mods)
  rows = [l.split("\t") for l in mods.splitlines() if l.strip() and l[0] != "#"]
  assert rows and all(len(r) == 3 and len(r[0]) <= 8 and 1 < int(r[1]) < 256 and r[2] == "0" for r in rows)


def test_shadow_between_the_legs_is_not_body():
  sys.path.append(os.path.join(ROOT, "tools", "hires"))
  try: import sprites
  except ImportError: pytest.skip("needs Pillow")
  a = np.zeros((30, 20), np.uint8)
  a[2:28, 4:16] = 9
  a[18:25, 8:12] = 1   # floor shadow between the legs
  a[22:28, 16:20] = 1  # and outside
  a[8, 9] = 1          # a dark spot on the chest
  m = sprites.body(a)
  assert not m[18:25, 8:12].any() and not m[22:28, 16:20].any() and m[8, 9] and m[10, 10]
  assert sd.body_mask(a)[20, 9]  # the depth files still fill it


def test_red_body_leaves_the_flames_brown_rims_out():
  pal = np.zeros((256, 3), np.uint8)
  pal[2], pal[3], pal[4] = (255, 176, 0), (84, 0, 0), (79, 46, 0)  # fire, MFIE's body, a brown rim
  a = np.zeros((40, 30), np.uint8)
  a[2:38, 2:28] = 4
  a[5:35, 5:25] = 2
  a[10:30, 12:18] = 3
  want = np.zeros(a.shape, bool)
  want[10:30, 12:18] = True
  assert (sd.flameless_body(a, pal, True) == want).all()
  assert sd.flameless_body(a, pal).sum() > 2 * want.sum()  # as Ignus: the rim counted as body


def test_fire_elemental_bodies():
  # data/shadowbody has both of Encounters' fire elementals: 13 BAMs of MFIE, 24 of MELF.
  names = [f[:-4] for f in os.listdir(sd.BODY_DIR) if sd.MOD_BURNING.search(f[:-4])]
  assert sum(n.startswith("MFIEG") for n in names) == 13 and sum(n.startswith("MELF") for n in names) == 24
  if not os.path.exists(os.path.join(sd.GAME, "override", "MFIEG1.BAM")):
    pytest.skip("Planescape Torment: Encounters is not installed")
  for n in ("MFIEG1", "MELFWK"):
    bam, raw = sd.load_bam(n)
    d = sd.decode_dep(open(os.path.join(sd.BODY_DIR, n + ".DEP"), "rb").read())
    assert d.bam_crc == sd.zlib.crc32(raw) and d.lookup == bam.lookup
    share = [(h > 0).sum() / (f.idx > 1).sum() for f, h in zip(bam.frames, d.heights) if f.w > 12]
    assert (0.02 < np.median(share) < 0.35) if n == "MFIEG1" else min(share) >= 0.999
    for f, h, m in zip(bam.frames, d.heights, sd.body_masks(n, bam)):
      assert ((h > 0) == m).all()


def test_fire_goes_out_as_they_fall():
  rows = {}
  for line in open(sd.FIRE_FILE, encoding="utf-8"):
    if line[0] != "#":
      name, c, vals = line.rstrip("\n").split("\t")
      rows[name, int(c)] = [int(v) for v in vals.split()]
  assert all(0 <= v <= 100 for r in rows.values() for v in r)
  for c in range(5):
    assert rows["CDFBIGYB", c][0] == 100 and rows["CDFBIGYB", c][-1] == 0  # Ignus falls
    assert rows["CGUPIGYB", c][0] == 0 and rows["CGUPIGYB", c][-1] == 100  # and gets up
    assert rows["MELFDE", c][0] >= 90 and rows["MELFDE", c][-1] < 20 and max(rows["MELFTW", c]) < 20
  assert not [k for k in rows if k[0] in ("CSTDIGYB", "CWLKIGYB", "MFIEG1", "MFIEG11", "MELFSD", "MELFWK")]
  if os.path.exists(os.path.join(sd.GAME, "chitin.key")):
    assert [r for c, r in sd.fire_rows("CDFBIGYB", sd.load_bam("CDFBIGYB")[0])] == [rows["CDFBIGYB", c] for c in range(5)]


def test_flameless_body():
  pal = np.zeros((256, 3), np.uint8)
  pal[2], pal[3], pal[4] = (255, 214, 8), (123, 90, 33), (115, 41, 8)  # fire, skin, a dark flame tip
  assert list(np.where(sd.flame_entries(pal))[0]) == [2]
  a = np.zeros((40, 30), np.uint8)
  a[4:36, 4:26] = 2
  a[10:32, 11:19] = 3  # the body
  a[15, 14] = 2        # an ember on it
  a[4:6, 4:7] = 4      # a tip at the edge of the fire
  m = sd.flameless_body(a, pal)
  want = np.zeros_like(m)
  want[10:32, 11:19] = True
  assert (m == want).all()
  a[a == 2] = 0  # burnt out: everything left is body
  assert (sd.flameless_body(a, pal) == (a > 1)).all()


@needs_game
def test_ignus_bodies_are_up_to_date():
  # data/shadowbody is what the tool writes: every Ignus BAM, same frames, the body well inside the fire.
  names = [n for n in sd.read_list() if sd.BURNING.search(n)]
  shipped = sorted(os.listdir(sd.BODY_DIR))
  assert len(names) == 17 and [f for f in shipped if not sd.MOD_BURNING.search(f[:-4])] == sorted(n + ".DEP" for n in names)
  for n in names:
    bam, raw = sd.load_bam(n)
    blob = open(os.path.join(sd.BODY_DIR, n + ".DEP"), "rb").read()
    d = sd.decode_dep(blob)
    assert d.bam_crc == sd.zlib.crc32(raw) and d.lookup == bam.lookup
    assert [f[:4] for f in d.frames] == [(f.w, f.h, f.cx, f.cy) for f in bam.frames]
    for f, h in zip(bam.frames, d.heights):
      assert ((h > 0) == sd.flameless_body(f.idx, bam.palette)).all()
      assert (h > 0).sum() > 150  # never an empty shadow
    if n == "CSTDIGYB":
      share = np.mean([(h > 0).sum() / (f.idx > 1).sum() for f, h in zip(bam.frames, d.heights)])
      assert 0.2 < share < 0.5
