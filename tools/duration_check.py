# SPDX-License-Identifier: GPL-2.0-or-later
"""Judges the duration audit's row files (build/duration/<RES>.<owner>.<mode>.txt) against docs/DURATION_AUDIT_PLAN.md 4.9.

  python -I tools/duration_check.py [--mode tb|rt|vanilla] [--dir DIR] [--only 1,2] [--all]

One line per row of the runbook's 3.6 table: ok, FAIL, LOOK (nothing to judge by itself: a person reads the file), or
NONE (no file). Turn-based: the effect ends at the turn the plan names, the icon loses exactly one round at each of its
owner's turn starts and none in anybody else's turn. Real time: the effect ends at the plan's second.
"""
import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import duration_batch as batch  # noqa: E402

PLAN = batch.ROOT / "docs" / "DURATION_AUDIT_PLAN.md"
STEP = re.compile(r"^STEP (cast-turn|own-turn (\d+)|other-turn .*?) on=(\d) icon=(r(\d+)|none|\S+)")
END = re.compile(r"^END (own-turn (\d+)|other-turn .*|\S.*)")


def expected(text):
    """{RES: (turn the effect is gone at or None, seconds or None)} from the plan's 4.9 tables."""
    out = {}
    for block in re.split(r"^#### ", text, flags=re.M)[1:]:
        res = block.split()[0]
        turn = re.search(r"^\| Start of (?:its|the caster's) turn (\d+)([^|]*)\|", block, re.M)
        lasts = re.search(r"\*\*Lasts:\*\* (\d+) (s|min)\b", block)
        out[res] = (int(turn.group(1)) if turn else None,
                    int(lasts.group(1)) * (60 if lasts.group(2) == "min" else 1) if lasts else None)
    return out


def leftover(lines):
    """What is still attached to the owner when its effect has gone (D5): "kind:ticks" with more than 2 ticks to go. Plain
    pictures (255) and the companions' own lasting ones (no end: 0 ticks) are listed in the file but not counted."""
    for line in lines:
        m = re.match(r"^ATT at the end \[(.*)\]$", line)
        if m:
            parts = [p.split(":") for p in m.group(1).split(";") if p]
            return [":".join(p) for p in parts if p[0] != "255" and int(p[1]) > 2]
    return []


def judge_tb(lines, gone, turns):
    """(verdict, why) of one turn-based file."""
    if not lines or lines[-1] != "DONE":
        return "FAIL", lines[-1] if lines else "empty file"
    why, own, last, cast_on, end = [], {}, None, None, None
    for line in lines:
        m = STEP.match(line)
        if m:
            icon = int(m.group(5)) if m.group(5) else None
            if m.group(1) == "cast-turn":
                cast_on, last = m.group(3) == "1", icon
            elif m.group(2):
                k = int(m.group(2))
                if icon is not None:
                    own[k] = icon
                last = icon
            elif icon is not None and last is not None and icon != last:
                why.append(f"{m.group(1)}: icon r{last} -> r{icon} in another's turn")
                last = icon
        m = END.match(line)
        if m and end is None:
            end = int(m.group(2)) if m.group(2) else m.group(1)
    if leftover(lines):
        why.append("still attached after the effect went: " + " ".join(leftover(lines)))
    keys = sorted(own)
    # A protection its spell object renews every round (the globe) shows r1 to the end; the plan's turn judges that one.
    steady = len(keys) > 1 and set(own.values()) == {1} and gone is not None and end == gone
    for a, b in zip(keys, keys[1:]):
        if b == a + 1 and own[a] - own[b] != 1 and not steady:
            why.append(f"own turn {b}: icon r{own[a]} -> r{own[b]}")
    if end is None:
        if gone is not None and turns >= gone:
            why.append(f"no END (plan: own turn {gone})" + ("" if cast_on or own else ", never on"))
    elif gone is None:
        return ("FAIL" if why else "LOOK"), "; ".join(why + [f"END {end}, the plan names no turn"])
    elif end != gone:
        why.append(f"END {end}, plan: own turn {gone}")
    if why:
        return "FAIL", "; ".join(why)
    if gone is None or (end is None and not own):
        return "LOOK", "no turn or no icon to judge"
    return "ok", f"END own-turn {end}" if end else f"r{own[keys[0]]} down to r{own[keys[-1]]} in {len(keys)} turns"


def span(rows, is_on):
    """(second it came on, second it was gone for good) of the rows."""
    on, off = None, None
    for r in rows:
        if is_on(r):
            on, off = (r[0] if on is None else on), None
        elif on is not None and off is None:
            off = r[0]
    return on, off


def judge_rt(lines, seconds):
    """(verdict, why, second the effect went) of one real-time file."""
    if not lines or lines[-1] != "DONE":
        return "FAIL", lines[-1] if lines else "empty file", None
    rows = []
    for line in lines:
        m = re.match(r"^RT ([\d.]+)s? on=(\d).*?(?: stats=\[(.*?)\])?$", line)
        if m:
            rows.append((float(m.group(1)), m.group(2) == "1", m.group(3)))
    # A changed stat counts too: Halo and Prayer have no icon in real time, and any spell's icon goes a little before its
    # last tick. A stat still changed when the file ends (the aura's last pulse) leaves the icon to judge by.
    on, off = span(rows, lambda r: r[1] or r[2] != rows[0][2])
    if off is None:
        on, off = span(rows, lambda r: r[1]) if any(r[1] for r in rows) else (on, off)
    if on is None:
        return "FAIL", "never on", None
    if off is None:
        return "LOOK", f"on at {on} s, still on at the end", None
    if seconds is None:
        return "LOOK", f"on {on} s, off {off} s", off
    ok = abs(off - on - seconds) <= 1.1
    return ("ok" if ok else "FAIL"), f"on {on} s, off {off} s, plan {seconds} s", off


def read(path):
    return [x.strip() for x in path.read_text(encoding="utf-8-sig").splitlines() if x.strip()]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--mode", choices=("tb", "rt", "vanilla"), default="tb")
    ap.add_argument("--dir", default=str(batch.OUT))
    ap.add_argument("--only", default="")
    ap.add_argument("--all", action="store_true", help="the ok rows too")
    args = ap.parse_args()
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(errors="replace")
    want = expected(PLAN.read_text(encoding="utf-8"))
    only = {int(x) for x in args.only.split(",") if x.strip()}
    count = {}
    for row, res, turns, cmd, note in batch.rows():
        if only and row not in only:
            continue
        path = Path(args.dir) / f"{res}.{batch.owner_of(cmd)}.{args.mode}.txt"
        gone, seconds = want.get(res, (None, None))
        if not path.exists():
            verdict, why = "NONE", note
        elif args.mode == "tb":
            verdict, why = judge_tb(read(path), gone, turns)
        else:
            verdict, why, _ = judge_rt(read(path), seconds)
        count[verdict] = count.get(verdict, 0) + 1
        if args.all or verdict != "ok":
            print(f"{row:2} {res:8} {batch.owner_of(cmd):6} {verdict:5} {why}")
    print(", ".join(f"{n} {v}" for v, n in sorted(count.items())))
    return 1 if count.get("FAIL") else 0


if __name__ == "__main__":
    sys.exit(main())
