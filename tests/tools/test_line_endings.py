# SPDX-License-Identifier: GPL-2.0-or-later
"""Line endings: every text file is stored with LF, so a test that compares a file's bytes sees the same thing on every
checkout, and a file that must be CRLF on disk says so in .gitattributes (docs/TEST_GAPS.md row 7). The CI runs the tool
tests on Windows (CRLF checkout) and on Linux (LF), so a byte compare that only holds on one of them fails there.
Past breaks: the en_US strings.tra test on a fresh CRLF checkout (cbaf394), CONTAINR.2DA on every Linux checkout (16b1121)."""
import functools
import os
import subprocess

import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
KEPT_AS_SHIPPED = ("third_party/",)  # other people's files, as they ship them


@functools.lru_cache(maxsize=None)
def _ls_eol():
    return subprocess.run(["git", "-C", ROOT, "ls-files", "--eol"], capture_output=True, text=True, check=True).stdout


def eol_rows():
    try:
        out = _ls_eol()
    except (OSError, subprocess.CalledProcessError):
        pytest.skip("not a git checkout")
    rows = []
    for line in out.splitlines():
        info, path = line.split("\t", 1)
        f = info.split()  # i/lf w/crlf attr/text eol=crlf
        rows.append((f[0], " ".join(f[2:]), path))
    return rows


def test_text_files_are_stored_with_lf():
    bad = [p for i, _a, p in eol_rows() if i in ("i/crlf", "i/mixed") and not p.startswith(KEPT_AS_SHIPPED)]
    assert bad == [], "stored with CRLF: run `git add --renormalize` on them, or give them an eol rule in .gitattributes"


def test_files_with_an_eol_rule_are_text_in_the_index():
    ruled = [(i, p) for i, a, p in eol_rows() if "eol=" in a]
    assert ruled, "the CONTAINR.2DA rule is gone from .gitattributes"
    assert [p for i, p in ruled if i != "i/lf"] == []
