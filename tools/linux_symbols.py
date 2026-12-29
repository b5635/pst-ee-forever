# SPDX-License-Identifier: GPL-2.0-or-later
"""Address table of the native Linux Torment: tools/linux_symbols.tsv + the binary -> src/engine/symbols_linux.h.

  python -I tools/linux_symbols.py [--exe FILE]           writes the header
  python -I tools/linux_symbols.py --check [--exe FILE]   exit 1 if a row does not hold or the header is behind

The binary keeps its symbol table, so rows name functions and variables; addresses and expected bytes come from the
file. Every site is checked: what it calls, which variable it reads, which offset is in its bytes. This is the Linux
side's pstf_verify; the library checks the same bytes again in memory before it uses them (core/patch.cpp)."""
import argparse
import hashlib
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SPEC = os.path.join(ROOT, "tools", "linux_symbols.tsv")
WINDOWS = os.path.join(ROOT, "src", "engine", "symbols.h")
HEADER = os.path.join(ROOT, "src", "engine", "symbols_linux.h")
SHA = "e615763edb57427e3efded67296c357e2563ee40ebc2aef929e1f180e1b5846e"
PLACES = (os.environ.get("PSTF_LINUX_TORMENT", ""),
          r"C:\GOG Games\Planescape Torment - Enhanced Edition\linux\Torment",
          "/opt/pstee-linux/data/noarch/game/Torment")


class BadRow(Exception):
    pass


def find_exe():
    return next((p for p in PLACES if p and os.path.isfile(p)), None)


class Elf:
    def __init__(self, data):
        self.d = data
        if data[:5] != b"\x7fELF\x02":
            raise BadRow("not a 64-bit ELF file")
        phoff, shoff = struct.unpack_from("<QQ", data, 0x20)
        phsize, phnum, shsize, shnum = struct.unpack_from("<HHHH", data, 0x36)
        self.loads = []  # (vaddr, file offset, file size, memory size, executable)
        for i in range(phnum):
            t, flags, off, va, _pa, fsz, msz, _al = struct.unpack_from("<IIQQQQQQ", data, phoff + i * phsize)
            if t == 1:
                self.loads.append((va, off, fsz, msz, bool(flags & 1)))
        sec = [struct.unpack_from("<IIQQQQIIQQ", data, shoff + i * shsize) for i in range(shnum)]
        self.sym = {}
        self.clash = set()
        for s in sec:
            if s[1] != 2:  # SHT_SYMTAB
                continue
            names = sec[s[6]][4]
            for o in range(s[4], s[4] + s[5], 24):
                nm, _info, _oth, shn, val, _sz = struct.unpack_from("<IBBHQQ", data, o)
                if not nm or not shn:
                    continue
                name = data[names + nm:data.index(b"\0", names + nm)].decode("latin1")
                if self.sym.setdefault(name, val) != val:
                    self.clash.add(name)

        self.rel = {}  # place -> the address the loader writes there (R_X86_64_RELATIVE)
        for s in sec:
            if s[1] != 4:  # SHT_RELA
                continue
            for o in range(s[4], s[4] + s[5], 24):
                place, info, add = struct.unpack_from("<QQq", data, o)
                if info & 0xFFFFFFFF == 8:
                    self.rel[place] = add

    def segment(self, rva):
        return next((s for s in self.loads if s[0] <= rva < s[0] + s[3]), None)

    def read(self, rva, n):
        s = self.segment(rva)
        if not s or rva - s[0] + n > s[2]:
            raise BadRow("%X is not in the file" % rva)
        o = s[1] + rva - s[0]
        return self.d[o:o + n]

    def at(self, where):
        """'symbol', 'symbol+hex' or '=hex' -> rva"""
        if where.startswith("="):
            return int(where[1:], 16)
        name, _, plus = where.partition("+")
        if name not in self.sym:
            raise BadRow("no symbol %s" % name)
        if name in self.clash:
            raise BadRow("symbol %s has several addresses" % name)
        return self.sym[name] + (int(plus, 16) if plus else 0)


def rows(text):
    for n, line in enumerate(text.splitlines(), 1):
        if not line.strip() or line.startswith("#"):
            continue
        f = (line.split("\t") + [""] * 6)[:6]
        yield n, [x.strip() for x in f]


