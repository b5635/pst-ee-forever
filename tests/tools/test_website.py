# SPDX-License-Identifier: GPL-2.0-or-later
"""The website under docs/: links, unused files, picture sizes, posters, link previews (tools/website_check.py),
and the dice odds the features page prints, worked out again from the mod's own rules."""
import html
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import website_check  # noqa: E402


def test_pages():
    assert website_check.check() == []


def rows(caption):
    page = (ROOT / "docs" / "features.html").read_text(encoding="utf-8")
    table = page[page.index(f"<caption>{caption}</caption>"):]
    table = table[:table.index("</table>")]
    cells = [[html.unescape(c) for c in re.findall(r"<t[hd][^>]*>(.*?)</t[hd]>", r)]
             for r in re.findall(r"<tr>(.*?)</tr>", table[table.index("<tbody>"):])]
    assert cells
    return cells


def chance(mod, dc):  # rolls/d20.h: 20 always wins, 1 always loses
    return 5 * sum(d == 20 or (d != 1 and d + mod >= dc) for d in range(1, 21))


def test_dialogue_odds():  # dlgroll/roll_logic.h
    for need, have, dc, mod, _roll, pct in rows("Some rolls worked out"):
        m, d = (int(have) - 10) // 2, max(10, (int(need.split()[0]) - 10) * 2)
        assert (int(dc), int(mod), pct) == (d, m, f"{chance(m, d)}%")


def test_lock_odds():  # locks/lock_rules.h, difficulty 40
    for _who, how, dc, mod, _roll, pct in rows("Four tries at a lock of difficulty 40"):
        assert int(dc) == (10 + 40 // 5 if how == "Picks it" else 12 + 40 // 4)
        assert pct == f"{chance(int(mod), int(dc))}%"
