# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/linux_symbols.py: the Linux library's address table. The rules on a small made-up ELF file everywhere; the real
table against the real binary where that is (the game folder's linux\\Torment, or PSTF_LINUX_TORMENT)."""
import bisect
import os
import re
import struct
import subprocess
import sys

import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import linux_symbols as ls  # noqa: E402


def make_elf(code, symbols):
    """One code segment at 0x1000, one data segment at 0x3000, a symbol table."""
    strtab, syms = b"\0", b"\0" * 24
    for name, value in symbols:
        syms += struct.pack("<IBBHQQ", len(strtab), 0x12, 0, 1, value, 0)
        strtab += name.encode() + b"\0"
    code = code.ljust(0x100, b"\x90")
    at_code, at_sym = 0x200, 0x300
    at_str = at_sym + len(syms)
    at_sec = at_str + len(strtab)
    head = b"\x7fELF\x02\x01\x01".ljust(16, b"\0")
    head += struct.pack("<HHIQQQIHHHHHH", 3, 62, 1, 0, 64, at_sec, 0, 64, 56, 2, 64, 3, 0)
    ph = struct.pack("<IIQQQQQQ", 1, 5, at_code, 0x1000, 0x1000, 0x100, 0x100, 0x1000)
    ph += struct.pack("<IIQQQQQQ", 1, 6, at_code, 0x3000, 0x3000, 0, 0x100, 0x1000)
    sec = struct.pack("<IIQQQQIIQQ", *([0] * 10))
    sec += struct.pack("<IIQQQQIIQQ", 0, 2, 0, 0, at_sym, len(syms), 2, 0, 8, 24)
    sec += struct.pack("<IIQQQQIIQQ", 0, 3, 0, 0, at_str, len(strtab), 0, 0, 1, 0)
    return (head + ph).ljust(0x200, b"\0") + code + syms + strtab + sec


# 1000: call 1010 | 1005: mov rax,[rip -> 3010] | 100C: cmp dword [rip -> 3010], 3 | 1013..: mov rdi,[rax+1118h]
CODE = (b"\xE8" + struct.pack("<i", 0x1040 - 0x1005) + b"\x48\x8B\x05" + struct.pack("<i", 0x3010 - 0x100C)
        + b"\x83\x3D" + struct.pack("<i", 0x3010 - 0x1013) + b"\x03" + b"\x48\x8B\xB8" + struct.pack("<I", 0x1118))
ELF = make_elf(CODE, [("main_fn", 0x1000), ("callee", 0x1040), ("g_var", 0x3010), ("twice", 0x1000), ("twice", 0x1040)])
GOOD = ("site\tCall\tmain_fn\t5\tcall:callee\ta call\n"
        "site\tLoad\tmain_fn+5\t7\trip:g_var\t\n"
        "site\tCmp\t=100C\t7\trip-1:g_var\t\n"
        "site\tField\t=1013\t7\tdisp:1118\t\n"
        "fn\tCallee\tcallee\t16\t\t\n"
        "va\tVar\tg_var\t\t\t\n"
        "off\tkOffField\t0x1118\t\t=1013:7\tsee Field\n")


def test_a_good_table():
    text, problems = ls.generate(ls.Elf(ELF), "# comment\n\n" + GOOD)
    assert problems == []
    assert "constexpr uint32_t kRvaCall = 0x1000;" in text
    assert "inline constexpr uint8_t kCallBytes[] = {0xE8, 0x3B, 0x00, 0x00, 0x00};" in text
    assert "inline const uint64_t kVaVar = kImageBase + 0x3010;" in text
    assert text.index("kImageBase = ") < text.index("kVaVar = ")  # set up in this order at run time
    assert "constexpr uint32_t kOffField = 0x1118;  // see Field" in text
    assert '{"Callee", kRvaCallee, kCalleeBytes, sizeof kCalleeBytes, "lin 1040", true, 0},' in text


@pytest.mark.parametrize("row, says", [
    ("site\tX\tmain_fn\t5\tcall:main_fn\t", "calls 1040, not main_fn"),
    ("site\tX\tmain_fn+5\t5\tcall:callee\t", "not a 5-byte call"),
    ("site\tX\tmain_fn+5\t7\trip:callee\t", "reaches 3010, not callee"),
    ("site\tX\t=1013\t7\tdisp:1120\t", "offset 1120 is not in its bytes"),
    ("fn\tX\tnobody\t16\t\t", "no symbol nobody"),
    ("fn\tX\ttwice\t16\t\t", "several addresses"),
    ("fn\tX\tg_var\t16\t\t", "not code"),
    ("fn\tX\t=9000\t16\t\t", "outside the image"),
    ("off\tkOffX\t0x1120\t\t=1013:7\t", "1120 is not in the bytes"),
    ("fn\tX\tcallee\t16:4\t\t", "hook length 4"),
    ("fn\tX\tcallee\t16:17\t\t", "hook length 17"),
    ("slot\tX\tg_var\t\tcallee\t", "holds 0, not callee"),
    ("odd\tX\tcallee\t16\t\t", "unknown kind"),
    ("va\tVar\tg_var\t\t\t", "listed twice"),
])
def test_a_wrong_row_is_named(row, says):
    _text, problems = ls.generate(ls.Elf(ELF), GOOD + row + "\n")
    assert len(problems) == 1 and says in problems[0] and problems[0].startswith("linux_symbols.tsv:8 ")


def test_offs_array():
    """Candidate offsets for one field: a VALUE@site check proves that one value; others stay unproven."""
    text, problems = ls.generate(ls.Elf(ELF), "offs\tkSwarmLeftAt\t0x1118,0x1120\t\t0x1118@=1013:7\twin +1118 / +1120\n")
    assert problems == []
    assert "inline constexpr uint32_t kSwarmLeftAt[] = {0x1118, 0x1120};  // win +1118 / +1120" in text
    _text, problems = ls.generate(ls.Elf(ELF), "offs\tkSwarmLeftAt\t0x1118\t\t0x1120@=1013:7\t\n")
    assert len(problems) == 1 and "1120 is not in the bytes" in problems[0]
    _text, problems = ls.generate(ls.Elf(ELF), "offs\tkSwarmLeftAt\t0x1118\t\t0x1118\t\n")
    assert len(problems) == 1 and "VALUE@site" in problems[0]


def test_other_kinds():
    elf = ls.Elf(ELF)
    elf.rel[0x3010] = 0x1040  # what the loader writes into a vtable slot
    text, problems = ls.generate(elf, "fn\tCallee\tcallee\t16:9\t\t\nslot\tSlot\tg_var\t\tcallee\t\n"
                                      "ev\tProof\t-\t\t\twin 140001000\n")
    assert problems == []
    assert '"lin 1040", true, 9},' in text
    assert '{"Slot", kRvaSlot, kNoBytes, 8, "g_var", false, 0, 0x1040},' in text
    assert "constexpr uint32_t kRvaProof = 0xF0000003;" in text and '{"Proof", kRvaProof, nullptr, 0, "win 140001000"},' in text


def test_shared_constants():
    """Numbers that mean the same in both games come along; addresses and offsets never do."""
    windows = """constexpr uint32_t kStateDead = 0x800;  // a bit
constexpr uint32_t kRvaX = 1, kOffX = 2, kMine = 3;
inline constexpr int kA = 1, kB = 2;
constexpr size_t kXCopy = 7;
constexpr uint64_t kVaX = 0x140000000ull;
constexpr const char* kExeName = "Torment.exe";
"""
    assert ls.shared_constants(windows, {"kMine"}) == [
        "constexpr uint32_t kStateDead = 0x800;", "constexpr int kA = 1;", "constexpr int kB = 2;",
        "constexpr size_t kXCopy = 0;"]


def test_header_has_every_row():
    """Without the binary: the committed header lists what the .tsv lists, in order."""
    spec = [r for _n, r in ls.rows(open(ls.SPEC, encoding="utf-8").read())]
    header = open(ls.HEADER, encoding="utf-8").read()
    own = {r[1] for r in spec if r[0] == "off"}
    listed = re.findall(r'^    \{"(\w+)", kRva', header, re.M)
    assert listed == [r[1] for kinds in (("fn", "site", "ev"), ("slot",)) for r in spec if r[0] in kinds]
    assert re.findall(r"inline const uint64_t kVa(\w+) =", header) == [r[1] for r in spec if r[0] == "va"]
    assert [c for c in re.findall(r"^constexpr \w+ (k\w+) = ([^;]+);", header, re.M) if c[0] in own] == \
        [(r[1], r[2]) for r in spec if r[0] == "off"]
    offs = {r[1] for r in spec if r[0] == "offs"}
    assert [c for c in re.findall(r"^inline constexpr uint32_t (k\w+)\[\] = \{([^}]+)\};", header, re.M)
            if c[0] in offs] == [(r[1], ", ".join(r[2].split(","))) for r in spec if r[0] == "offs"]
    assert ls.SHA in header


@pytest.mark.skipif(not ls.find_exe(), reason="needs the Linux Torment (PSTF_LINUX_TORMENT)")
def test_against_the_binary():
    p = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "linux_symbols.py"), "--check"],
                       capture_output=True, text=True)
    assert p.returncode == 0, p.stdout + p.stderr