def check_site(elf, rva, code, check):
    kind, _, arg = check.partition(":")
    if kind in ("call", "jmp"):
        if code[0] != (0xE8 if kind == "call" else 0xE9) or len(code) != 5:
            raise BadRow("not a 5-byte %s" % kind)
        to = rva + 5 + struct.unpack_from("<i", code, 1)[0]
        if to != elf.at(arg):
            raise BadRow("calls %X, not %s" % (to, arg))
    elif kind in ("rip", "rip-1", "rip-4"):
        imm = int(kind[4:] or 0)
        to = rva + len(code) + struct.unpack_from("<i", code, len(code) - imm - 4)[0]
        if to != elf.at(arg):
            raise BadRow("reaches %X, not %s" % (to, arg))
    elif kind == "disp":
        if struct.pack("<I", int(arg, 16)) not in code:
            raise BadRow("offset %s is not in its bytes" % arg)
    else:
        raise BadRow("unknown check %r" % check)


def check_offset(elf, value, sites):
    for site in filter(None, sites.split(",")):
        where, _, n = site.rpartition(":")
        code = elf.read(elf.at(where), int(n))
        if struct.pack("<I", value) not in code and not (value < 0x80 and value in code[-1:]):
            raise BadRow("%X is not in the bytes at %s" % (value, where))


def c_bytes(name, code):
    out, line = [], "inline constexpr uint8_t k%sBytes[] = {" % name
    pad = " " * len(line)
    for i, b in enumerate(code):
        item = "0x%02X" % b + ("};" if i == len(code) - 1 else ",")
        if len(line) + len(item) + 1 > 120:
            out.append(line.rstrip())
            line = pad
        line += item + ("" if i == len(code) - 1 else " ")
    return "\n".join(out + [line])


PLACED = re.compile(r"k(Rva|Va|Off|Vt|Vtbl)[A-Z]")  # differs per binary: needs a row of its own


def shared_constants(windows, taken):
    """Constants of symbols.h that hold for both games (bit masks, ids, sizes), as C++ lines, without the names in
    `taken`. Hook lengths (kXCopy, kXHookLen) count one binary's instructions: 0 here."""
    code = re.sub(r"//[^\n]*", "", windows)
    out = []
    for m in re.finditer(r"^(?:inline )?constexpr ([\w:]+(?: \w+)?) (k\w+ = [^;{]*);", code, re.M):
        for part in re.split(r",\s*(?=k\w+ = )", m[2]):
            name = part.split(" ", 1)[0]
            if name in taken or PLACED.match(name) or name.startswith(("kExe", "kImage", "kEntry")):
                continue
            if name.endswith(("Copy", "HookLen")):
                part = name + " = 0"  # InlineHook takes the row's own hook_len
            out.append("constexpr %s %s;" % (m[1], " ".join(part.split())))
    return out


EVIDENCE_RVA = 0xF0000000  # outside any image: a row that only proves something on Windows


