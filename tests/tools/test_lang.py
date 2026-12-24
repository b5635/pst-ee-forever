# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/lang.py: it reads data/lang/en_US/strings.tra as the DLL does (core/text.cpp ParseTra), checks a
translation, keeps placeholders in the pseudo-language, and every language folder is a clean translation."""
import importlib.util
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
_spec = importlib.util.spec_from_file_location("pstf_lang", ROOT / "tools" / "lang.py")
lang = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(lang)


def test_english_list_parses_whole():
    text = (ROOT / "data" / "lang" / "en_US" / "strings.tra").read_text(encoding="utf-8")
    entries, order, errors = lang.parse_tra(text)
    assert not errors
    assert len(order) == len(re.findall(r"^@", text, re.M)) > 900
    assert entries["tbc.too_far"] == "Too far!"
    assert "\n" in entries["opt.tbc.enabled.details"]


def test_parser_matches_the_dll_rules():
    e, order, err = lang.parse_tra("\ufeff// c\r\n@a.b = ~x\r\ny~\n/* z */@c = ~~~~~t~t~~~~~\n@d \"q\"\n@e = \"q~\"\n")
    assert e == {"a.b": "x\ny", "c": "t~t", "e": "q~"}
    assert [line for line, _ in err] == [5]  # @d has no "="
    for v in ("plain", "two\nlines", "a ~ b", "{0} of {1}"):
        assert lang.parse_tra(lang.tra_entry("k.x", v))[0] == {"k.x": v}


def test_pseudo_keeps_placeholders_bullets_and_the_games_own_words():
    t = lang.pseudo_text("Round {0}: {1}'s turn")
    assert "{0}" in t and "{1}" in t and t.startswith("[") and "Round" not in t
    d = lang.pseudo_text("Intro\n\n# Heading\n- a bullet")
    assert d.split("\n")[2].startswith("# [") and d.split("\n")[3].startswith("- [") and d.split("\n")[1] == ""
    assert any(k.startswith("engine.") for k in lang.english()[0])
    assert "engine." in lang.KEEP_IN_PSEUDO


def test_every_shipped_translation_is_clean():
    for d in sorted((ROOT / "data" / "lang").iterdir()):
        if not d.is_dir() or d.name == "en_US":
            continue
        missing, extra, broken, errors = lang.problems(d.name)
        assert not errors, (d.name, errors[:3])
        assert not broken, (d.name, broken[:3])
        assert not extra, (d.name, extra[:3])
        assert not missing, (d.name, "translate these too", missing[:5])


def test_translations_follow_the_english():
    """A new or changed English text is translated in every language in the same change (CLAUDE.md)."""
    assert not lang.stale(), "translate these in every data/lang folder, then run: python -I tools/lang.py aligned"
    assert "// untranslated" not in "".join(lang.read(lang.lang_path(l)) for l in lang.languages())
