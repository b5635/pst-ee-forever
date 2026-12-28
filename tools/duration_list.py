# SPDX-License-Identifier: GPL-2.0-or-later
"""Every effect with a duration or a delay in the game's SPL, ITM and EFF files, sorted into the timing classes of
docs/DURATION_AUDIT_PLAN.md (section 2), so the audit covers all of them and not only the player spells.

  python -I tools/duration_list.py summary          counts per class and per kind (player spell, other spell, item, EFF)
  python -I tools/duration_list.py tsv [OUT]        one row per timed feature (default docs/duration_audit.tsv)
  python -I tools/duration_list.py show RES         the rows of one SPL/ITM/EFF

A row: kind, resref, header (-1 = global/cast feature, ITM header n = ability n), opcode, timing, duration (seconds;
timing 10: ticks), resource, class, rule, name. The class decides which rows of the plan's section 4 apply; the rule
is the plan's section 2 rule id. classify() is pure (tests/tools/test_duration_list.py checks it without the game).
Effects with no time at all (instant, permanent, equipped) are left out unless `--all` is given."""
import importlib.util, os, struct, sys

_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(_ROOT, "docs", "duration_audit.tsv")

# = src/modules/tbc/round_rules.h IsPresentationOpcode (the test compares them)
PRESENTATION = {7, 8, 9, 50, 51, 52, 61, 138, 140, 141, 174, 215, 347, 353, 369, 370, 371, 372, 373}
# STATE bits that take a turn away or hand it to the engine's AI (round_rules.h kLoseTurnStates, kEngineDrivenStates)
DISABLE = {3: "berserk", 5: "charm", 24: "panic", 39: "sleep", 45: "stun", 74: "blind", 76: "feeblemind",
           109: "paralyse", 128: "confusion", 157: "web", 175: "hold", 185: "hold", 356: "stop actions"}
# effects that act again and again while they last (one pulse per owner round in a fight)
PERIODIC = {25: "poison", 98: "regeneration", 272: "periodic EFF", 378: "Prayer aura"}
# effects that start something else: the started spell/EFF has rows of its own
CHAIN = {146: "cast spell", 147: "cast spell", 148: "cast spell at point", 177: "apply EFF", 183: "EFF vs type",
         326: "apply SPL", 374: "PST casting feature"}
ATTACHED = 375  # PST attached spell object (Armor, Shield, Submerge, Cloaks, Mantles, Conflagration's flames)
TICKS_PER_SECOND, ROUND_TICKS = 15, 75
MOMENT_TICKS = ROUND_TICKS - 3  # round_rules.h IsMomentPicture: shorter pictures run out on world time
ONSET_NOW_TICKS = ROUND_TICKS + ROUND_TICKS // 2  # round_rules.h OnsetResolvesNow: later onsets are round-clocked


# Fact F0 of the plan, answered 2026-12-28 (docs/DURATION_AUDIT_INVESTIGATION.md F-03): in PST:EE
# (engine_mode 3) CGameEffect::ResolveEffect (lin 1DFD20) uses a timing 3/4 delay as-is -- ticks, not
# seconds; only the non-EE modes multiply by 15. The vetted rows agree (Cone of Cold's op 12 t4 100 and
# Black-Barbed Curse's t4 35 land in the cast turn). Keep DELAY_IN_TICKS True; the classes of delayed
# rows follow it.
DELAY_IN_TICKS = True


def ticks(timing, duration):
  """Duration field -> ticks: timing 10 counts ticks; a delay (3, 4) DELAY_IN_TICKS; every other timing seconds."""
  if timing == 10 or (timing in (3, 4) and DELAY_IN_TICKS): return duration
  return duration * TICKS_PER_SECOND


def on_round_step(t):
  m = t % ROUND_TICKS
  return m <= 3 or m >= ROUND_TICKS - 3


def classify(op, timing, duration):
  """(class, rule) of one feature, or (None, None) when it has no time at all.
  timing (IESDP): 0 limited, 1 permanent, 2 while equipped, 3 delay then limited, 4 delay then permanent,
  5 delay then while equipped, 9 permanent after death, 10 limited in ticks."""
  if timing in (2, 5, 8): return (None, None)  # while equipped: no clock (S131)
  delayed = timing in (3, 4, 6, 7)
  limited = timing in (0, 3, 6, 10) and duration > 0
  t = ticks(timing, duration)
  if op == ATTACHED: return ("attached", "R5")
  if op in CHAIN and not delayed and not limited: return (None, None)
  if op in PRESENTATION:
    if delayed: return ("pres-delayed", "R3")
    if not limited: return (None, None)
    return ("pres-moment", "R3") if t < MOMENT_TICKS else ("pres-lasting", "R3")
  if delayed:
    if t <= 3: return ("onset-now", "R2")
    if t >= ONSET_NOW_TICKS or on_round_step(t): return ("onset-round", "R2")
    return ("onset-now", "R2")
  if not limited: return (None, None)
  if op in PERIODIC: return ("periodic", "R4")
  if op in DISABLE: return ("disable", "R8")
  return ("timed", "R1")


