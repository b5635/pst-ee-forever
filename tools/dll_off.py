# SPDX-License-Identifier: GPL-2.0-or-later
"""Name and disassemble a pst_forever.dll RVA straight from the DLL file (no debugger, no dump).

  python -I tools/dll_off.py RVA ...                     -> build\\Release\\pst_forever.dll
  python -I tools/dll_off.py --dll PATH RVA ...          -> another DLL file (e.g. the one deployed to the game)
  python -I tools/dll_off.py --map PATH RVA ...          -> name RVAs from another build's .map
  python -I tools/dll_off.py --bytes RVA                 -> raw bytes at the RVA, hex
  python -I tools/dll_off.py --func --win N RVA          -> disassemble the whole function (int3 pad boundary)
  python -I tools/dll_off.py --str RVA                   -> resolve the instruction's [rip + X] to its string
  python -I tools/dll_off.py --scan                      -> every .text instruction with absolute address 0

For each RVA it prints: RVA -> file offset, the map symbol the RVA falls in (from a linker .map,
default build\\Release\\pst_forever.map, pass --map PATH for another build), and the disassembly of the
instructions around it. Use it to check that two DLL builds share a code layout before treating two
crash reports as the same bug: compare --bytes of the crash RVA in both files. The deployed DLL has no
matching .map (CI builds with a different compiler), so name a deployed RVA by matching its instruction
sequence against a local build that contains the same sequence.
"""
import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DLL = os.path.join(ROOT, "build/Release/pst_forever.dll")
MAP = os.path.join(ROOT, "build/Release/pst_forever.map")


def sections(path):
    d = open(path, "rb").read()
    # The DOS stub of our DLLs is longer than the standard 64 bytes, so the e_lfanew field at 0x38
    # is not the PE header. Find the signature instead (first "PE\0\0" after the stub).
    e = d.find(b"PE\x00\x00")
    nsec, = struct.unpack_from("<H", d, e + 6)
    opt_size, = struct.unpack_from("<H", d, e + 16)
    oh = e + 24
    magic, = struct.unpack_from("<H", d, oh)
    if opt_size == 0:  # MSVC records SizeOfOptionalHeader = 0 for DLLs
        opt_size = 0xF0 if magic == 0x20B else 0xE0
    # PE32+ has no BaseOfData: ImageBase sits at optional-header offset 24 (PE32: 28).
    imgbase, = struct.unpack_from("<Q", d, oh + (24 if magic == 0x20B else 28))
    sec = oh + opt_size
    out = []
    for i in range(nsec):
        off = sec + 40 * i
        name = d[off:off + 8].rstrip(b"\0").decode("latin1")
        vsize, rva, rawsize, rawoff = struct.unpack_from("<IIII", d, off + 8)
        out.append((name, rva, vsize, rawoff, rawsize))
    return imgbase, out


def rva_to_off(imgbase_unused, secs, rva):
    for name, srva, vsize, rawoff, rawsize in secs:
        if srva <= rva < srva + max(vsize, rawsize):
            return name, rawoff + (rva - srva)
    return None, None


def load_map(path):
    syms = []
    if not os.path.exists(path):
        return syms
    for line in open(path, encoding="utf8", errors="replace"):
        p = line.split()
        # " 0001:00001234       ?Name@@...     0000000180001234 f   obj.obj"
        if len(p) >= 4 and ":" in p[0] and len(p[2]) == 16:
            try:
                syms.append((int(p[2], 16), p[1]))
            except ValueError:
                pass
    syms.sort()
    return syms


def name_of(syms, imgbase, rva):
    va = imgbase + rva
    lo = hi = None
    for i, (ea, n) in enumerate(syms):
        if ea <= va:
            lo = (ea, n)
        elif hi is None:
            hi = (ea, n)
            break
    if lo is None:
        return "no map symbol below 0x%X" % va
    nxt = " next %s at 0x%X" % (hi[1], hi[0]) if hi else ""
    return "%s+0x%X (va 0x%X)%s" % (lo[1], va - lo[0], va, nxt)


def rip_string(d, secs, ins):
    """If the instruction touches [rip + X], return the target RVA and the bytes there."""
    if "rip" not in ins.op_str:
        return None
    i = ins.op_str.index("rip + 0x") + 8
    j = i
    while j < len(ins.op_str) and (ins.op_str[j] in "0123456789abcdefABCDEF"):
        j += 1
    off = int(ins.op_str[i:j], 16)
    rva = ins.address - ins_base + ins.size + off
    sec, fo = rva_to_off(ins_base, secs, rva)
    if fo is None:
        return rva, None
    raw = d[fo:fo + 24]
    txt = raw.split(b"\0")[0].decode("latin1", errors="replace") if raw else ""
    return rva, (sec, raw.hex(), txt)


def func_start(d, off, limit=8192):
    """MSVC pads between functions with int3 (0xCC): a run, preceded by the previous function's ret.
    The function starts right after the last such run before `off`. A run inside code is not a
    boundary: require the byte before it to be a ret (0xC3) or int3."""
    lo = max(0, off - limit)
    k = off - 1
    while k > lo:
        if d[k] == 0xCC and d[k + 1] != 0xCC:
            run = 1
            j = k - 1
            while j >= lo and d[j] == 0xCC:
                run += 1
                j -= 1
            if run >= 4 or d[j] == 0xC3:
                return k + 1
        k -= 1
    return off


def off_to_rva(secs, off):
    """Inverse of rva_to_off: the RVA a file offset belongs to."""
    for name, srva, vsize, rawoff, rawsize in secs:
        if rawoff <= off < rawoff + rawsize:
            return srva + (off - rawoff)
    return None


