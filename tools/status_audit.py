# SPDX-License-Identifier: GPL-2.0-or-later
"""Names and icons every spell gives, from a game log: which name shows twice, which icon is missing.

  python -I tools/status_audit.py build/duration/status_audit.log          out of a fight (tools/status_audit.ps1)
  python -I tools/status_audit.py build/audit/suite.log [--all]            in a fight (tools/spell_suite.ps1's log)

A spell is judged from its cast to the next one:
  TWICE   the same name came up twice over the same creature
  NOICON  it left a timed effect of a round or more and no icon
  BYSTANDERS  a spell on one creature showed over others
  NOCAST  the engine did not cast it
"""
import re
import sys

BEGIN = re.compile(r"status_audit: BEGIN (\S+) (\S+) (.*)")
SUITE = re.compile(r"tbc_spells_all: (SP\w+) cast by")
SUITE_END = re.compile(r"tbc_spells_all: (SP\w+) (ok|fizzle|stall) .*fx=([+-]\d+) .*st=(\S+) state=(\S+) icon=(\S+) .*who=(\S+) name=(.*)")
END = re.compile(r"status_audit: END (\S+) (\S+)")
NAME = re.compile(r"tbc: name over (\S+) (shown|ends): \"(.*)\"")
ICON = re.compile(r"status_audit: icon (\S+) (\S+) (r\d+ \w+)")
EFFECT = re.compile(r"status_audit: effect (\S+) (\d+):(-?\d+)")
ROUND = 75
AURAS = {"SPPR303", "SPWI601", "SPWI602"}  # still up over whoever is near while later spells are cast
PARTY = AURAS | {"SPPR101", "SPWI118"}     # land on more than their target
IGNORE = re.compile(r"^(Initiative|Attack of Opportunity|Miss!|Critical|Trip|Knockdown|Guaranteed)|^[+-]?\d+$")


def parse(lines):
  """-> [{res, on, name, cast, names: [(who, text)], icons: [(who, res, text)], effects: [(who, op, left)]}]"""
  out, cur = [], None
  for line in lines:
    m = BEGIN.search(line)
    s = None if m else SUITE.search(line)
    if m or s:
      cur = {"res": (m or s)[1], "on": m[2] if m else "fight", "name": m[3].strip() if m else "", "cast": None,
             "names": [], "icons": [], "effects": []}
      out.append(cur)
      continue
    if not cur:
      continue
    if m := NAME.search(line):
      if m[2] == "shown" and not IGNORE.search(m[3]):
        cur["names"].append((m[1], m[3]))
    elif m := ICON.search(line):
      cur["icons"].append((m[1], m[2], m[3]))
    elif m := EFFECT.search(line):
      cur["effects"].append((m[1], int(m[2]), int(m[3])))
    elif m := END.search(line):
      cur["cast"] = m[2] == "cast"
      cur = None
    elif m := SUITE_END.search(line):
      cur["cast"], cur["name"] = m[2] == "ok", m[8].strip()
      if m[6] != "none":
        cur["icons"].append((m[7], m[1], m[6].replace(":", " ")))
      elif int(m[3]) > 0:
        cur["effects"].append((m[7], -1, ROUND))
      cur = None
  return out


def judge(c):
  """-> [problem, ..] for one cast"""
  if c["cast"] is False:
    return ["NOCAST"]
  out, seen = [], {}
  for who, text in c["names"]:
    seen[(who, text)] = seen.get((who, text), 0) + 1
  out += [f"TWICE \"{t}\" x{n} over {w}" for (w, t), n in seen.items() if n > 1]
  have = {w for w, r, _ in c["icons"] if r == c["res"]}
  # op 130/379 for up to 90 ticks = a pulse of Prayer, which has its icon since before this cast
  lasting = [(w, o, l) for w, o, l in c["effects"] if l >= ROUND and not (o in (130, 379) and l <= 90 and c["res"] != "SPPR303")]
  for who in sorted({w for w, _, _ in lasting} - have):
    ops = ",".join(f"{o}:{l}" for w, o, l in lasting if w == who)
    out.append(f"NOICON on {who} (effects {ops})")
  if c["on"] in ("self", "Morte") and not have and not out:
    out.append("NOICON of its own on anyone")
  out += [f"OTHER icon {r} on {w}" for w, r, _ in c["icons"] if r != c["res"] and r not in AURAS]
  if c["on"] in ("self", "Morte") and c["res"] not in PARTY:
    said = {w for w, t in c["names"] if t == c["name"]} | {w for w, r, _ in c["icons"] if r == c["res"]}
    if len(said) > (1 if c["on"] == "self" else 2):
      out.append(f"BYSTANDERS got it too: {len(said)} creatures")
  return out


def main(argv):
  path = [a for a in argv if not a.startswith("-")][0]
  casts = parse(open(path, encoding="utf-8", errors="replace"))
  bad = 0
  for c in casts:
    p = judge(c)
    bad += bool(p)
    if p or "--all" in argv:
      names = ", ".join(f"{w}: {t}" for w, t in c["names"])
      icons = ", ".join(f"{w} {r} {t}" for w, r, t in c["icons"])
      print(f"{c['res']} {c['name']} ({c['on']}): {'; '.join(p) or 'ok'} | names [{names}] | icons [{icons}]")
  print(f"{len(casts)} casts, {bad} to look at")
  return 1 if bad else 0


if __name__ == "__main__":
  sys.exit(main(sys.argv[1:]))
