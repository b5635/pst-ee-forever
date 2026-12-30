# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/frames.py: the numbers it makes of a frame recording (PSTF_PerfRecord)."""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def record(path, frames):
    rows = ["t_ms,ms,engine_ms,ours_ms,tick,costs"]
    t = 0.0
    for ms, costs in frames:
        t += ms
        rows.append(f'{t:.2f},{ms},{ms},0,1,"{costs}"')
    rows.append("99")  # the game ended in the middle of a line
    path.write_text("\n".join(rows), encoding="utf-8")


def run(*args):
    r = subprocess.run([sys.executable, "-I", str(ROOT / "tools" / "frames.py"), *map(str, args)], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    return r.stdout


def test_table_and_compare(tmp_path):
    a, b = tmp_path / "a", tmp_path / "b"
    a.mkdir(), b.mkdir()
    record(a / "hive.fight.1.csv", [(6.0, "x=1.0")] * 199 + [(30.0, "(menus drawn)=20.0;a, b=2.0")])
    record(b / "hive.fight.1.csv", [(6.0, "x=1.0")] * 200)
    row = [line for line in run(a).splitlines() if line.startswith("hive")][0].split()
    # 200 frames in 1224 ms; the slowest 1 % = 2 frames in 36 ms; one frame over 25 ms in 1.224 s
    assert row == ["hive", "fight", "163.4", "55.6", "6.0", "6.0", "30.0", "49.0", "49.0"]
    both = [line for line in run(a, b).splitlines() if line.startswith("hive")][0]
    assert "163.4 > 166.7" in both and "49.0 > 0.0" in both


def test_worst_keeps_names_with_commas(tmp_path):
    record(tmp_path / "hive.walk.1.csv", [(6.0, "x=1.0")] * 20 + [(30.0, "(menus drawn)=20.0;a, b=2.0")])
    first = run(tmp_path, "--worst", 1)
    assert "(menus drawn) 20.0" in first and "a, b 2.0" in first
