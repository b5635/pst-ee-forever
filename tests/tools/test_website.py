# SPDX-License-Identifier: GPL-2.0-or-later
"""The website under docs/: links, unused files, picture sizes, posters, link previews (tools/website_check.py),
the dice odds the features page prints and the chances of the enemy items page, worked out again from the mod's own rules."""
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


def item_table():  # core/foe_items.h, kItems: name -> (group, chances by level band)
    src = (ROOT / "src" / "core" / "foe_items.h").read_text(encoding="utf-8")
    texts = dict(re.findall(r'PSTF_TEXT\(foe, (\w+), "([^"]*)"\)', (ROOT / "src" / "core" / "text_en.inc").read_text(encoding="utf-8")))
    found = re.findall(r'\{"\w+", Group::(\w+), Use::\w+, \d+, (?:true|false), \d+, \{([\d, ]+)\}, T::foe_(\w+), T::foe_\w+, "\w*"\}', src)
    assert len(found) == src.count(", Group::")
    return {texts[name]: (group, [int(c) for c in chances.split(",")]) for group, chances, name in found}


def plain(cell):
    return html.unescape(re.sub(r"<[^>]+>", "", cell)).strip()


def tables(page):
    for table in re.findall(r"<table>(.*?)</table>", page, re.S):
        body = [[plain(c) for c in re.findall(r"<t[hd][^>]*>(.*?)</t[hd]>", r)]
                for r in re.findall(r"<tr>(.*?)</tr>", table[table.index("<tbody>"):])]
        yield re.search(r"<caption>(.*?)</caption>", table).group(1), body


def test_enemy_item_chances():
    items = item_table()
    page = (ROOT / "docs" / "enemy-items.html").read_text(encoding="utf-8")
    by_caption = {}
    for caption, body in tables(page):
        by_caption.setdefault(caption, []).extend(body)
    shown = {r[0]: r[4:] for r in by_caption["Chance of carrying each item, by level"]}
    assert shown == {n: [f"{c}%" if c else "-" for c in chances] for n, (_g, chances) in items.items()}

    def total(group, band):
        return sum(c[band] for g, c in items.values() if g == group)

    def pct(group, band):
        n = total(group, band)
        return f"{n}%" if n else "-"

    groups_for = {
        "Fighter": ["Healing", "Protection", "Might", "Tricks"],
        "Mage": ["Healing", "MageArmor", "Tricks"],
        "Priest": ["Healing", "Tricks"],
        "Wererat": [],
    }

    def one_of(groups, band, own=None):
        none = 1.0
        for g in groups:
            none *= 1 - total(g, band) / 100
        if own:
            none *= 1 - total(own, band) / 100
        return int((1 - none) * 100 + 0.5)

    kinds = {"Fighters, thieves and townsfolk": "Fighter", "Mages": "Mage", "Priests": "Priest"}
    for who, *cells in by_caption["Chance of carrying at least one of them, by level"]:
        kind = kinds[who]
        assert cells == [f"{one_of(groups_for[kind], b)}%" for b in range(4)], who

    people = by_caption["Levels and chances"]
    assert len(people) > 100
    for who, level, kind, *cells, any_of in people:
        if " to " in level or " or " in kind or " and " in kind:  # several creatures under one name
            continue
        parts = [p.strip() for p in kind.split(",")]
        base, own_group = parts[0], next((p for p in parts[1:] if p in ("Dustmen", "Githzerai")), None)
        own_group = "Wererats" if base == "Wererat" else own_group
        calling = "Fighter" if base in ("Fighter", "Thief") else base
        if calling not in groups_for:
            continue
        n = int(level)
        band = 3 if n >= 9 else 2 if n >= 6 else 1 if n >= 3 else 0
        cols = ["Healing", "Protection", "MageArmor", "Might", "Tricks"]
        assert len(cells) == 6, (who, cells)
        for c, g in zip(cells[:5], cols):
            if re.fullmatch(r"\d+%|-", c):
                assert c == (pct(g, band) if g in groups_for[calling] else "-"), (who, g)
        own_cell = cells[5]
        if re.fullmatch(r"\d+%|-", own_cell):
            assert own_cell == (pct(own_group, band) if own_group else "-"), (who, "Own")
        if any(not re.fullmatch(r"\d+%|-", c) for c in cells):
            assert any_of == "100%", who
        else:
            assert any_of == f"{one_of(groups_for[calling], band, own_group)}%", who
