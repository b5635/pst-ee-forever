# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/party_patches.tsv: a moved field that a patched instruction reaches with one byte must lie below 0x80. Past it the CPU takes the byte
as negative: slots 4 to 6 of a multiplayer lobby were read from in front of the settings that way and a guest never saw them."""
import re
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
capstone = pytest.importorskip("capstone")


def rows():
    for line in (ROOT / "tools/party_patches.tsv").read_text(encoding="utf-8").splitlines():
        if line and line[0] != "#":
            va, old, new, why = line.split("\t")
            yield int(va, 16), bytes.fromhex(old), bytes.fromhex(new), why


def displacements(md, code, va):
    return [(o.mem.base, o.mem.disp) for i in md.disasm(code, va) for o in i.operands if o.type == capstone.x86.X86_OP_MEM]


def test_no_displacement_changes_its_sign():
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    md.detail = True
    bad, seen = [], 0
    for va, old, new, why in rows():
        a, b = displacements(md, old, va), displacements(md, new, va)
        if len(a) != len(b):
            continue  # another instruction on purpose
        for (_, x), (_, y) in zip(a, b):
            seen += x != y
            if (x < 0) != (y < 0):
                bad.append(f"{va:X}: {x:#x} -> {y:#x} {why}")
    assert seen > 20
    assert not bad
