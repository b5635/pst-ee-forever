# SPDX-License-Identifier: GPL-2.0-or-later
"""Run the duration audit's runbook rows (docs/DURATION_AUDIT_RUNBOOK.md 3.6) in one mode.

  python -I tools/duration_batch.py --mode tb
  python -I tools/duration_batch.py --mode rt --only 1,2,3
  python -I tools/duration_batch.py --mode vanilla --from 40 --to 50
  python -I tools/duration_batch.py --mode tb --dry-run

Each row runs in its own PowerShell process (the tool's `exit` must not end the batch), the game is driven by
tools\\duration_follow.ps1 and the result is appended to build\\duration\\batch_<mode>.tsv:
  row, res, mode, exit, last line of the tool's output file, output file
The rows whose note says BLOCKED, needs a foe caster, or do not run are skipped unless --include-blocked.
"""
import argparse
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RUNBOOK = ROOT / "docs" / "DURATION_AUDIT_RUNBOOK.md"
OUT = ROOT / "build" / "duration"
ROW = re.compile(r"^\|\s*(\d+)\s*\|\s*(\w+)\s*\|\s*(\d+)\s*\|\s*`([^`]+)`\s*\|\s*(.*?)\s*\|$")


def rows():
    """[(row, res, turns, command, note)] from the runbook's 3.6 table."""
    out = []
    for line in RUNBOOK.read_text(encoding="utf-8").splitlines():
        m = ROW.match(line)
        if m:
            out.append((int(m.group(1)), m.group(2), int(m.group(3)), m.group(4), m.group(5)))
    return out


def skipped(note):
    return any(k in note for k in ("BLOCKED", "needs a foe caster", "do not run"))


def selected(args):
    if args.only:
        only = {int(x) for x in args.only.split(",") if x.strip()}
    else:
        only = set()
    for row, res, turns, cmd, note in rows():
        if only and row not in only:
            continue
        if args.from_row and row < args.from_row:
            continue
        if args.to_row and row > args.to_row:
            continue
        if skipped(note) and not args.include_blocked:
            yield row, res, turns, cmd, note, True
        else:
            yield row, res, turns, cmd, note, False


def owner_of(cmd):
    m = re.search(r"-Owner\s+(\S+)", cmd)
    return m.group(1) if m else "self"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--mode", choices=("tb", "rt", "vanilla"), default="tb")
    ap.add_argument("--only", default="", help="comma-separated row numbers")
    ap.add_argument("--from", dest="from_row", type=int, default=0)
    ap.add_argument("--to", dest="to_row", type=int, default=0)
    ap.add_argument("--include-blocked", action="store_true")
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--timeout", type=int, default=2400, help="seconds per row")
    ap.add_argument("--rt-seconds", type=int, default=520, help="rt and vanilla: give up on an effect after N game seconds")
    ap.add_argument("--fps", type=int, default=0, help="rt and vanilla: the game's Maximum Frame Rate for the run. The world "
                    "steps at half of it and every time in the row files is in world ticks, so 160 is the same row in a quarter of the time")
    args = ap.parse_args()

    OUT.mkdir(parents=True, exist_ok=True)
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(errors="replace")
    todo = list(selected(args))
    if not todo:
        sys.exit("duration_batch: no rows selected")
    if args.dry_run:
        for row, res, turns, cmd, note, skip in todo:
            print(f"{row:2} {res:8} {turns:2} {'SKIP' if skip else 'RUN '} {cmd}")
        return 0

    summary = OUT / f"batch_{args.mode}.tsv"
    header = not summary.exists()
    with summary.open("a", encoding="utf-8", newline="") as f:
        if header:
            f.write("row\tres\tmode\texit\tlast\tfile\n")
    bad = 0
    ran = 0
    for row, res, turns, cmd, note, skip in todo:
        if skip:
            print(f"{row:2} {res:8} SKIP ({note})", flush=True)
            continue
        ran += 1
        tmp = ROOT / "build" / "tmp"
        tmp.mkdir(parents=True, exist_ok=True)
        extra = "" if args.mode == "tb" or "-RtSeconds" in cmd else f" -RtSeconds {args.rt_seconds}"
        child = tmp / f"duration_batch_{row}_{args.mode}.ps1"
        run = f"{cmd} -Mode {args.mode}{extra}"
        if args.fps and args.mode != "tb":  # per row: around the whole batch it would hold the game lock its rows wait for
            run = f"tools\\with_option.ps1 -Set 'Program Options/Maximum Frame Rate={args.fps}' -Run {{ {run} }}"
        child.write_text(
            f"Set-Location '{ROOT}'\n{run}\nexit $LASTEXITCODE\n",
            encoding="utf-8",
        )
        log = OUT / f"run_{row}_{args.mode}.log"
        with log.open("w", encoding="utf-8", newline="") as out:
            p = subprocess.run(
                ["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(child)],
                cwd=str(ROOT), stdout=out, stderr=subprocess.STDOUT, timeout=args.timeout,
            )
        out_file = OUT / f"{res}.{owner_of(cmd)}.{args.mode}.txt"
        last = ""
        if out_file.exists():
            lines = [x.strip().lstrip("\ufeff") for x in out_file.read_text(encoding="utf-8-sig").splitlines() if x.strip()]
            last = lines[-1] if lines else ""
        ok = p.returncode == 0 and last == "DONE"
        if not ok:
            bad += 1
        with summary.open("a", encoding="utf-8", newline="") as f:
            f.write(f"{row}\t{res}\t{args.mode}\t{p.returncode}\t{last}\t{out_file.relative_to(ROOT)}\n")
        print(f"{row:2} {res:8} {args.mode:7} exit {p.returncode} {last[:100]}", flush=True)
    print(f"duration_batch: {ran} row(s) run in {args.mode}, {bad} with ERROR/DONE not reached; summary {summary}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
