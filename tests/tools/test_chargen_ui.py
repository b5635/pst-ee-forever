# SPDX-License-Identifier: GPL-2.0-or-later
"""The character maker's backgrounds (tools/make_chargen_ui.py) and the menus drawn on them (chargen_screens.h) have the same sizes."""
import ast
import re
import struct
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import needs  # noqa: E402


def test_menu_sizes_equal_the_art():
    tool = (ROOT / "tools/make_chargen_ui.py").read_text(encoding="utf-8")
    art = {n: ast.literal_eval(f"({w}, {h})") for n, w, h in re.findall(r'"(PFCG\w+)": \(\((\d+), (\d+)\)', tool)}
    menus = (ROOT / "src/modules/chargen/chargen_screens.h").read_text(encoding="utf-8")
    found = re.findall(r'Menu\("PSTF_C\w+", (\d+), (\d+), \d+, "(PFCG\w+)"\)', menus)
    used = {n: (int(w), int(h)) for w, h, n in found}
    assert len(art) == 5
    assert used == art


@needs.game
def test_thief_points_are_the_games():
    """A thief made at kStartLevel has what THIEFSKL.2DA gives: START_POINTS, then LEVEL_POINTS for each level after the first."""
    sys.path.insert(0, str(ROOT / "tools"))
    import ieres
    table = ieres.read("THIEFSKL", "2DA")
    if not table:
        pytest.skip("no game installed")
    start, level = next(map(int, ln.split()[1:3]) for ln in table.decode("latin-1").splitlines() if ln.split()[:1] == ["THIEF"])
    rules = (ROOT / "src/modules/chargen/chargen_rules.h").read_text(encoding="utf-8")
    made_at = int(re.search(r"kStartLevel = (\d+)", rules).group(1))
    per = int(re.search(r"kThiefPoints = (\d+) \* \(kStartLevel - 1\)", rules).group(1))
    assert per * (made_at - 1) == start + level * (made_at - 1) == 40


def test_every_picture_is_there():
    ui = ROOT / "data/chargen/ui"
    menus = (ROOT / "src/modules/chargen/chargen_screens.h").read_text(encoding="utf-8")
    have = {p.stem for p in ui.iterdir()}
    assert set(re.findall(r'"(PFCG\w+)"', menus)) | set(re.findall(r"bam (PFCG\w+)", menus)) <= have
    assert sum(1 for p in ui.iterdir() if p.suffix == ".PVRZ") == 5


TLK = Path(r"C:\GOG Games\Planescape Torment - Enhanced Edition\lang\en_US\dialog.tlk")


@pytest.mark.skipif(not TLK.exists(), reason="no game here")
def test_the_games_lines_say_what_the_screens_change():
    d = TLK.read_bytes()
    base = struct.unpack_from("<I", d, 14)[0]

    def line(n):
        at, size = struct.unpack_from("<II", d, 18 + 26 * n + 18)
        text = d[base + at:base + at + size].decode("utf-8")
        for token, word in (("<PRO_HESHE>", "he"), ("<PRO_HISHER>", "his"), ("<PRO_HIMHER>", "him")):
            text = text.replace(token, word)
        return text

    # the screens show our own text for these (cg.intro, cg.about_*), because the game's lines say this
    assert "Gender" in line(68771) and "consequences" in line(68750) and "Nameless One" in line(18491)
    # an alignment's line starts with its name in a paragraph of its own, which the screen leaves out
    for n in (33657, 33927, 33928, 33929, 33948, 33949, 33950, 33951, 33952):
        name, rest = re.split(r"\s*\n\s*\n", line(n).lstrip(), maxsplit=1)
        assert len(name.encode("utf-8")) <= 40 and rest
    for n, start in zip((18489, 18487, 18491, 18488, 18490, 1903), ("STR", "DEX", "CON", "INT", "WIS", "CHA")):
        assert line(n).startswith(start)
    for n, start in zip((68798, 68916, 68862, 68778), ("FIGHTER", "THIEF", "MAGE", "CLERIC")):
        assert line(n).startswith(start) and "\nCLASS FEATURES" in line(n)
