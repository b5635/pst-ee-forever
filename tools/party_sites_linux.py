# SPDX-License-Identifier: GPL-2.0-or-later
"""Big party (9 slots) for the native Linux Torment: generate src/engine/party_sites_linux.h, as tools/party_sites.py does for Torment.exe.

  python -P tools/party_sites_linux.py            write the header, print a summary
  python -P tools/party_sites_linux.py --check    exit 1 if the header on disk is stale
  python -P tools/party_sites_linux.py --show A   the patch at A: the old code and the new
  python -P tools/party_sites_linux.py --live     registers a patch changes (or no longer sets) that the code after it may read

The arrays and their new place are the same as on Windows (engine/party_layout.h). GCC wrote most slot loops out six times, so
tools/party_patches_linux.tsv holds assembly, put together here by keystone. Checked for every patch: it fits, nothing outside it
that still runs jumps into its middle, and each jump out of it lands on an instruction.
Needs: pip install capstone keystone-engine, the Linux game (tools/linux_symbols.py), resources/re/lin/dump/all_Torment.asm.
"""
import re
import sys
from pathlib import Path

import capstone
from capstone import x86

sys.path.insert(0, str(Path(__file__).resolve().parent))
from linux_symbols import Elf, find_exe  # noqa: E402
from party_sites import NEW_FIXED, NEW_ORDER, NEW_SIZE, OLD_END, OLD_FIXED, OLD_ORDER, OLD_SIZE, cbytes, new_offset  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
ASM = ROOT / "resources" / "re" / "lin" / "dump" / "all_Torment.asm"
OUT = ROOT / "src" / "engine" / "party_sites_linux.h"
PATCHES = ROOT / "tools" / "party_patches_linux.tsv"
HOOK = 0x5053544600000000  # "PSTF" + a number: engine/party.cpp writes the function's address there
MARK = 0x51525300          # stands for a rip displacement until the instruction's end is known

md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
md.detail = True


def ins_at(elf, va):
    return next(md.disasm(elf.read(va, 15), va, 1))


def fields(ins):
    """(value, offset, size) of the instruction's displacement and immediate."""
    out = []
    for op in ins.operands:
        if op.type == x86.X86_OP_MEM and op.mem.base != x86.X86_REG_RIP and ins.disp_size:
            size = 1 if ins.disp_size == 1 else 4  # capstone says 2 after a 66h prefix; 64-bit code has no such thing
            out.append((op.mem.disp, ins.disp_offset, size))
        elif op.type == x86.X86_OP_IMM and ins.imm_size:
            out.append((op.imm, ins.imm_offset, ins.imm_size))
    return list(dict.fromkeys(out))


def target(ins):
    """What a call, jump or rip operand addresses."""
    for op in ins.operands:
        if op.type == x86.X86_OP_MEM and op.mem.base == x86.X86_REG_RIP:
            return ins.address + ins.size + op.mem.disp
        if op.type == x86.X86_OP_IMM and (ins.group(x86.X86_GRP_JUMP) or ins.group(x86.X86_GRP_CALL)):
            return op.imm
    raise SystemExit(f"{ins.address:X}: {ins.mnemonic} {ins.op_str} addresses nothing")


def scan(elf):
    """Every instruction with a displacement in the old arrays, and each function's code: [(address, mnemonic, jump target or None)]."""
    txt = re.compile(r"\b0?A(1[E-F]|20|21)[0-9A-F]h\b")
    jmp = re.compile(r"(?:short |near ptr )?(?:loc|locret|sub|def)_([0-9A-F]+)")
    sites, funcs, fn = [], [], ""
    for line in open(ASM, encoding="latin-1"):
        if line.startswith("//@@"):
            fn = line[5:].strip()
            funcs.append([])
            continue
        w = line.split(None, 2)
        if len(w) < 2 or not re.fullmatch("[0-9A-F]{6,8}", w[0]):
            continue
        head, m = w[0], jmp.match(w[2]) if w[1][0] == "j" and len(w) > 2 else None
        funcs[-1].append((int(head, 16), w[1], int(m[1], 16) if m else None))
        if not txt.search(line):
            continue
        ins = ins_at(elf, int(head, 16))
        for v, off, size in fields(ins):
            nv = new_offset(v & 0xFFFFFFFF)
            if nv is None:
                continue
            if size != 4:
                raise SystemExit(f"{ins.address:X}: {ins.mnemonic} {ins.op_str}: field is {size} bytes")
            sites.append((ins.address, bytes(ins.bytes), off, v, nv, fn, f"{ins.mnemonic} {ins.op_str}"))
    return sites, funcs


