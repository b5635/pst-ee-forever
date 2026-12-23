# SPDX-License-Identifier: GPL-2.0-or-later
"""The multiplayer fixes' routines (src/modules/mp/mp_patches.h) against the exe on disk: the space they are written to
is empty and lies in the mapped tail of .text, and every jump or call out of them lands where the source says.
(pstf_verify checks the bytes at the patched sites.)"""
import os
import re
import struct
import sys

import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from exe_bytes import BASE, EXE, read, sections  # noqa: E402

pytestmark = pytest.mark.skipif(not os.path.exists(EXE), reason="no Torment.exe on this machine")

COLORS, BARK, END = 0x61BF20, 0x61BFB0, 0x61C000  # sym::kRvaMpCave*


def array(name):
    t = open(os.path.join(ROOT, "src/modules/mp/mp_patches.h"), encoding="utf-8").read()
    body = re.search(name + r"\[\] = \{(.*?)\};", t, re.S).group(1)
    return bytes(int(x, 16) for x in re.findall(r"0x([0-9A-F]{2})", body))


def rel_target(code, base, at):
    assert code[at] in (0xE8, 0xE9)
    return base + at + 5 + struct.unpack_from("<i", code, at + 1)[0]


def test_the_routines_go_into_empty_mapped_space():
    d = open(EXE, "rb").read()
    text = next(s for s in sections(d) if s[0] == ".text")
    _, va, vsize, _, rsize = text
    assert va + vsize == 0x61BE80 and va + rsize == END
    assert (va + vsize - 1) // 0x1000 == (END - 1) // 0x1000  # the page .text ends in, so it is mapped
    _, tail = read(d, BASE + 0x61BE80, END - 0x61BE80)
    assert tail == bytes(END - 0x61BE80)
    assert COLORS + len(array("kMpAnimColorsCave")) <= BARK and BARK + len(array("kMpBarkCave")) <= END


def test_calls_out_of_the_routines():
    c = array("kMpAnimColorsCave")
    assert rel_target(c, COLORS, 0x6A) == 0x380400  # CGameAnimationTypePlanescapeCharacter's constructor
    assert rel_target(c, COLORS, 0x83) == 0x380400
    assert rel_target(c, COLORS, 0x73) == rel_target(c, COLORS, 0x88) == 0x39DEF4 + 19  # back behind the call
    assert rel_target(array("kMpBarkCave"), BARK, 0x27) == 0x17C380  # CGameAIBase::DisplayString
