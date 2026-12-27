#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Pictures on a creature that run out by themselves within one round (op 369..373 with a timed duration under 5 s).

In a turn-based fight their end stamp must stay on world time (round_rules.h IsMomentPicture): on the round clock they loop until
their owner's next turn (Bone Charm). Lists every spell and item that has one, with the longest gameplay effect beside it.
  python -I tools/short_fx.py [REGEX] [--glows]    --glows: the colour glows and tints under 5 s as well
"""
import os, re, struct, sys

sys.path.append(os.path.dirname(os.path.abspath(__file__)))  # at the end: tools/re.py would shadow the stdlib's re
import ieres

PICTURES = {369, 370, 371, 372, 373}
GLOWS = {7, 8, 9, 50, 51, 52, 61, 353}
SHOW = PICTURES | GLOWS | {138, 140, 141, 174, 215, 347}
TIMED = {0, 3}  # limited; delayed, then limited
LIMIT = 5  # seconds: one round


def effects(name, ext):
  d = ieres.read(name, ext)
  if not d or len(d) < 0x72: return
  oext, n, ofeat, _, _ = struct.unpack_from("<IHIHH", d, 0x64)
  size = 0x38 if ext == "ITM" else 0x28
  for h in range(n):
    cnt, first = struct.unpack_from("<HH", d, oext + h * size + 0x1E)
    rows = []
    for i in range(cnt):
      o = ofeat + (first + i) * 0x30
      op = struct.unpack_from("<H", d, o)[0]
      dur = struct.unpack_from("<I", d, o + 14)[0]
      rows.append((op, d[o + 12], dur, d[o + 20:o + 28].split(b"\0")[0].decode("latin1")))
    yield h, rows


def main(a):
  want = GLOWS | PICTURES if "--glows" in a else PICTURES
  a = [x for x in a if x != "--glows"]
  rx = re.compile(a[0] if a else ".", re.I)
  names = {k for k in ieres.load_key() if k[1] in ("SPL", "ITM")}
  names |= {tuple(f.upper().rsplit(".", 1)) for f in os.listdir(os.path.join(ieres.GAME, "override"))
            if f.upper().endswith((".SPL", ".ITM"))}
  found = 0
  for n, e in sorted(names):
    if not rx.search(n): continue
    for h, rows in effects(n, e):
      hits = [r for r in rows if r[0] in want and r[1] in TIMED and 0 < r[2] < LIMIT]
      if not hits: continue
      found += 1
      game = max((r[2] for r in rows if r[0] not in SHOW and r[1] == 0), default=0)
      d = ieres.read(n, e)
      name = ieres.tlk(struct.unpack_from("<I", d, 0x0C if e == "ITM" else 0x08)[0])
      print(f"{n}.{e} h{h} {name}: " + ", ".join(f"op{o} {r or '-'} {s} s" for o, _, s, r in hits) + f" | effects {game} s")
      if e == "SPL": break
  print(f"{found} found")


if __name__ == "__main__":
  main(sys.argv[1:])