def assemble(elf, a, b, asm):
    import keystone
    ks = keystone.Ks(keystone.KS_ARCH_X86, keystone.KS_MODE_64)
    asm = asm.replace("{F}", hex(NEW_FIXED)).replace("{O}", hex(NEW_ORDER))
    asm = re.sub(r"\{hook:(\d+)\}", lambda m: hex(HOOK + int(m[1])), asm)
    rips = []

    def rip(m):
        rips.append(target(ins_at(elf, int(m[1], 16))))
        return f"[rip+{MARK + len(rips) - 1:#x}]"

    asm = re.sub(r"\[\{t:([0-9A-F]+)\}\]", rip, asm)
    asm = re.sub(r"\{t:([0-9A-F]+)\}", lambda m: hex(target(ins_at(elf, int(m[1], 16)))), asm)
    # Labels get names keystone cannot take for registers or numbers.
    names = set(re.findall(r"(?:^|;)\s*(\w+):", asm))
    for n in names:
        asm = re.sub(rf"((?:^|;)\s*){n}:", rf"\1L_{n}:", asm)
        asm = re.sub(rf"\b(j\w+)\s+{n}\b", rf"\1 L_{n}", asm)
    try:
        code, _ = ks.asm(asm, a)
    except keystone.KsError as e:
        raise SystemExit(f"{a:X}: {e}: {asm}")
    code = bytearray(code)
    for ins in md.disasm(bytes(code), a):
        d = ins.disp
        if ins.disp_size == 4 and MARK <= d < MARK + len(rips):
            at = ins.address - a + ins.disp_offset
            code[at:at + 4] = (rips[d - MARK] - ins.address - ins.size).to_bytes(4, "little", signed=True)
    if len(code) > b - a:
        raise SystemExit(f"{a:X}: {len(code)} bytes of code for {b - a}")
    return bytes(code)


def load(elf, heads):
    """-> patches (va, old, new, why, bytes of code), constants."""
    patches, consts = [], []
    for n, line in enumerate(PATCHES.read_text(encoding="utf-8").splitlines(), 1):
        if not line.strip() or line.startswith("#"):
            continue
        cols = line.split("\t")
        if len(cols) != 3:
            raise SystemExit(f"{PATCHES.name}:{n}: want 3 columns")
        where, what, why = cols
        if "=" in where:
            name, v = where.split("=")
            va = elf.sym.get(v)
            if v.startswith("{t:"):
                va = target(ins_at(elf, int(v[3:-1], 16)))
            consts.append((name, int(v, 16) if va is None else va, why))
        elif where.startswith("_Z"):
            old, new = (int(x, 16) for x in what.split(">"))
            va = elf.sym[where]
            if elf.read(va, 1) != bytes([old]):
                raise SystemExit(f"{PATCHES.name}:{n}: {where} is not {old}")
            patches.append((va, bytes([old]), bytes([new]), why, 0))
        elif "-" in where:
            a, b = (int(x, 16) for x in where.split("-"))
            code = assemble(elf, a, b, what)
            if what.split(";")[-1].split(":")[-1].split()[0] in ("jmp", "ret"):
                b = min(h for h in heads | {b} if h >= a + len(code))  # nothing runs into the rest: leave it
            patches.append((a, elf.read(a, b - a), code + b"\x90" * (b - a - len(code)), why, len(code)))
        else:
            for x in where.split(","):
                va = int(x, 16)
                ins = ins_at(elf, va)
                if what[0] == "+":
                    f = [(v, o, s) for v, o, s in fields(ins) if o == ins.imm_offset and s == ins.imm_size and ins.imm_size]
                    if len(f) != 1 or f[0][0] not in (5, 6):
                        raise SystemExit(f"{PATCHES.name}:{n}: {va:X} {ins.mnemonic} {ins.op_str}: not a slot bound")
                    old, new = f[0][0], f[0][0] + int(what)
                else:
                    old, new = (int(v, 16) for v in what.split(">"))
                    f = [t for t in fields(ins) if t[0] == old]
                    if len(f) != 1:
                        raise SystemExit(f"{PATCHES.name}:{n}: {va:X} {ins.mnemonic} {ins.op_str}: no {old:X}")
                _, off, size = f[0]
                if size == 1 and not -128 <= new < 128:
                    raise SystemExit(f"{PATCHES.name}:{n}: {va:X}: {new:X} does not fit a byte")
                code = bytearray(ins.bytes)
                code[off:off + size] = new.to_bytes(size, "little", signed=True)
                patches.append((va, bytes(ins.bytes), bytes(code), why, len(code)))
    return patches, consts


