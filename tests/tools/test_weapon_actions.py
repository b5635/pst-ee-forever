# SPDX-License-Identifier: GPL-2.0-or-later
"""The files behind the weapon actions' table (src/modules/tbc/weapon_actions.h): every sound and every button picture it names
is in data/override, the sounds as recorded in sounds/, the pictures as the maneuvers' own."""
import re
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
TABLE = (ROOT / "src" / "modules" / "tbc" / "weapon_actions.h").read_text(encoding="utf-8")
OVERRIDE = ROOT / "data" / "override"
SOUNDS = {"PFSNDTRP": "trip", "PFSNDCLV": "cleave", "PFSNDCNC": "concussive_blow", "PFSNDFBL": "fireball", "PFSNDMAI": "maim",
          "PFSNDMTY": "mighty_strike", "PFSNDPUL": "pullback", "PFSNDSHT": "shoot", "PFSNDSUN": "sunder"}
ICONS = re.findall(r'"(PFW[A-Z]{4,5})"', TABLE)


def test_the_table_and_this_test_name_the_same_sounds():
  assert set(re.findall(r'"(PFSND[A-Z]{3})"', TABLE)) == set(SOUNDS)
  assert len(ICONS) == len(set(ICONS)) == 13


@pytest.mark.parametrize("res,name", sorted(SOUNDS.items()))
def test_sound(res, name):
  data = (OVERRIDE / f"{res}.WAV").read_bytes()
  assert data[:4] == b"OggS"  # Ogg behind a .WAV name, as the game keeps its own
  assert data == (ROOT / "sounds" / f"{name}.ogg").read_bytes(), f"copy sounds/{name}.ogg to data/override/{res}.WAV"


@pytest.mark.parametrize("res", ICONS)
def test_icon(res):
  data, trip = (OVERRIDE / f"{res}.BAM").read_bytes(), (OVERRIDE / "PFTRIP.BAM").read_bytes()
  assert data[:12] == trip[:12] and data[24:28] == trip[24:28], f"{res}: another number of frames or another size than PFTRIP"


def test_the_scenarios_expect_each_actions_sounds():
  """S192 and S192d fail when a sound does not play: their list (lib.lua S.actSounds) is the table's start, loose and land."""
  names = dict(re.findall(r'(kSound\w+) = "(\w+)"', TABLE))
  rows = re.findall(r'\{WeaponAct::\w+, "(\w+)", [\w:]+, [\w:]+, "\w+", ([^,]+), ([^,]+), ([^,]+),', TABLE)
  want = {r[0]: [names.get(x, x.strip('"')) for x in r[1:]] for r in rows}
  lib = (ROOT / "tests" / "ingame" / "scenarios" / "lib.lua").read_text(encoding="utf-8")
  got = {m[0]: list(m[1:]) for m in re.findall(r"(\w+) = \{'(\w*)', '(\w*)', '(\w*)'\}", lib)}
  assert len(want) == 13 and got == want