def abs_zero_ops(t, srva):
    """(RVA, encoding bytes) of every instruction in a .text slice whose memory operand is the absolute
    address 0. Linear disassembly of .text desynchronizes, so match the encodings instead: mod=00 with
    rm=100 (SIB, base = disp32) or rm=101 (RIP-relative), and disp32 = 0. A folded constant destination
    is how MSVC 2022 emits a store to a fixed engine address in an SSE form (MOVD) that cannot encode
    it: the write lands at 0 and the game dies with a null AV. One hit per instruction: the 66-prefixed
    form also matches at its unprefixed second byte."""
    hits = []
    for i in range(len(t) - 9):
        # SSE: 66 0F 7E/6E (movd), 0F 6F/7F (movq/movdqa), 0F 10/11 (movups), 0F 28/29 (movaps).
        for pre, sec, opcodes in ((0x66, 0x0F, (0x7E, 0x6E, 0x7F, 0x6F)),
                                  (0x0F, None, (0x7E, 0x6E, 0x7F, 0x6F, 0x10, 0x11, 0x28, 0x29))):
            if t[i] != pre:
                continue
            k = i + 1
            if sec is not None:
                if t[k] != sec:
                    continue
                k += 1
            if t[k] not in opcodes:
                continue
            modrm = t[k + 1]
            if (modrm >> 6) != 0 or (modrm & 7) not in (4, 5):
                continue
            disp_at = k + 3 if (modrm & 7) == 4 else k + 2
            if (modrm & 7) == 4 and t[k + 2] not in (0x25, 0x2D):
                continue
            if t[disp_at:disp_at + 4] != b"\0\0\0\0":
                continue
            hits.append((srva + i, t[i:i + 6].hex()))
        # Gp: mov r/m32,r32 (89), mov r32,r/m (8B), mov r/m32,imm (C7), mov r/m8,imm/8 (C6/88).
        for opc in (0x89, 0x8B, 0xC7, 0xC6, 0x88):
            if t[i] != opc:
                continue
            modrm = t[i + 1]
            if (modrm >> 6) == 0 and (modrm & 7) in (4, 5):
                sib_ok = (modrm & 7) == 5 or t[i + 2] in (0x25, 0x2D)
                disp_at = i + 2 if (modrm & 7) == 5 else i + 3
                if sib_ok and t[disp_at:disp_at + 4] == b"\0\0\0\0":
                    hits.append((srva + i, t[i:i + 6].hex()))
    kept = []
    for rva, hexs in sorted(set(hits)):
        if kept and rva - kept[-1][0] <= 2:
            continue
        kept.append((rva, hexs))
    return kept


def main():
    argv = sys.argv[1:]
    dll, mp = DLL, MAP
    show_bytes = False
    win = 64
    show_str = False
    whole = False
    if "--dll" in argv:
        i = argv.index("--dll")
        dll = argv[i + 1]
        argv = argv[:i] + argv[i + 2:]
    if "--map" in argv:
        i = argv.index("--map")
        mp = argv[i + 1]
        argv = argv[:i] + argv[i + 2:]
    if "--win" in argv:
        i = argv.index("--win")
        win = int(argv[i + 1])
        argv = argv[:i] + argv[i + 2:]
    if "--str" in argv:
        show_str = True
        argv.remove("--str")
    if "--func" in argv:
        whole = True
        argv.remove("--func")
    if "--bytes" in argv:
        show_bytes = True
        argv.remove("--bytes")
    if not os.path.exists(dll):
        raise SystemExit("no DLL at %s" % dll)
    imgbase, secs = sections(dll)
    syms = load_map(mp)
    d = open(dll, "rb").read()
    if show_bytes:
        for a in argv:
            rva = int(a, 16)
            sec, off = rva_to_off(imgbase, secs, rva)
            print("RVA %X: section %s file off %X bytes %s" %
                  (rva, sec, off, d[off:off + 16].hex() if off is not None else "n/a"))
        return

    if "--scan" in argv:
        # Every instruction in .text whose memory operand is the absolute address 0: see abs_zero_ops.
        text = [s for s in secs if s[0] == ".text"]
        if not text:
            raise SystemExit("no .text section")
        name, srva, vsize, rawoff, rawsize = text[0]
        kept = abs_zero_ops(d[rawoff:rawoff + rawsize], srva)
        for rva, hexs in kept:
            print("  %X: %s  %s" % (rva, hexs, name_of(syms, imgbase, rva)))
        print("%s: %d instruction(s) with absolute address 0 in .text" % (dll, len(kept)))
        return

    global ins_base
    ins_base = imgbase
    from capstone import Cs, CS_ARCH_X86, CS_MODE_64
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    for a in argv:
        rva = int(a, 16)
        sec, off = rva_to_off(imgbase, secs, rva)
        if off is None:
            print("RVA %X: outside every section" % rva)
            continue
        start = off - win
        n = win + 64
        if whole:
            start = func_start(d, off)
            n = off - start + win + 64
        base_rva = off_to_rva(secs, start)
        print("RVA %X -> section %s file offset %X (image base 0x%X, va 0x%X)" %
              (rva, sec, off, imgbase, imgbase + rva))
        print("  map: %s" % name_of(syms, imgbase, rva))
        if whole:
            print("  function start (after int3 padding): RVA %X, crash RVA %d bytes in" %
                  (base_rva, off - start))
        for ins in md.disasm(d[start:start + n], imgbase + base_rva):
            mark = "  >>" if ins.address - imgbase == rva else "    "
            note = ""
            if show_str:
                got = rip_string(d, secs, ins)
                if got and got[1]:
                    note = "   ; %s %s %r" % (got[0], got[1][0], got[1][2])
            print("%s %X: %-26s %-34s %s%s" %
                  (mark, ins.address, ins.bytes.hex(), ins.mnemonic, ins.op_str, note))


if __name__ == "__main__":
    main()
