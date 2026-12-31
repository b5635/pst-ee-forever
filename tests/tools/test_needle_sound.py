# SPDX-License-Identifier: GPL-2.0-or-later
"""[sound] needle_sound: data/needle = the game's NEEDLE.ITM plus opcode 174, and the sound it names (tools/make_needle.py)."""
import importlib.util
import struct
from pathlib import Path

import needs

ROOT = Path(__file__).resolve().parents[2]
DIR = ROOT / "data" / "needle"


def tool(name):
  spec = importlib.util.spec_from_file_location("pstf_" + name, ROOT / "tools" / (name + ".py"))
  m = importlib.util.module_from_spec(spec)
  spec.loader.exec_module(m)
  return m


def test_the_item_heals_as_before_and_plays_the_sound():
  d = (DIR / "NEEDLE.ITM").read_bytes()
  assert len(d) == 314 and d[:8] == b"ITM V1  "
  ability, n, effects = struct.unpack_from("<IHI", d, 0x64)
  assert (ability, n, effects) == (114, 1, 170)
  assert struct.unpack_from("<HH", d, ability + 0x1e) == (2, 1)
  heal, sound = d[effects + 0x30:effects + 0x60], d[effects + 0x60:]
  assert struct.unpack_from("<HBBi", heal) == (17, 2, 0, 6)
  assert struct.unpack_from("<HBBiiBBIBB8s", sound) == (174, 2, 0, 0, 0, 3, 0, 1, 100, 0, b"PFNEEDLE")
  assert (DIR / "PFNEEDLE.WAV").read_bytes() == (ROOT / "sounds" / "needle_thread.ogg").read_bytes()


@needs.game
def test_nothing_else_differs_from_the_games_item():
  ieres = tool("ieres")
  own = ieres.from_bif(*ieres.load_key()[("NEEDLE", "ITM")])
  assert tool("make_needle").with_sound(own) == (DIR / "NEEDLE.ITM").read_bytes()


def test_only_the_folder_that_follows_the_switch_has_them():
  assert not (ROOT / "data" / "override" / "NEEDLE.ITM").exists(), "in override it would be always on"
  dll = (ROOT / "src/modules/sound/needle_sound.cpp").read_text(encoding="utf-8")
  assert '"install:/pst_forever/assets/needle"' in dll
  for f, text in (("tools/deploy.ps1", "'data\\needle\\*'"), ("tools/package.ps1", "Put 'data\\needle\\*' 'pst_forever\\assets\\needle'"),
                  ("tools/linux/deploy.sh", 'to pst_forever/assets/needle "$d"/needle/*')):
    assert text in (ROOT / f).read_text(encoding="utf-8"), f
