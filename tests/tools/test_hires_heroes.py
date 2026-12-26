# SPDX-License-Identifier: GPL-2.0-or-later
"""The HD files of the character maker's heroes: made from our own files, on pages of their own, and in the same zips as
everybody else's."""
import json, os, sys, zlib

import pytest

pytest.importorskip("numpy")
pytest.importorskip("scipy")
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path += [os.path.join(ROOT, "tools"), os.path.join(ROOT, "tools", "hires")]
import package as P  # noqa: E402
import pack_release as R  # noqa: E402
import portraits as T  # noqa: E402
import sprites as S  # noqa: E402
import heroes_to_repo as H  # noqa: E402


def test_every_hero_sprite_and_picture_is_upscaled():
  ours = P.hero_art()
  assert set(S.heroes()) == {n for n in ours if n[0] == "D"} and len(S.heroes()) == 680
  assert set(T.HEROES) == {n for n in ours if n[:3] in ("IVP", "STP", "WMP")} and len(T.HEROES) == 248
  assert not set(T.HEROES) & set(T.NAMES)
  assert set(S.heroes()) <= set(S.bams("hero", "")) and not set(S.bams("Nameless One", "")) & set(S.heroes())


def test_hero_clips_have_their_own_folder():
  assert S.clip_file("DWLKBLAB", 1) == os.path.join(S.HERO_WORK, "DWLKBLAB_01.npz")
  assert S.clip_file("DWLKNOFB", 1) == os.path.join(S.WORK, "DWLKNOFB_01.npz")


def test_pages_of_the_heroes_are_their_own():
  pages = {}
  for n in T.HEROES:
    for k in range(2 if n[:3] == "WMP" else 1): pages.setdefault(T.first_page(n) + k, []).append(n)
  assert min(pages) == 9200 and max(pages) == 9343 and len(pages) == 144
  assert max(pages) < 9400  # our own screens (MOS9400), the menu (9500), the companions (9600), the heroes' x1 (9700)
  for names in pages.values(): assert len({n[:4] for n in names}) == 1 and len(names) in (1, 15)  # 15 = one sheet portrait


def test_the_sheet_portraits_come_from_the_renders():
  from PIL import Image
  for h in "ABCDNPSW":
    assert Image.open(os.path.join(P.HEROES, "x1", f"STP{h}.png")).size == (150, 150)


def fake(game, people, heroes):
  base = os.path.join(game, "pst_forever", "assets", "hires")
  for d in ("portraits", "sprites"): os.makedirs(os.path.join(base, d))
  def put(d, f, b): open(os.path.join(base, d, f), "wb").write(b)
  for n in people + heroes:
    p = T.first_page(n)
    put("portraits", n + (".BAM" if n[:3] == "WMP" else ".MOS"),
        T.bam_v2({0: (p, 0, 0), 1: (p + 1, 0, 0)}, (195, 153), [[0, 1]]) if n[:3] == "WMP" else T.mos_v2((p, 4, 4), (600, 600)))
    for k in range(2 if n[:3] == "WMP" else 1): put("portraits", f"MOS{p + k:04d}.PVRZ", b"x")
  for n in ["DWLKNOFB"] + S.heroes(): put("sprites", n + ".HDS", b"HDS1\1\0\4\2" + n.encode())
  depth = os.path.join(game, "pst_forever", "assets", "sprites", "depth")
  os.makedirs(depth)
  for n in S.heroes(): open(os.path.join(depth, n + ".DEP"), "wb").write(b"SPD1" + n.encode())
  return base


def test_release_zips_have_the_heroes(tmp_path):
  g = str(tmp_path)
  base = fake(g, T.NAMES, T.HEROES)
  assert len(R.creatures(g)) == 1 + 680 and "pst_forever/assets/hires/sprites/DWLKBLAB.HDS" in R.creatures(g)
  got = R.portraits(g)
  assert len(got) == 38 + 46 + 248 + 144 and "pst_forever/assets/hires/portraits/MOS9343.PVRZ" in got
  os.remove(os.path.join(base, "sprites", "DWLKBLAB.HDS"))
  with pytest.raises(RuntimeError, match="DWLKBLAB"): R.creatures(g)


def test_a_pack_without_the_heroes_is_refused(tmp_path):
  fake(str(tmp_path), T.NAMES, T.HEROES[1:])
  with pytest.raises(SystemExit, match=T.HEROES[0]): R.portraits(str(tmp_path))


def test_the_repo_packs_get_the_heroes_and_keep_the_rest(tmp_path):
  base, repo = fake(str(tmp_path / "g"), T.NAMES, T.HEROES), str(tmp_path / "r")
  got = H.hero_files(str(tmp_path / "g"))
  assert {k: len(v) for k, v in got.items()} == {"hd-creatures": 680, "hd-portraits": 248 + 144, "lighting": 680}
  assert "pst_forever/assets/hires/sprites/DWLKNOFB.HDS" not in got["hd-creatures"]
  os.makedirs(os.path.join(repo, "manifests"))
  old = {"n": "pst_forever/assets/hires/sprites/DWLKNOFB.HDS", "c": 0, "t": [2026, 12, 9, 20, 21, 0], "x": 0, "s": 1, "crc": 5}
  man = os.path.join(repo, "manifests", "hd-creatures.json")
  json.dump({"pack": "hd-creatures", "zip": "z.zip", "source": "s", "count": 1, "entries": [old]}, open(man, "w"))
  assert H.add(repo, "hd-creatures", got["hd-creatures"], True) == 680 and not os.path.exists(os.path.join(repo, "packs"))
  assert H.add(repo, "hd-creatures", got["hd-creatures"]) == 680 and H.add(repo, "hd-creatures", got["hd-creatures"]) == 0
  m = json.load(open(man))
  assert m["entries"][0] == old and m["count"] == len(m["entries"]) == 681 and m["zip"] == "z.zip"
  for e in m["entries"][1:]:
    b = open(os.path.join(repo, "packs", "hd-creatures", *e["n"].split("/")), "rb").read()
    assert (e["s"], e["crc"], e["c"]) == (len(b), zlib.crc32(b), 0)


def test_heroes_without_depth_are_refused(tmp_path):
  fake(str(tmp_path), T.NAMES, T.HEROES)
  os.remove(os.path.join(str(tmp_path), "pst_forever", "assets", "sprites", "depth", "DWLKBLAB.DEP"))
  with pytest.raises(SystemExit, match="DWLKBLAB.DEP"): H.hero_files(str(tmp_path))
  with pytest.raises(RuntimeError, match="DWLKBLAB"): R.lighting(str(tmp_path))


def test_half_size_sprites_and_missing_pages_are_refused(tmp_path):
  base = fake(str(tmp_path), T.NAMES, T.HEROES)
  p = os.path.join(base, "sprites", "DWLKBLAB.HDS")
  open(p, "wb").write(b"HDS1\1\0\2\2")
  with pytest.raises(SystemExit, match="not x4.*DWLKBLAB"): H.hero_files(str(tmp_path))
  os.remove(os.path.join(base, "portraits", "MOS9200.PVRZ"))
  with pytest.raises(SystemExit, match="MOS9200"): H.hero_files(str(tmp_path))
