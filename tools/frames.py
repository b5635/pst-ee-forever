# SPDX-License-Identifier: GPL-2.0-or-later
"""How smooth the game ran, from the frame recordings of PSTF_PerfRecord (tools/frame_bench.ps1).

  python -I tools/frames.py DIR [DIR2]        one row per place and phase; two folders = before -> after
  python -I tools/frames.py DIR --why [N]     what the slow frames were made of (the N costliest rows, default 12)
  python -I tools/frames.py DIR --worst [N]   the N longest frames with their costs
  python -I tools/frames.py DIR --samples [N] recordings of `frame_bench.ps1 -Sample`: which functions the N longest frames were in
                                              (ms with the function on the stack; the build must be the one that ran)

fps = average, low = frame rate of the slowest 1 % of the frames, p50/p99/max = frame time in ms, slow = frames per minute
longer than 1.5 x the typical one and 10 ms, hitch = frames per minute over 25 ms.
"""
import csv
import pathlib
import sys
from collections import defaultdict


def load(folder):
    out = defaultdict(list)
    for f in sorted(pathlib.Path(folder).glob("*.csv")):
        place, phase = f.stem.split(".")[:2]
        with open(f, newline="", encoding="utf-8", errors="replace") as fh:
            for r in csv.DictReader(fh):
                if not r.get("tick"):
                    continue  # a line cut off by the game's end
                costs = {}
                for part in (r["costs"] or "").split(";"):
                    name, eq, ms = part.rpartition("=")
                    if eq and ms:
                        costs[name] = float(ms)
                out[place, phase].append((float(r["ms"]), float(r["engine_ms"]), float(r["ours_ms"]), r["tick"] == "1", costs))
    return out


def quantile(sorted_ms, q):
    return sorted_ms[min(len(sorted_ms) - 1, int(q * len(sorted_ms)))]


def slow_limit(ms):
    return max(10.0, 1.5 * quantile(sorted(ms), 0.5))


def stats(rows):
    ms = sorted(r[0] for r in rows)
    total = sum(ms)
    n = max(1, len(ms) // 100)
    limit = slow_limit(ms)
    per_min = 60000.0 / total
    return {"fps": 1000.0 * len(ms) / total, "low": 1000.0 * n / sum(ms[-n:]), "p50": quantile(ms, 0.5), "p99": quantile(ms, 0.99),
            "max": ms[-1], "slow": per_min * sum(m > limit for m in ms), "hitch": per_min * sum(m > 25.0 for m in ms)}


COLS = ("fps", "low", "p50", "p99", "max", "slow", "hitch")


def table(folders):
    data = [load(f) for f in folders]
    keys = [k for k in data[0] if all(d.get(k) for d in data)]
    width = 8 if len(data) == 1 else 15
    print(f"{'place':10} {'phase':7}" + "".join(f"{c:>{width}}" for c in COLS))
    for k in keys + [("ALL", "")]:
        rows = [d[k] if k in d else [r for key in keys for r in d[key]] for d in data]
        s = [stats(r) for r in rows]
        print(f"{k[0]:10} {k[1]:7}" + "".join(f"{' > '.join(f'{x[c]:.1f}' for x in s):>{width}}" for c in COLS))


def why(folder, top):
    for key, rows in load(folder).items():
        limit = slow_limit([r[0] for r in rows])
        slow, rest = [r for r in rows if r[0] > limit], [r for r in rows if r[0] <= limit]
        ticks = [r for r in rows if r[3]]
        print(f"\n{key[0]} {key[1]}: {len(rows)} frames, {len(slow)} over {limit:.1f} ms ({sum(r[3] for r in slow)} of them world ticks); "
              f"world tick {mean(ticks, 1):.2f} ms of engine frame, others {mean([r for r in rows if not r[3]], 1):.2f}")
        names = {n for r in rows for n in r[4]}
        cost = lambda part, n: sum(r[4].get(n, 0.0) for r in part) / max(1, len(part))
        for n in sorted(names, key=lambda n: -cost(slow or rows, n))[:top]:
            print(f"   {n:52} slow {cost(slow, n):7.2f} ms   other {cost(rest, n):6.2f} ms")


def mean(rows, i):
    return sum(r[i] for r in rows) / max(1, len(rows))


def worst(folder, top):
    rows = [(r, k) for k, v in load(folder).items() for r in v]
    for (ms, eng, ours, tick, costs), k in sorted(rows, key=lambda x: -x[0][0])[:top]:
        parts = ", ".join(f"{n} {c:.1f}" for n, c in sorted(costs.items(), key=lambda x: -x[1])[:5] if c >= 0.5)
        print(f"{k[0]:10} {k[1]:7} {ms:7.1f} ms engine {eng:6.1f} ours {ours:6.1f} {'tick' if tick else 'draw'}  {parts}")


def samples(folder, top):
    sys.path.insert(0, str(pathlib.Path(__file__).parent))
    import crash
    sym = crash.Symbols([(0x140000000, 1 << 30, "Torment.exe"), (0x180000000, 1 << 28, "pst_forever.dll")])
    frames = []
    for txt in pathlib.Path(folder).glob("*.txt"):
        with open(txt.with_suffix(".csv"), newline="", encoding="utf-8", errors="replace") as fh:
            for r in csv.DictReader(fh):
                if r.get("tick"):
                    frames.append((float(r["ms"]), float(r["t_ms"]), txt))
    seen = {}
    for ms, start, txt in sorted(frames, reverse=True)[:top]:
        lines = seen.setdefault(txt, txt.read_text().splitlines())
        inside = [ln.split() for ln in lines if ln and start <= float(ln.split()[0]) <= start + ms]
        count, tops = defaultdict(int), defaultdict(int)
        for parts in inside:
            names = [sym.name((0x140000000 if a[0] == "E" else 0x180000000) + int(a[1:], 16)).rsplit("+", 1)[0] for a in parts[1:] if a != "?"]
            for n in set(names):
                count[n] += 1
            if names:
                tops[("(driver/system) < " if parts[1] == "?" else "") + names[0]] += 1
        each = ms / max(1, len(inside))
        print(f"\n{txt.stem} at {start:.0f} ms: {ms:.1f} ms, {len(inside)} samples")
        print("   in:    " + "; ".join(f"{n} {c * each:.1f}" for n, c in sorted(tops.items(), key=lambda x: -x[1])[:6]))
        print("   under: " + "; ".join(f"{n} {c * each:.1f}" for n, c in sorted(count.items(), key=lambda x: -x[1])[:26]))


def main(argv):
    folders = [a for a in argv if not a.startswith("--") and not a.isdigit()]
    n = next((int(a) for a in argv if a.isdigit()), 0)
    if not folders:
        sys.exit(__doc__)
    if "--why" in argv:
        why(folders[0], n or 12)
    elif "--worst" in argv:
        worst(folders[0], n or 30)
    elif "--samples" in argv:
        samples(folders[0], n or 12)
    else:
        table(folders[:2])


if __name__ == "__main__":
    main(sys.argv[1:])
