# SPDX-License-Identifier: GPL-2.0-or-later
"""CHANGELOG.md guards: the release workflow takes a tag's notes from its '## vX.Y.Z' (or '## vX.Y.Z.W') section."""
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HEAD = re.compile(r"^## (v\d+\.\d+\.\d+(?:\.\d+)?) - (\d{4}-\d{2}-\d{2})$")


def _sections():
    text = (ROOT / "CHANGELOG.md").read_text(encoding="utf-8")
    return [m.group(1) for m in (HEAD.match(l) for l in text.splitlines()) if m]


def _ver(tag):
    return tuple(int(x) for x in tag[1:].split("."))


def test_changelog_sections_are_dated_and_newest_first():
    secs = _sections()
    assert secs, "CHANGELOG.md has no '## vX.Y.Z - YYYY-MM-DD' section"
    assert secs == sorted(secs, key=_ver, reverse=True)


def test_every_tag_since_changelog_has_a_section():
    tags = subprocess.run(["git", "-C", str(ROOT), "tag", "--list", "v*"],
                          capture_output=True, text=True).stdout.split()
    secs = set(_sections())
    missing = [t for t in tags if re.fullmatch(r"v\d+\.\d+\.\d+(?:\.\d+)?", t)
               and _ver(t) >= (0, 1, 4) and t not in secs]
    assert not missing, f"tags without a CHANGELOG.md section: {missing}"