def _tc():
  spec = importlib.util.spec_from_file_location("tbc_coverage", os.path.join(_ROOT, "tools", "tbc_coverage.py"))
  m = importlib.util.module_from_spec(spec)
  spec.loader.exec_module(m)
  return m


def _feats(d, ext):
  """[(header, op, timing, duration, resref)] of a SPL/ITM (header -1 = casting/global features)."""
  out = []
  oext, next_, ofeat, ocast, ncast = struct.unpack_from("<IHIHH", d, 0x64)
  ehs = 0x38 if ext == "ITM" else 0x28

  def one(h, o):
    op = struct.unpack_from("<H", d, o)[0]
    timing, duration = d[o + 0x0C], struct.unpack_from("<I", d, o + 0x0E)[0]
    res = d[o + 0x14:o + 0x1C].split(b"\0")[0].decode("latin1").upper()
    out.append((h, op, timing, duration, res))
  try:
    for i in range(ncast): one(-1, ofeat + (ocast + i) * 0x30)
    for h in range(next_):
      n, first = struct.unpack_from("<HH", d, oext + h * ehs + 0x1E)
      for i in range(n): one(h, ofeat + (first + i) * 0x30)
  except struct.error:
    pass
  return out


def rows(everything=False):
  tc = _tc()
  player = set()
  for line in tc.spells():
    parts = line.split()
    if parts[1] == "origin=player": player.add(parts[0][2:])
  out = []
  for ext, src in (("SPL", tc._spells()), ("ITM", tc._items())):
    for n, d in sorted(src.items()):
      kind = ("player" if n in player else "spell") if ext == "SPL" else "item"
      name = tc.ie.tlk(tc._u32(d, 0x0C if ext == "ITM" else 0x08)).strip()[:40] or tc.ie.tlk(tc._u32(d, 0x08)).strip()[:40]
      for h, op, timing, duration, res in _feats(d, ext):
        cls, rule = classify(op, timing, duration)
        if cls or everything: out.append((kind, n, h, op, timing, duration, res, cls or "-", rule or "-", name))
  for n in tc.bcs._names("EFF"):
    d = tc.ie.read(n, "EFF")
    if not d or d[:4] != b"EFF " or len(d) < 0x38: continue
    op, timing, duration = tc._u32(d, 0x10), tc._u32(d, 0x24) & 0xFF, tc._u32(d, 0x28)
    res = d[0x30:0x38].split(b"\0")[0].decode("latin1").upper()  # EFF V2.0: resource at +0x30
    cls, rule = classify(op, timing, duration)
    if cls or everything: out.append(("eff", n, -1, op, timing, duration, res, cls or "-", rule or "-", ""))
  return out


def main(a):
  if not a or a[0] in ("-h", "--help"): print(__doc__); return 0
  everything = "--all" in a
  a = [x for x in a if x != "--all"]
  if a[0] == "summary":
    by = {}
    for r in rows(everything):
      by.setdefault(r[7], {}).setdefault(r[0], set()).add(r[1])
    for cls in sorted(by):
      print("%-13s %s" % (cls, "  ".join("%s %d" % (k, len(v)) for k, v in sorted(by[cls].items()))))
  elif a[0] == "tsv":
    out = a[1] if len(a) > 1 else OUT
    rs = rows(everything)
    with open(out, "w", encoding="utf-8", newline="\n") as f:
      f.write("# Generated by `python -I tools/duration_list.py tsv`: every timed SPL/ITM/EFF feature with its class "
              "(docs/DURATION_AUDIT_PLAN.md section 2).\n")
      f.write("kind\tres\theader\top\ttiming\tduration\tresource\tclass\trule\tname\n")
      for r in rs: f.write("\t".join(str(x) for x in r) + "\n")
    print("duration_list: %d rows -> %s" % (len(rs), out))
  elif a[0] == "show":
    for r in rows(True):
      if r[1] == a[1].upper(): print("\t".join(str(x) for x in r))
  else:
    print(__doc__)
  return 0


if __name__ == "__main__":
  sys.exit(main(sys.argv[1:]))
