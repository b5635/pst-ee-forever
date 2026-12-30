# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/duration_check.py: the verdicts on made-up row files, and that the plan names a turn for the spells it must."""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import duration_check as dc  # noqa: E402


def tb(icons, end=None, att=None):
    out = ["STEP cast-turn on=1 icon=r%d state=0 hp=1 stats=[]" % icons[0]]
    for k, n in enumerate(icons[1:], 1):
        out.append("STEP own-turn %d on=1 icon=r%d state=0 hp=1 hits=0 acted=0 lost=0 stats=[] att=[]" % (k, n))
    if end:
        out.append("END own-turn %d" % end)
        out.append("ATT at the end [%s]" % (att or ""))
    return out + ["DONE"]


def test_turn_based():
    good = tb([3, 3, 2, 1], 4)
    assert dc.judge_tb(good, 4, 5)[0] == "ok"
    assert dc.judge_tb(good, 5, 5)[0] == "FAIL"  # a turn early
    assert dc.judge_tb(tb([3, 3, 1], 3), 3, 5)[0] == "FAIL"  # two rounds off at once
    assert dc.judge_tb(tb([3, 3, 2, 1]), 4, 5)[0] == "FAIL"  # never ended
    assert dc.judge_tb(tb([9, 9, 8, 7]), 10, 3)[0] == "ok"  # a long one, watched for three turns
    assert dc.judge_tb(good[:-1], 4, 5)[0] == "FAIL"  # the run was cut
    other = good[:2] + ["STEP other-turn Morte on=1 icon=r2 hp=1"] + good[2:]
    assert dc.judge_tb(other, 4, 5)[0] == "FAIL"  # lost a round in another's turn


def test_pictures_end_with_the_effect():
    assert dc.judge_tb(tb([1, 1], 2, "13:75;"), 2, 5)[0] == "FAIL"
    assert dc.judge_tb(tb([1, 1], 2, "255:75;5:1;"), 2, 5)[0] == "ok"


def test_renewed_protection():
    assert dc.judge_tb(tb([1, 1, 1, 1], 4), 4, 5)[0] == "ok"  # Globe of Invulnerability
    assert dc.judge_tb(tb([1, 1, 1, 1], 4), 5, 5)[0] == "FAIL"


def test_real_time():
    run = ["RT 0.7 on=1 icon=r1", "RT 30.7 on=0 icon=none", "DONE"]
    assert dc.judge_rt(run, 30)[0] == "ok"
    assert dc.judge_rt(run, 25)[0] == "FAIL"
    assert dc.judge_rt(["RT 0.7 on=0", "DONE"], 30)[0] == "FAIL"
    # Halo: no icon in real time, its AC is the mark
    halo = ["RT 0.1 on=0 icon=none hp=9 stats=[8]", "RT 2.5 on=0 icon=none hp=9 stats=[10]", "RT 282.5 on=0 icon=none hp=9 stats=[8]", "DONE"]
    assert dc.judge_rt(halo, 280)[0] == "ok"


def test_plan_names_the_turns():
    want = dc.expected(dc.PLAN.read_text(encoding="utf-8"))
    assert want["SPPR101"] == (7, 30)
    assert want["SPPR103"][0] == 7
