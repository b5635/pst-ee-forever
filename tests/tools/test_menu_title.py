# SPDX-License-Identifier: GPL-2.0-or-later
"""Main menu title (tools/make_menu_title.py): the shipped STARTBG.MOS covers the picture once and changes only the title."""
import os, struct, sys

import pytest

np = pytest.importorskip("numpy")
pytest.importorskip("scipy")

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import make_menu_title as T  # noqa: E402

mos = T.mos
game = pytest.mark.skipif(not os.path.exists(os.path.join(mos.ieres.GAME, "chitin.key")), reason="no game")


def shipped():
  with open(os.path.join(T.OUT, "STARTBG.MOS"), "rb") as f: b = f.read()
  w, h, n, off = struct.unpack_from("<4I", b, 8)
  assert b[:8] == b"MOS V2  " and len(b) == off + n * 28
  return (w, h), [struct.unpack_from("<7I", b, off + i * 28) for i in range(n)]


def test_cut_leaves_the_rest_in_place():
  got = T.cut([(5, 10, 20, 100, 80, 200, 300)], (220, 310, 260, 340))
  assert got == [(5, 10, 20, 100, 10, 200, 300), (5, 10, 60, 100, 40, 200, 340), (5, 10, 30, 20, 30, 200, 310), (5, 70, 30, 40, 30, 260, 310)]


def test_every_pixel_once():
  size, blocks = shipped()
  assert size == (3840, 2160)
  n = np.zeros(size[::-1], np.uint8)
  for _, _, _, w, h, x, y in blocks: n[y:y + h, x:x + w] += 1
  assert n.min() == 1 and n.max() == 1
  x0, y0, x1, y1 = T.RECT
  assert [b for b in blocks if b[0] == T.PAGE] == [(T.PAGE, T.PAD, T.PAD, x1 - x0, y1 - y0, x0, y0)]


@game
def test_only_the_title_changes():
  size, blocks = shipped()
  with open(os.path.join(T.OUT, f"MOS{T.PAGE}.PVRZ"), "rb") as f: mos._pages[T.PAGE] = mos.ie.decode_pvrz(f.read())
  raw = b"".join(struct.pack("<7I", *b) for b in blocks)
  new = np.asarray(mos.blocks(raw, 0, len(blocks), size)).astype(int)[..., :3]
  old = np.asarray(mos.mos("STARTBG")).astype(int)[..., :3]
  d = np.abs(new - old).max(-1)
  x0, y0, x1, y1 = T.RECT
  assert (d[y0:y1, x0:x1] > 60).mean() > 0.15  # the letters are there
  d[y0:y1, x0:x1] = 0
  assert d.max() == 0
  # no step where our page meets the game's
  assert np.abs(new[y0, x0:x1] - old[y0, x0:x1]).mean() < 4 and np.abs(new[y0:y1, x1 - 1] - old[y0:y1, x1 - 1]).mean() < 4
