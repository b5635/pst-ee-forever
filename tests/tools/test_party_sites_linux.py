# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/party_sites_linux.py: the big party's patches for the Linux game, against the game itself (~20 s)."""
import importlib.util
import os
import subprocess
import sys

import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import linux_symbols as ls  # noqa: E402

ASM = os.path.join(ROOT, "resources", "re", "lin", "dump", "all_Torment.asm")


@pytest.mark.skipif(not ls.find_exe() or not os.path.exists(ASM) or not all(map(importlib.util.find_spec, ("capstone", "keystone"))),
                    reason="needs the Linux Torment, its dump, capstone and keystone-engine")
def test_every_patch_fits_and_the_header_is_up_to_date():
    p = subprocess.run([sys.executable, "-P", os.path.join(ROOT, "tools", "party_sites_linux.py"), "--check"], capture_output=True, text=True)
    assert p.returncode == 0, p.stdout + p.stderr


def test_the_lobby_still_asks_for_six_player_names():
    # CScreenMultiPlayer::UpdateLuaTables has a loop over players (404683) before the one over characters (4048C2). The network
    # code knows six players however big the party is: with 9 the host crashed as the lobby opened.
    sites = open(os.path.join(ROOT, "src", "engine", "party_sites_linux.h"), encoding="utf-8").read()
    assert "{0x404683," not in sites
    assert "{0x4048C2," in sites