def test_calls_to_one_windows_function_go_to_one_linux_function():
    """SaveBuildSlotCall once pointed at a constructor while LoadBuildSlotCall had the right function: the game object got overwritten."""
    def read(path):
        with open(os.path.join(ROOT, path), encoding="utf-8") as f:
            return f.read()
    sym = read("src/engine/symbols.h")
    rva = {k: int(v, 16) for k, v in re.findall(r"kRva(\w+) = (0x[0-9A-Fa-f]+)", sym)}
    code = {k: bytes(int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{2})", v)) for k, v in re.findall(r"k(\w+)Bytes\[\] = \{([^}]*)\}", sym)}
    seen, calls = {}, 0
    for line in read("tools/linux_symbols.tsv").splitlines():
        p = line.split("\t")
        if p[0] != "site" or len(p) < 5 or not p[4].startswith(("call:", "jmp:")) or code.get(p[1], b"\0")[0] not in (0xE8, 0xE9):
            continue
        calls += 1
        callee = rva[p[1]] + 5 + int.from_bytes(code[p[1]][1:5], "little", signed=True)
        name = re.sub(r"C[12]E", "CE", p[4].split(":", 1)[1])  # both names of one constructor
        first = seen.setdefault(callee, (name, p[1]))
        assert first[0] == name, f"{p[1]} calls {name}, {first[1]} calls {first[0]}"
    assert calls > 60


