# SPDX-License-Identifier: GPL-2.0-or-later
"""Which WeiDU mods the installed game has: the inventory counts in the tests are PST:EE + PST-UB-Reloaded."""
import os, re

GAME = r"C:\GOG Games\Planescape Torment - Enhanced Edition"
# PST-UB is in the counts; the other two add no script, creature or item (Book of Torment edits a few creatures)
COUNTED = {"PST-UB-RELOADED", "SETUP-PST_REVOICED", "BOOKOFTORMENT"}


def parse(log):
    """Names of the installed mods in a WeiDU.log (lines "~DIR\\MOD.TP2~ #lang #component // ...")."""
    names = set()
    for m in re.finditer(r"^~([^~]+)~", log, re.M):
        names.add(os.path.splitext(m.group(1).replace("\\", "/").split("/")[-1])[0].upper())
    return names


def others():
    """Installed mods that may add to the counts."""
    path = os.path.join(GAME, "WeiDU.log")
    return parse(open(path, encoding="utf-8", errors="replace").read()) - COUNTED if os.path.exists(path) else set()


def check_counts(have, want):
    """Exact without other mods; with one, nothing the game has may be missing."""
    if not others():
        assert have == want
    else:
        less = {k: (have.get(k, 0), n) for k, n in want.items() if have.get(k, 0) < n}
        assert less == {} and set(have) == set(want), "with %s installed" % ", ".join(sorted(others()))
