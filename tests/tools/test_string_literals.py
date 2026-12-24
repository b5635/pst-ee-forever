# SPDX-License-Identifier: GPL-2.0-or-later
"""MSVC limits: one string literal (a raw R"..(..).." one too) may hold at most 16380 characters before concatenation (error C2026),
and adjacent literals joined together at most 65535 bytes (C1091). g++ and clang have no such limit, so code built and tested on Linux
can still fail the Windows build: split a long Lua or menu text into several `m += R"LUA(...)LUA";` pieces.

The count here is the bytes in the source, with a carriage return for every line end (a Windows checkout can have CRLF), and a
margin below the limit."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SKIP = ("third_party", "resources", "build", ".git")
ONE, JOINED = 16000, 65000
RAW = re.compile(r'(?:u8|u|U|L)?R"([^()\\ ]{0,16})\(')


def _literals(text):
    """(line, size counted as on Windows, joined to the one before) for every string literal outside comments."""
    i, n, last = 0, len(text), -1
    while i < n:
        if text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
            continue
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            i = n if j < 0 else j + 2
            continue
        c = text[i]
        m = RAW.match(text, i)
        if m and (i == 0 or not (text[i - 1].isalnum() or text[i - 1] == "_")):
            end = text.find(")" + m.group(1) + '"', m.end())
            body = text[m.end():end]
            joined = last >= 0 and text[last:i].strip() == ""
            yield text.count("\n", 0, i) + 1, len(body.encode("utf-8")) + body.count("\n"), joined
            i = last = end + len(m.group(1)) + 2
            continue
        if c in "'\"":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            if c == '"':
                body = text[i + 1:j]
                joined = last >= 0 and text[last:i].strip() == ""
                yield text.count("\n", 0, i) + 1, len(body.encode("utf-8")), joined
                last = j + 1
            i = j + 1
            continue
        i += 1


def _sources():
    for p in sorted(ROOT.rglob("*")):
        if p.suffix in (".h", ".hpp", ".cpp", ".inl", ".inc") and not any(s in p.relative_to(ROOT).parts for s in SKIP):
            yield p


def test_no_string_literal_is_too_long_for_msvc():
    bad = []
    for p in _sources():
        run, start = 0, 0
        for line, size, joined in _literals(p.read_text(encoding="utf-8", errors="replace")):
            if size > ONE:
                bad.append(f"{p.relative_to(ROOT)}:{line}: one literal of {size} characters (MSVC C2026 at 16380)")
            run, start = (run + size, start) if joined else (size, line)
            if run > JOINED:
                bad.append(f"{p.relative_to(ROOT)}:{start}: joined literals of {run} bytes (MSVC C1091 at 65535)")
                run = 0
    assert not bad, "\n".join(bad)


def test_the_check_sees_a_long_one():
    text = 'std::string s = R"LUA(' + "x" * (ONE + 1) + ')LUA";\n// "' + "y" * (ONE + 1) + '"\n'
    sizes = [size for _, size, _ in _literals(text)]
    assert sizes == [ONE + 1]  # the one in the comment is not a literal