def generate(elf, spec, windows=""):
    """-> (header text, [problem])"""
    problems, out, table, slots, seen = [], [], [], [], set()
    base_last = []
    for n, (kind, name, where, length, check, note) in rows(spec):
        try:
            if (kind, name) in seen:
                raise BadRow("listed twice")
            seen.add((kind, name))
            if kind == "off":
                value = int(where, 0)
                check_offset(elf, value, check)
                typ = "int" if name.startswith("kChannel") else "uint32_t"
                out.append("constexpr %s %s = %s;%s" % (typ, name, where, "  // " + note if note else ""))
                continue
            if kind == "offs":
                # Several candidate offsets for one field (where = comma list). check, if any, is a comma
                # list of VALUE@site entries: each proves that one value against the bytes at its site.
                # A value with no entry is an unproven candidate, kept for the runtime to sort out.
                values = [x.strip() for x in where.split(",") if x.strip()]
                if not values:
                    raise BadRow("no values")
                for entry in filter(None, check.split(",")):
                    value_s, at, site = entry.partition("@")
                    if not at or not site:
                        raise BadRow("check entry %r needs VALUE@site" % entry)
                    check_offset(elf, int(value_s, 0), site)
                out.append("inline constexpr uint32_t %s[] = {%s};%s" %
                           (name, ", ".join(values), "  // " + note if note else ""))
                continue
            if kind == "ev":
                rva = EVIDENCE_RVA + n
                out.append("constexpr uint32_t kRva%s = 0x%X;" % (name, rva))
                table.append('    {"%s", kRva%s, nullptr, 0, "%s"},' % (name, name, note.replace('"', "'")))
                continue
            rva = elf.at(where)
            seg = elf.segment(rva)
            if not seg:
                raise BadRow("%X is outside the image" % rva)
            if kind == "va":
                base_last.append("inline const uint64_t kVa%s = kImageBase + 0x%X;" % (name, rva))
                continue
            if kind == "rva":  # the edge of a range of code
                out.append("constexpr uint32_t kRva%s = 0x%X;%s" % (name, rva, "  // " + note if note else ""))
                continue
            if kind == "slot":
                to = elf.at(check)
                if elf.rel.get(rva) != to:
                    raise BadRow("holds %X, not %s" % (elf.rel.get(rva, 0), check))
                out.append("constexpr uint32_t kRva%s = 0x%X;" % (name, rva))
                slots.append('    {"%s", kRva%s, kNoBytes, 8, "%s", false, 0, 0x%X},' % (name, name, where, to))
                continue
            if kind not in ("fn", "site"):
                raise BadRow("unknown kind %r" % kind)
            if not seg[4]:
                raise BadRow("%X is not code" % rva)
            length, _, hook = length.partition(":")
            code = elf.read(rva, int(length))
            if hook and not 5 <= int(hook) <= len(code):
                raise BadRow("hook length %s: 5 to %d" % (hook, len(code)))
            if check:
                check_site(elf, rva, code, check)
            if note:
                out.append("// " + note)
            out.append(c_bytes(name, code))
            out.append("constexpr uint32_t kRva%s = 0x%X;" % (name, rva))
            table.append('    {"%s", kRva%s, k%sBytes, sizeof k%sBytes, "lin %X"%s},' %
                         (name, name, name, name, rva, ", true, %s" % (hook or 0) if kind == "fn" else ""))
        except (BadRow, ValueError, IndexError) as e:
            problems.append("linux_symbols.tsv:%d %s: %s" % (n, name, e))
    taken = {nm for _k, nm in seen}
    out += ["// The same in both games, copied from symbols.h."] + shared_constants(windows, taken)
    text = """// SPDX-License-Identifier: GPL-2.0-or-later
// Generated by tools/linux_symbols.py from tools/linux_symbols.tsv and the Linux Torment. Do not edit: change the
// .tsv and run the script. Same names as symbols.h (Torment.exe); included from there with PSTF_LINUX_GAME.
#pragma once
#include <cstddef>
#include <cstdint>

#include "engine/symbol.h"
#include "platform/game_base.h"

namespace pstf::sym {

constexpr const char* kExeName = "Torment";
constexpr const char* kExeSha256 =
    "%s";

%s

// The game is position independent: its place is known only at run time.
inline const uint64_t kImageBase = plat::GameBase();
%s

inline constexpr Symbol kAll[] = {
%s
};

// Places in the game's data: vtable slots. The loader writes them, so what they point at is checked, not their bytes.
inline constexpr uint8_t kNoBytes[8] = {};
inline constexpr Symbol kData[] = {
%s
};

}  // namespace pstf::sym
""" % (hashlib.sha256(elf.d).hexdigest(), "\n".join(out), "\n".join(base_last), "\n".join(table), "\n".join(slots))
    return text, problems


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default=find_exe())
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    if not a.exe:
        sys.exit("no Linux Torment found: --exe FILE or PSTF_LINUX_TORMENT")
    data = open(a.exe, "rb").read()
    if hashlib.sha256(data).hexdigest() != SHA:
        sys.exit("%s is not the Linux Torment of GOG 3.2.2.0" % a.exe)
    text, problems = generate(Elf(data), open(SPEC, encoding="utf-8").read(),
                              open(WINDOWS, encoding="utf-8").read())
    if not problems and a.check and open(HEADER, encoding="utf-8").read() != text:
        problems.append("src/engine/symbols_linux.h is behind: run python -I tools/linux_symbols.py")
    for p in problems:
        print("FAIL " + p)
    if problems:
        sys.exit(1)
    if not a.check:
        with open(HEADER, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    print("linux symbols: %d rows hold" % sum(1 for _ in rows(open(SPEC, encoding="utf-8").read())))


if __name__ == "__main__":
    main()
