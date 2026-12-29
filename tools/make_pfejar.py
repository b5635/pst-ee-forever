# SPDX-License-Identifier: GPL-2.0-or-later
"""Makes data/override/PFEJAR.ITM: the Jar of Embalming Fluid as an item that can name another creature.

The game's EMBALM.ITM names the user itself (ability target 5, effects target 1), so a Dustman could only embalm
itself. Enemies use the jar on an undead of their side, so this copy targets a creature (target 1) and each ability's
effects follow that target (2 = projectile target). Everything else (name, description, icon, weight, effects, charges)
is the game's own.

  python -I tools/make_pfejar.py
"""
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import ieres  # noqa: E402  (after re is already loaded: tools/re.py would shadow it)

OUT = ROOT / "data" / "override" / "PFEJAR.ITM"


def main():
    d = bytearray(ieres.read("EMBALM", "ITM"))
    if not d:
        sys.exit("EMBALM.ITM not found in the game")
    oext, = struct.unpack_from("<I", d, 0x64)
    ne, = struct.unpack_from("<H", d, 0x68)
    ofeat, = struct.unpack_from("<I", d, 0x6a)
    for i in range(ne):
        h = oext + i * 0x38
        n, first = struct.unpack_from("<HH", d, h + 0x1e)
        d[h + 0x0c] = 1  # the creature it is used on
        for j in range(n):
            f = ofeat + (first + j) * 0x30
            d[f + 2] = 2  # pre-target, not the user
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_bytes(d)
    print(f"PFEJAR.ITM: {len(d)} bytes from EMBALM.ITM -> {OUT}")


if __name__ == "__main__":
    main()
