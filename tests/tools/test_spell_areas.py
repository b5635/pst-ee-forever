# SPDX-License-Identifier: GPL-2.0-or-later
"""docs/SPELL_AREAS.md and tools/spell_areas.py against the table in spell_area.h."""
import re
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
HEADER = (ROOT / "src/modules/spellarea/spell_area.h").read_text(encoding="utf-8")
DOC = (ROOT / "docs/SPELL_AREAS.md").read_text(encoding="utf-8")


def test_every_area_spell_is_in_the_doc():
    body = HEADER[HEADER.index("kAreas[] = {"):]
    body = body[:body.index("};")]
    spells = re.findall(r"SP(?:WI|PR|IN)\d{3}", body)
    assert len(spells) >= 39
    missing = [s for s in spells if f"| {s} " not in DOC]
    assert not missing, missing


def test_every_spell_and_item_projectile_is_known():
    if not Path(r"C:\GOG Games\Planescape Torment - Enhanced Edition\chitin.key").exists():
        pytest.skip("no game here")
    r = subprocess.run([sys.executable, "-I", str(ROOT / "tools/spell_areas.py"), "check"], capture_output=True, text=True)
    assert r.returncode == 0, r.stdout + r.stderr
