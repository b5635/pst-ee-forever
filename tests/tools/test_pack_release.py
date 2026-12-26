# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/pack_release.py: what goes into the zips, that they unzip into the game folder, and the leftover check."""
import os
import sys
import zipfile

import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.append(os.path.join(ROOT, "tools"))
import pack_release as R  # noqa: E402
import packing  # noqa: E402


def put(root, name, data=b"x"):
  p = os.path.join(root, *name.split("/"))
  os.makedirs(os.path.dirname(p), exist_ok=True)
  with open(p, "wb") as f: f.write(data)


@pytest.fixture
def game(tmp_path, monkeypatch):
  monkeypatch.setattr(R.package, "hero_art", set)  # the heroes: test_hires_heroes.py
  g = str(tmp_path / "game")
  for f, m in packing.MAPS.items(): put(g, f"pst_forever/assets/lighting/AR0100/{f}", m + bytes(900))
  for f in ("lighting/AR0100/lights.txt", "lighting/arealights.tsv", "vfx/vfxauto.tsv", "vfx/vfxemit.txt", "vfx/vfxglow.tsv"):
    put(g, "pst_forever/assets/" + f)
  dep = b"SPD1" + bytes([1, 0, 0, 0, 0, 0, 0, 0, 32, 0, 0, 0, 32, 0, 0, 0, 32, 0, 0, 0]) + bytes(8)
  put(g, "pst_forever/assets/sprites/depth/CWLKHMMB.DEP", dep)
  put(g, "pst_forever/assets/sprites/body/CWLKIGYB.DEP", dep)  # the mod zip's
  put(g, "pst_forever/pst_forever.ini")
  put(g, "pst_forever/logs/old.bmp", bytes(50))
  return g


def test_lighting_takes_the_glow_tables_and_leaves_the_mods_own_files(game):
  assert sorted(R.lighting(game)) == sorted(
    ["pst_forever/assets/lighting/AR0100/" + f for f in ("ao.bin", "height.bin", "lights.txt", "normal.bin")]
    + ["pst_forever/assets/sprites/depth/CWLKHMMB.DEP", "pst_forever/assets/vfx/vfxauto.tsv", "pst_forever/assets/vfx/vfxemit.txt"])


def test_a_pack_is_zstd_stored_and_needs_all_its_files(game, tmp_path, monkeypatch):
  out = str(tmp_path / "out")
  with pytest.raises(RuntimeError, match="2280"): R.make_pack("lighting", "v1.2.3", out, game, lambda m: None)
  monkeypatch.setitem(R.PACKS, "lighting", (*R.PACKS["lighting"][:2], 7, *R.PACKS["lighting"][3:]))
  os.makedirs(out)
  with zipfile.ZipFile(R.make_pack("lighting", "v1.2.3", out, game, lambda m: None)) as z:
    i = z.getinfo("pst_forever/assets/lighting/AR0100/ao.bin")
    assert i.compress_type == zipfile.ZIP_STORED and packing.unpack(z.read(i)) == b"GLA1" + bytes(900)
    assert "v1.2.3" in z.read("pst_forever/README_lighting.txt").decode()
  t = R.upload_text("v1.2.3", out)
  assert "pst_forever-lighting-v1.2.3.zip" in t and "Nexus" in t


def test_leftovers_are_moved_and_the_settings_stay(game, tmp_path):
  out, away = str(tmp_path / "out"), str(tmp_path / "away")
  os.makedirs(out)
  with pytest.raises(SystemExit): R.leftovers(out, game)  # without every zip, real files would look left over
  have = [k for k in R.files_in(os.path.join(game, "pst_forever"), "pst_forever/", ("",)) if "/logs/" not in k and not k.endswith(".ini")]
  for n in range(len(R.ALL)):
    with zipfile.ZipFile(os.path.join(out, f"{n}.zip"), "w") as z:
      for k in have[n::len(R.ALL)]: z.writestr(k, b"")
  assert list(R.leftovers(out, game)) == ["pst_forever/logs/old.bmp"]
  R.check_install(out, game, away)
  assert os.path.exists(os.path.join(away, "pst_forever", "logs", "old.bmp")) and not R.leftovers(out, game)
  assert os.path.exists(os.path.join(game, "pst_forever", "pst_forever.ini"))


def test_the_version_is_the_newest_changelog_section():
  assert R.top_version().startswith("v0.")
