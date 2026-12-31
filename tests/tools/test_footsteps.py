# SPDX-License-Identifier: GPL-2.0-or-later
"""[sound] footsteps: every step the engine can ask for is shipped, outside override\\ (there the switch could not turn them off), and
both packages and both deploy scripts put them where the DLL looks (tools/footsteps.py, src/modules/sound/footsteps.cpp)."""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SOUNDS = os.path.join(ROOT, "data", "footsteps")


def read(*path):
    with open(os.path.join(ROOT, *path), encoding="utf-8") as f:
        return f.read()


def test_every_step_is_shipped():
    p = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "footsteps.py"), "check"], capture_output=True, text=True)
    assert p.returncode == 0, p.stdout
    assert "139 sounds, 0 problems" in p.stdout


def test_sounds_are_ogg():
    for f in os.listdir(SOUNDS):
        with open(os.path.join(SOUNDS, f), "rb") as h:
            assert h.read(4) == b"OggS", f


def test_all_steps_come_from_icewind_dale():
    script = read("tools", "footsteps.py")
    floors = script[script.index("FLOORS = {"):script.index("# The armour")]
    assert floors.count("(IWD,") == 6
    assert "(BG2" not in floors
    assert "Baldur" not in script


def test_armor_is_what_the_hit_sounds_go_by():
    rules = read("src", "modules", "sound", "footstep_logic.h")
    body = rules[rules.index("constexpr char ArmorLetter"):rules.index("constexpr char FloorLetter")]
    have = {}
    for cases, letter in re.findall(r"((?:case \d+:[^\n]*?\s*)+)return '(\w)';", re.sub(r"//.*", "", body)):
        have.update({int(n): letter for n in re.findall(r"case (\d+)", cases)})
    rows = [line.split("\t") for line in read("data", "hitarmor.tsv").splitlines() if line[:1].isdigit()]
    assert have == {int(a): {"1": "C", "2": "P", "7": "P"}[arm] for a, arm, *_ in rows if arm in "127"}


def test_none_in_override():
    assert not [f for f in os.listdir(os.path.join(ROOT, "data", "override")) if f.upper().startswith("WAL_") or re.fullmatch(r"PFS[SWDGTA][CP]?\d\.WAV", f.upper())]


def test_the_files_go_where_the_dll_looks():
    dll = read("src", "modules", "sound", "footsteps.cpp")
    assert '"install:/pst_forever/assets/footsteps"' in dll
    assert "Put 'data\\footsteps\\*' 'pst_forever\\assets\\footsteps'" in read("tools", "package.ps1")
    assert "Join-Path $data 'assets\\footsteps'" in read("tools", "deploy.ps1")
    assert 'to pst_forever/assets/footsteps "$d"/footsteps/*' in read("tools", "linux", "deploy.sh")


def test_on_by_default():
    assert "\nfootsteps=1\n" in read("data", "pst_forever.ini").replace("\r\n", "\n")