def running(func, patches, entries):
    """`entries` = where other functions (its own cold part too) jump into it. -> The addresses of a function's instructions that can still run once the patches are in. What nothing jumps to in the original
    either (jump tables, exception handlers) counts as running."""
    spans = [(va, va + len(old), new[:n]) for va, old, new, _, n in patches if n]
    follow, prev, roots = {}, None, {func[0][0]} | entries
    targets = {t for _, _, t in func if t}
    for va, mn, t in func:
        if prev in ("jmp", "retn", "ud2") and va not in targets:
            roots.add(va)
        prev = mn
    ends = [f[0] for f in func[1:]] + [None]
    for (va, mn, t), nxt in zip(func, ends):
        follow[va] = [x for x in (t, None if mn in ("jmp", "retn", "ud2") else nxt) if x]
    inside = set()
    for a, b, code in spans:
        inside |= {va for va, _, _ in func if a <= va < b}
        for i in md.disasm(code, a):
            jump = i.group(x86.X86_GRP_JUMP) and i.operands[0].type == x86.X86_OP_IMM
            out = [i.operands[0].imm] if jump else []
            if i.mnemonic not in ("jmp", "ret"):
                out.append(i.address + i.size if i.address + i.size < a + len(code) else b)
            follow[i.address] = out
    todo, seen = [r for r in roots if r not in inside or any(r == a for a, _, _ in spans)], set()
    while todo:
        va = todo.pop()
        if va not in seen:
            seen.add(va)
            todo += follow.get(va, [])
    return seen


def check(patches, funcs):
    """-> the addresses of retargeted functions' code that never runs any more."""
    spans = sorted((va, va + len(old)) for va, old, *_ in patches)
    for (a, b), (c, d) in zip(spans, spans[1:]):
        if c < b:
            raise SystemExit(f"patches overlap at {c:X}")
    bad, dead = [], set()
    owner = {f[0]: k for k, func in enumerate(funcs) for f in func}
    by_func, entries = {}, {}
    for k, func in enumerate(funcs):
        for _, _, t in func:
            if t in owner and owner[t] != k:
                entries.setdefault(owner[t], set()).add(t)
    for p in patches:
        if p[0] in owner:  # else data
            by_func.setdefault(owner[p[0]], []).append(p)
    for k, mine in by_func.items():
        func = funcs[k]
        seen, heads = running(func, mine, entries.get(k, set())), {f[0] for f in func}
        good = set(heads)
        for va, old, new, _, n in mine:
            good -= {h for h in heads if va < h < va + len(old)}
            good |= {i.address for i in md.disasm(new[:n], va)}
        bad += [f"something still runs into {x:X}, the middle of an instruction" for x in (seen & heads) - good]
        for va, _, new, _, n in mine:
            for i in md.disasm(new[:n], va):
                if i.group(x86.X86_GRP_JUMP) and i.operands[0].type == x86.X86_OP_IMM and i.operands[0].imm not in good and i.operands[0].imm not in owner:
                    bad.append(f"{i.address:X}: {i.mnemonic} {i.op_str} lands in the middle of an instruction")
        dead |= heads - seen
    if bad:
        raise SystemExit("\n".join(sorted(bad)))
    return dead


