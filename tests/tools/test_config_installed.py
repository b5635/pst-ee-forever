# SPDX-License-Identifier: GPL-2.0-or-later
"""The options window sees downloads that were unzipped after its first run. It kept its first answer until Torment.exe
changed, so installing the mod, opening the window and then adding the HD packs left "not installed" notes for good."""
import os
import subprocess

import pytest

EXE = os.path.join(os.path.dirname(__file__), "..", "..", "build", "Release", "pst_forever_config.exe")
pytestmark = pytest.mark.skipif(not os.path.exists(EXE), reason="not built")


def installed(game):
  r = subprocess.run([EXE, "--game", str(game), "--installed"], capture_output=True, text=True, timeout=60)
  assert r.returncode == 0, r.stdout
  line = next(x for x in r.stdout.splitlines() if "installed:" in x)
  return {k: int(v) for k, v in (p.split("=") for p in line.split("installed:")[1].split())}


def test_downloads_added_after_the_first_run(tmp_path):
  (tmp_path / "Torment.exe").write_bytes(b"MZ")
  assert set(installed(tmp_path).values()) == {0}
  a = tmp_path / "pst_forever" / "assets"
  for f in ("hires/AR0200.TIS", "hires/sprites/DWLKHLMB.HDS", "hires/effects/SPMAGMIS.HDS", "hires/anims/AR0202F1.HDS",
            "hires/portraits/WMPTNO.BAM", "lighting/AR0200/lights.txt", "../../override/VT100.WAV"):
    p = a / f
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_bytes(b"x")
  assert installed(tmp_path) == {k: 1 for k in ("areas", "creatures", "effects", "animations", "portraits", "lighting", "voices")}
  (a / "hires" / "sprites" / "DWLKHLMB.HDS").unlink()  # and taken out again
  assert installed(tmp_path)["creatures"] == 0


def test_the_mods_own_hd_effects_are_not_the_download(tmp_path):
  (tmp_path / "Torment.exe").write_bytes(b"MZ")
  fx = tmp_path / "pst_forever" / "assets" / "hires" / "effects"
  fx.mkdir(parents=True)
  for name in os.listdir(os.path.join(os.path.dirname(__file__), "..", "..", "data", "hires", "effects")):
    (fx / name).write_bytes(b"x")
  assert installed(tmp_path)["effects"] == 0
  (fx / "SPMAGMIS.HDS").write_bytes(b"x")
  assert installed(tmp_path)["effects"] == 1