# Hooked calls whose function calls the same thing again on Windows too, where that other call is left alone as well.
OTHER_CALL_ON_WINDOWS_TOO = {"FloatMsgCall", "ExamineFetchCall", "PortraitSelect", "HitFeedbackCall", "RenderActionsLine",
                             "FloatMsgOwnerCall", "EndScaledFlushCall"}


@pytest.mark.skipif(not ls.find_exe(), reason="needs the Linux Torment (PSTF_LINUX_TORMENT)")
def test_no_second_copy_of_a_hooked_call():
    """GCC writes one call of the source two or three times (one for each colour of a container's outline): each needs its row."""
    elf = ls.Elf(open(ls.find_exe(), "rb").read())
    code = sorted({a for a in elf.sym.values() if (elf.segment(a) or (0,) * 5)[4]})
    ours = {}  # (function, callee) -> {place: row}
    for _n, r in ls.rows(open(ls.SPEC, encoding="utf-8").read()):
        if r[0] == "site" and r[4].startswith("call:"):
            at = elf.at(r[2])
            ours.setdefault((code[bisect.bisect_right(code, at) - 1], elf.at(r[4][5:])), {})[at] = r[1]
    missed = {}
    for (start, callee), have in ours.items():
        body = elf.read(start, code[bisect.bisect_right(code, start)] - start)
        for m in re.finditer(rb"[\xE8\xE9]", body[:-4]):
            at = start + m.start()
            if at + 5 + struct.unpack_from("<i", body, m.start() + 1)[0] == callee and at not in have:
                missed.setdefault(next(iter(have.values())), []).append("%X" % at)
    assert set(missed) == OTHER_CALL_ON_WINDOWS_TOO, missed
    assert len(ours) > 60