def live(elf, patches):
    """A forward walk from each patch's exits: which registers may be read before they are set."""
    code = {}
    for va, old, new, _, _ in patches:
        for i in md.disasm(new, va):
            code[i.address] = i
    inner = [(va, va + len(old)) for va, old, *_ in patches]

    def get(va):
        if va not in code:
            code[va] = ins_at(elf, va)
        return code[va]

    full = {}
    for r in range(1, x86.X86_REG_ENDING):
        n = md.reg_name(r)
        m = re.fullmatch(r"[er]?([abcd])[xlh]|[er]?([sd]i)l?|[er]?(bp)l?|(r\d+)[dwb]?|(xmm\d+)", n or "")
        if m:
            full[r] = next(g for g in m.groups() if g)
    args = {"di", "si", "d", "c", "r8", "r9"}
    saved = {"b", "bp", "r12", "r13", "r14", "r15"}

    def use(i):
        rd, wr = i.regs_access()
        r, w = {full[x] for x in rd if x in full}, {full[x] for x in wr if x in full}
        if i.mnemonic in ("xor", "pxor") and len(i.operands) == 2 and i.op_str.split(", ")[0] == i.op_str.split(", ")[-1]:
            r = set()
        if i.group(x86.X86_GRP_CALL):
            r |= args
            w |= set(full.values()) - saved
        if i.mnemonic == "ret":
            r |= saved | {"a"}
        return r, w

    for va, old, new, why, n in patches:
        if n < 16 and len(old) < 16:
            continue
        ow = set().union(*[use(i)[1] for i in md.disasm(old, va)] or [set()])
        nw = set().union(*[use(i)[1] for i in md.disasm(new[:n], va)] or [set()])
        exits = {i.operands[0].imm for i in md.disasm(new[:n], va) if i.group(x86.X86_GRP_JUMP) and i.operands[0].type == x86.X86_OP_IMM
                 and not va <= i.operands[0].imm < va + len(new)}
        ins = list(md.disasm(new[:n], va))
        if ins[-1].mnemonic not in ("jmp", "ret"):
            exits.add(va + len(new))
        for reg in sorted(ow | nw):
            todo, seen, hit = list(exits), set(), None
            while todo and hit is None and len(seen) < 4000:
                at = todo.pop()
                if at in seen:
                    continue
                seen.add(at)
                i = get(at)
                r, w = use(i)
                if reg in r:
                    hit = at
                    break
                if reg in w or i.mnemonic in ("ret", "ud2", "hlt"):
                    continue
                if i.group(x86.X86_GRP_JUMP):
                    if i.operands[0].type == x86.X86_OP_IMM:
                        todo.append(i.operands[0].imm)
                    if i.mnemonic == "jmp":
                        continue
                todo.append(at + i.size)
            if hit:
                i = get(hit)
                call = i.group(x86.X86_GRP_CALL) and reg in args
                kind = "new only" if reg not in ow else "old only" if reg not in nw else "both"
                print(f"{va:X} {reg:5} {kind:8} read at {hit:X} {i.mnemonic} {i.op_str}{' (maybe an argument)' if call else ''}")


