# SPDX-License-Identifier: GPL-2.0-or-later
"""The eight heroes' bar faces (data/chargen/heroes/WMP*.BAM) behave as the companions' do: the idle is one still picture that
blinks, the head moves only in the other cycle. One fire is behind all of them, the head fills the picture."""
import inspect, os, re, sys  # noqa: F401  (before tools/re.py can shadow them)

import numpy as np
import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.append(os.path.join(ROOT, "tools", "sprite_depth"))
import sprite_depth as sd  # noqa: E402

HEROES = os.path.join(ROOT, "data", "chargen", "heroes")
CODES = ["AMZ", "ASN", "BRB", "DRU", "NEC", "PAL", "SOR", "WRL"]


def cycles(code):
  b = sd.decode_bam(open(os.path.join(HEROES, f"WMP{code}.BAM"), "rb").read())
  pal = np.asarray(b.palette)[:, :3].astype(int)
  return [[pal[b.frames[f].idx] for f in b.cycle_frames(c)] for c in range(len(b.cycles))]


def changed(a, b): return np.abs(a - b).max(-1) > 24


@pytest.mark.parametrize("code", CODES)
def test_idle_is_a_blink(code):
  c = cycles(code)
  assert [len(x) for x in c] == [3, 16, 3, 16, 3, 16, 1, 1, 1, 1]  # as WMPANN.BAM
  for idle, look in ((0, 1), (2, 3), (4, 5)):  # well, poisoned, hurt
    opened, shut, again = c[idle]
    assert opened.shape == (51, 65, 3) and (opened == again).all()
    d = changed(opened, shut)
    assert d.sum() <= 90, (idle, d.sum())  # the eyes, nothing else (a turning head changes hundreds)
    if idle == 0:  # poisoned and hurt they hang their heads: the eyes are in the shadow or out of sight
      rows = np.nonzero(d.any(1))[0]
      assert d.sum() >= 5 and rows[-1] - rows[0] <= 16, (d.sum(), rows)
    assert (c[look][0] == opened).all()  # the other idle starts from the same picture
    assert max(changed(opened, f).sum() for f in c[look]) > 300, look


@pytest.mark.parametrize("name", [k + c for k in ("WMP", "AMP") for c in CODES])
def test_no_shadow_colour_in_the_faces(name):
  # the engine draws palette entry 1 as see-through black, in the portraits too: the brightest skin and the shoulder came out as
  # black and grey blocks in the bottom bar (entry 0 is the key green, outside the small round face too)
  b = sd.decode_bam(open(os.path.join(HEROES, f"{name}.BAM"), "rb").read())
  assert not any((f.idx == 1).any() for f in b.frames), name


def test_one_fire_behind_all():
  corner = [cycles(c)[0][0][8:22, 50:64].mean((0, 1)) for c in CODES]  # right of every head
  for r, g, b in corner: assert r > 60 and r > 2 * g > 2 * b, corner
  assert np.ptp(corner, 0).max() < 30, corner


def test_dead_faces_look_like_torments():
  # measured on Torment's own six: 36 to 115 colours, grain (a pixel against its neighbours, share of the mean) .16 to .20, little colour
  for code in CODES:
    f = cycles(code)[9][0].astype(float)
    light = f @ [.3, .59, .11]
    around = (light[:-2, 1:-1] + light[2:, 1:-1] + light[1:-1, :-2] + light[1:-1, 2:]) / 4
    grain = np.abs(light[1:-1, 1:-1] - around).mean() / light.mean()
    assert .13 < grain < .21 and 30 < np.median(light) < 75, (code, grain, np.median(light))
    r, g, b = f[8:40, 52:64].mean((0, 1))  # the wall of skulls: dark blue-green
    assert max(r, g, b) < 90 and g > r, (code, r, g, b)


def test_fire_burns_in_the_long_idle_only():
  for code in CODES:  # as Ignus's: another fire in every picture of the long idle, a still one in the blink
    c = cycles(code)
    edge = [f[4:30, 58:65] for f in c[1]]
    assert min(changed(a, b).mean() for a, b in zip(edge, edge[1:])) > .1, code
    assert not changed(c[0][0][4:30, 58:65], c[0][1][4:30, 58:65]).any(), code


def test_stone_faces_are_stone():
  for code in CODES:
    f = cycles(code)[7][0].astype(float)
    light = f @ [.3, .59, .11]
    assert (f.max(-1) - f.min(-1)).mean() < 25, code  # no colour left
    assert 60 < np.median(light) < 115 and np.percentile(light, 10) < 50, code  # Torment's: 76 to 122, 15 to 33


def doll(name):
  """IVP*.MOS: a MOS V2 of one DXT5 page, as faces.py writes it -> RGB"""
  import io, struct, zlib
  from PIL import Image
  b = open(os.path.join(HEROES, f"{name}.MOS"), "rb").read()
  off = struct.unpack("<I", b[20:24])[0]
  page, x, y, w, h = struct.unpack("<5I", b[off:off + 20])
  p = zlib.decompress(open(os.path.join(HEROES, f"MOS{page:04d}.PVRZ"), "rb").read()[4:])
  ph, pw = struct.unpack("<2I", p[24:32])
  dds = b"DDS " + struct.pack("<7I", 124, 0x81007, ph, pw, len(p) - 52, 0, 0) + bytes(44) + \
      struct.pack("<2I4s5I", 32, 4, b"DXT5", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x1000, 0, 0, 0, 0)
  return np.asarray(Image.open(io.BytesIO(dds + p[52:])).convert("RGB"))[y:y + h, x:x + w].astype(float)


HERO = dict(zip(CODES, "ASBDNPCW"))


@pytest.mark.parametrize("code", CODES)
def test_paperdoll_stands_still_with_a_weapon(code):
  # the head and shoulders are where the fists' doll has them: a weapon held out to one side used to push the figure over
  for look in "LCP":
    fists = doll(f"IVP{HERO[code]}{look}F")[110:330, 200:500]
    for w in "ACDH":
      a = doll(f"IVP{HERO[code]}{look}{w}")[110:330]
      off = {dx: np.abs(a[:, 200 + dx:500 + dx] - fists).mean() for dx in range(-40, 41, 2)}
      dx = min(off, key=off.get)
      assert abs(dx) <= 6, (look, w, dx)  # 0 to 4 now; over 30 px for most heroes when centred on figure and weapon together


@pytest.mark.parametrize("code", CODES)
def test_paperdoll_is_as_soft_as_the_companions(code):
  # EE's party dolls are the 1999 figure blown up about 4 times; ours rendered sharp and sharpened read as a different game
  a = doll(f"IVP{HERO[code]}LF")[130:600, 250:450] @ [.3, .59, .11]
  lap = np.abs(4 * a[1:-1, 1:-1] - a[:-2, 1:-1] - a[2:, 1:-1] - a[1:-1, :-2] - a[1:-1, 2:]).mean()
  assert 6 < lap < 18, lap  # 11 to 13 now, 27 to 60 before
