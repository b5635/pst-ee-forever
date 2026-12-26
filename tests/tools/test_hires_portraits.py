# SPDX-License-Identifier: GPL-2.0-or-later
"""HD portraits (tools/hires/portraits.py): file formats, page numbers, what is upscaled. Comfy client: a restarted server."""
import os, struct, sys, zlib

import pytest

np = pytest.importorskip("numpy")
pytest.importorskip("scipy")
from PIL import Image

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "hires"))
import mos  # noqa: E402
import package as P  # noqa: E402
import portraits as T  # noqa: E402
import upscale as U  # noqa: E402

game = pytest.mark.skipif(not os.path.exists(os.path.join(mos.ieres.GAME, "chitin.key")), reason="no game")


def test_pages_and_bam_v2_round_trip():
  ims = [Image.new("RGBA", (195, 153), (i * 40, 80, 200, 255)) for i in range(3)]
  pg = T.Pages(9700)
  at = dict(zip([4, 7, 9], pg.put(ims)))
  assert [f for f, _ in pg.files] == ["MOS9700.PVRZ"] and pg.n == 9701
  page = mos.ie.decode_pvrz(pg.files[0][1])
  for i, (n, x, y) in zip((0, 1, 2), at.values()):
    assert n == 9700
    got = np.asarray(page)[y + 70, x + 90]
    assert np.abs(got.astype(int) - (i * 40, 80, 200, 255)).max() <= 8
  b = T.bam_v2(at, (195, 153), [[4, 7, 4], [9]])
  nf, nc, nb, of, oc, ob = struct.unpack_from("<6I", b, 8)
  assert (nf, nc, nb) == (4, 2, 3)  # the cycle 4 7 4 has three entries of its own
  fr = [struct.unpack_from("<HHhhHH", b, of + i * 12) for i in range(nf)]
  assert fr[0] == (195, 153, 1, 1, 0, 1) and [f[4] for f in fr] == [0, 1, 0, 2]
  assert [struct.unpack_from("<HH", b, oc + i * 4) for i in range(nc)] == [(3, 0), (1, 3)]
  assert struct.unpack_from("<7I", b, ob + 56) == (9700, *at[9][1:], 195, 153, 0, 0) and len(b) == ob + 84


def test_mos_v2():
  assert T.mos_v2((9600, 4, 4), (600, 600)) == b"MOS V2  " + struct.pack("<4I7I", 600, 600, 1, 24, 9600, 4, 4, 600, 600, 0, 0)


def test_package_takes_the_named_pages(tmp_path, monkeypatch):
  monkeypatch.setattr(P, "hero_pictures", set)  # test_hires_heroes.py has them
  pics = {n: T.mos_v2((9600 + i, 4, 4), (600, 600)) for i, n in enumerate(T.NAMES[:30])}
  pics.update({n: T.bam_v2({0: (9700, 0, 0), 1: (9701, 0, 0)}, (195, 153), [[0, 1]]) for n in T.NAMES[30:]})
  for n, b in pics.items(): (tmp_path / (n + (".MOS" if b[:3] == b"MOS" else ".BAM"))).write_bytes(b)
  for p in [*range(9600, 9630), 9700, 9701]: (tmp_path / f"MOS{p}.PVRZ").write_bytes(b"x")
  assert len(P.portrait_files(str(tmp_path))) == 38 + 32
  (tmp_path / "MOS9701.PVRZ").unlink()
  with pytest.raises(SystemExit, match="MOS9701"): P.portrait_files(str(tmp_path))


def test_page_numbers_clear_of_the_game():
  assert T.FIRST_PAGE + 2 * len(T.NAMES) <= 10000 and len(T.NAMES) == 38


@game
def test_faces_every_frame_once():
  _, cyc = T.face_frames("WMPANN")
  assert [len(c) for c in cyc] == [3, 16, 3, 16, 3, 16, 1, 1, 1, 1]
  ids = [i for c in T.face_clips(cyc) for i in c]
  assert len(ids) == len(set(ids)) and set(ids) == {i for c in cyc for i in c}


@game
def test_doll_figure_found():
  _, d, m, score = T.doll("IVPMRT")
  assert d == pytest.approx(4.05, abs=0.06) and score > 0.9
  assert 0.01 < m.mean() < 0.04  # Morte is small, and nothing of the rim counts as figure
  _, d, m, _ = T.doll("IVPNOH")
  assert d == pytest.approx(5.03, abs=0.06) and 0.15 < m.mean() < 0.23


def test_host_root():
  assert U.host_root("http://127.0.0.1:8188") == U.LOCAL_ROOT
  assert U.host_root("http://192.168.1.17:8188") == r"\\192.168.1.17\helper"


def test_job_lost_when_the_server_was_restarted(monkeypatch):
  """A restarted ComfyUI knows neither the job's history nor its place in the queue: that is a lost server, not a 2 h wait."""
  c = U.Comfy.__new__(U.Comfy)
  c.server, c.client, calls = "http://x:1", "c", []

  class R:
    def __enter__(self): return self
    def __exit__(self, *_): pass
    def read(self): return b'{"prompt_id": "p1"}'
  monkeypatch.setattr(U.urllib.request, "urlopen", lambda *a, **k: R())
  monkeypatch.setattr(U.time, "sleep", lambda s: None)

  def get(path):
    calls.append(path)
    if path == "/queue": return {"queue_running": [[0, "p1"]] if len(calls) < 5 else [], "queue_pending": []}
    return {}
  c.get = get
  with pytest.raises(ConnectionResetError) as e: c.run({})
  assert U.lost_server(e.value) and len(calls) >= 8