def render(sites, patches, consts):
    longest = max(len(p[1]) for p in patches)
    o = ["// SPDX-License-Identifier: GPL-2.0-or-later",
         "// GENERATED by tools/party_sites_linux.py from the Linux dump + tools/party_patches_linux.tsv. Do not edit.",
         "// Big party, native Linux Torment: the same as party_sites.h for Torment.exe.",
         "#pragma once", "#include <cstdint>", "", "namespace pstf::sym::party {", "",
         f"constexpr uint32_t kOldSize = 0x{OLD_SIZE:X}, kNewSize = 0x{NEW_SIZE:X};",
         f"constexpr uint32_t kOldFixed = 0x{OLD_FIXED:X}, kOldOrder = 0x{OLD_ORDER:X}, kCount = 0x{OLD_END:X};",
         f"constexpr uint32_t kNewFixed = 0x{NEW_FIXED:X}, kNewOrder = 0x{NEW_ORDER:X};",
         "constexpr int kMax = 9;",
         "constexpr int kClearedByDestroy = 0;  // DestroyGame leaves both arrays half cleared: clear them whole", ""]
    o += [f"constexpr uint32_t {n} = 0x{v:X};  // {why}" for n, v, why in consts]
    o += ["", "// An 8-byte operand with this value + N becomes the address of our function N (engine/party.cpp).",
          f"constexpr uint64_t kHookMark = 0x{HOOK:X};", "",
          "// rva, instruction length, offset of the 4-byte field, old and new field value, instruction bytes.",
          "struct Site { uint32_t rva; uint8_t len; uint8_t field; uint32_t old_val, new_val; uint8_t bytes[15]; };",
          "inline constexpr Site kSites[] = {"]
    for va, b, off, v, nv, fn, text in sites:
        o.append(f"    {{0x{va:X}, {len(b)}, {off}, 0x{v:X}, 0x{nv:X}, {cbytes(b)}}},  // {fn.split(' ', 1)[-1][:40]}: {text}")
    o += ["};", "", "// The patches: rva, length, on-disk bytes, new bytes.",
          f"struct Patch {{ uint32_t rva; uint16_t len; uint8_t old_bytes[{longest}]; uint8_t new_bytes[{longest}]; const char* why; }};",
          "inline constexpr Patch kPatches[] = {"]
    for va, old, new, why, _ in patches:
        w = why.replace("\\", "\\\\").replace('"', '\\"')
        o.append(f"    {{0x{va:X}, {len(old)}, {cbytes(old)}, {cbytes(new)}, \"{w}\"}},")
    o += ["};", "", "}  // namespace pstf::sym::party", ""]
    return "\n".join(o)


def main(argv):
    exe = find_exe()
    if not exe:
        raise SystemExit("no Linux Torment found (tools/linux_symbols.py says where it looks)")
    elf = Elf(open(exe, "rb").read())
    sites, funcs = scan(elf)
    patches, consts = load(elf, {f[0] for func in funcs for f in func})
    dead = check(patches, funcs)
    keep = []
    for s in sites:
        a, z = s[0], s[0] + len(s[1])
        if a in dead:
            continue
        hit = [p for p in patches if p[0] < z and a < p[0] + len(p[1])]
        if hit and not all(p[0] <= a and z <= p[0] + len(p[1]) for p in hit):
            raise SystemExit(f"a patch partly overlaps the retargeted instruction at {a:X}")
        if not hit:
            keep.append(s)
    if "--show" in argv:
        at = int(argv[argv.index("--show") + 1], 16)
        for va, old, new, why, n in patches:
            if va == at:
                for title, b in (("old", old), ("new", new[:n])):
                    print(f"-- {title}: {why}")
                    for i in md.disasm(b, va):
                        print(f"{i.address:X}  {i.mnemonic} {i.op_str}")
        return 0
    if "--live" in argv:
        live(elf, patches)
        return 0
    text = render(keep, patches, consts)
    if "--check" in argv:
        if not OUT.exists() or OUT.read_text(encoding="utf-8") != text:
            print("party_sites_linux.h is stale: run python -P tools/party_sites_linux.py")
            return 1
        return 0
    OUT.write_text(text, encoding="utf-8", newline="\n")
    print(f"{len(keep)} sites in {len({s[5] for s in keep})} functions, {len(patches)} patches -> {OUT.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
