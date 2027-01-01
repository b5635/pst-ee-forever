# SPDX-License-Identifier: GPL-2.0-or-later
"""Copy Icewind Dale: Enhanced Edition's damage-type hit visuals and sounds into data/override.

The game's DMGTYPES.2DA names one VVC/BAM per damage type (ANIMATION1 = the hit, ANIMATION2 = the
lingering effect) and one WAV for the hit sound. We prefix everything PF so no Icewind Dale
resource name can collide with a Planescape: Torment or third-party mod resource.

  python -I tools/import_iwd_damage_hits.py [--game DIR] [--out DIR]

Defaults: the GOG Icewind Dale: Enhanced Edition folder, and data/override in this repository.
"""
import argparse
import os
import struct

DEFAULT_GAME = r"E:\Icewind Dale Enhanced Edition"
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# (source resref, destination resref, resource type, patch BAM resref inside a VVC?)
ASSETS = [
    ("FIREH", "PFFIREH", "VVC", True),
    ("FIREH", "PFFIREH", "BAM", False),
    ("FIREL", "PFFIREL", "BAM", False),
    ("MISC_01C", "PFFIRE", "WAV", False),
    ("ELECTRH", "PFELECH", "VVC", True),
    ("ELECTRH", "PFELECH", "BAM", False),
    ("ELECTRL", "PFELECL", "BAM", False),
    ("MISC_02C", "PFELEC", "WAV", False),
    ("COLDH", "PFCOLDH", "VVC", True),
    ("COLDH", "PFCOLDH", "BAM", False),
    ("COLDL", "PFCOLDL", "BAM", False),
    ("EFF_M46", "PFCOLD", "WAV", False),
    ("ACIDH", "PFACIDH", "VVC", True),
    ("ACIDH", "PFACIDH", "BAM", False),
    ("EFF_M47", "PFACID", "WAV", False),
]

TYPES = {0x004: "WAV", 0x3E8: "BAM", 0x3FB: "VVC"}


def load_key(game):
    d = open(os.path.join(game, "chitin.key"), "rb").read()
    nbif, nres, obif, ores = struct.unpack_from("<4I", d, 8)
    bifs = []
    for i in range(nbif):
        ln, on, nl, _loc = struct.unpack_from("<IIHH", d, obif + i * 12)
        bifs.append(d[on : on + nl].rstrip(b"\0").decode().replace("\\", "/"))
    res = {}
    for i in range(nres):
        o = ores + i * 14
        name = d[o : o + 8].rstrip(b"\0").decode("latin1").upper()
        t, loc = struct.unpack_from("<HI", d, o + 8)
        if t in TYPES:
            res[(name, TYPES[t])] = (bifs[loc >> 20], loc & 0x3FFF)
    return res


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--game", default=DEFAULT_GAME)
    ap.add_argument("--out", default=os.path.join(ROOT, "data", "override"))
    a = ap.parse_args()
    res = load_key(a.game)
    cache = {}
    os.makedirs(a.out, exist_ok=True)

    def read(name, ext):
        if (name, ext) not in res:
            raise SystemExit(f"{name}.{ext} is not in the Icewind Dale key")
        bif, idx = res[(name, ext)]
        if bif not in cache:
            b = open(os.path.join(a.game, bif), "rb").read()
            n, _u, oe = struct.unpack_from("<3I", b, 8)
            ents = [struct.unpack_from("<IIIHH", b, oe + i * 16)[1:3] for i in range(n)]
            cache[bif] = (b, ents)
        b, ents = cache[bif]
        off, size = ents[idx]
        return b[off : off + size]

    for src, dst, ext, patch_vvc in ASSETS:
        data = read(src, ext)
        if patch_vvc:
            if data[:8] != b"VVC V1.0":
                raise SystemExit(f"{src}.VVC: signature {data[:8]!r}")
            bam = b""
            # The BAM resref is the same stem in Icewind Dale; every file here is renamed with it.
            for s, d, e, p in ASSETS:
                if e == "BAM" and s == src:
                    bam = d.encode("ascii")
            if not bam or len(bam) > 8:
                raise SystemExit(f"{src}.VVC: no BAM destination")
            data = data[:8] + bam.ljust(8, b"\0") + data[16:]
        path = os.path.join(a.out, f"{dst}.{ext}")
        with open(path, "wb") as f:
            f.write(data)
        print(f"{src}.{ext} -> {os.path.relpath(path, ROOT)} ({len(data)} bytes)")


if __name__ == "__main__":
    main()
