# SPDX-License-Identifier: GPL-2.0-or-later
"""Armor value (hit sound set) of every PST creature animation, for the gore module.

  python -I tools/hitmat.py            write data/hitarmor.tsv from the game's RESDATA.INI ("anim armor")
  python -I tools/hitmat.py show       print anim, armor, material (data/hitmat.2da rules) and name
  python -I tools/hitmat.py audit [REGEX]   every animation a creature file uses: material, races, names (what bleeds and should not?)

RESDATA.INI sections are [N] = the animation id (EE goes past 255, e.g. [558]), `armor=` the HIT_0<type><A+armor> sound set
(GemRB ScenePolish::MaterialOf reads the same key). Re-run after a mod changes RESDATA.INI.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.join(HERE, "sprite_depth"))
sys.path.append(HERE)
import sprite_depth as sd  # noqa: E402  (RESDATA reader)

ROOT = os.path.dirname(HERE)
OUT = os.path.join(ROOT, "data", "hitarmor.tsv")
MATERIALS = {0: "FLESH", 1: "LEATHER", 2: "ARMORED", 3: "STONE", 4: "BONE", 5: "FLESH", 6: "SPIRIT", 7: "METAL",
             8: "FLESH", 9: "SHADOW", 10: "FIRE"}


def parse(ini: str) -> list[tuple[int, int, str]]:
  """(anim, armor, comment name) for every section with an armor key."""
  out, sec, name, armor = [], None, "", None
  def flush():
    if sec is not None and armor is not None:
      out.append((sec, armor, name))
  for raw in ini.splitlines():
    m = re.match(r"\s*\[(\d+)\]\s*(?://\s*(.*))?", raw)
    if m:
      flush()
      sec, name, armor = int(m.group(1)), (m.group(2) or "").strip(), None
      continue
    m = re.match(r"\s*armor\s*=\s*(\d+)", raw, re.I)
    if m and sec is not None:
      armor = int(m.group(1))
  flush()
  return out


def table_rows(path: str) -> tuple[dict[int, str], dict[int, str]]:
  anim, armor = {}, {}
  for line in open(path).read().splitlines()[3:]:
    parts = line.split()
    if len(parts) < 2:
      continue
    if parts[0].upper().startswith("ANIM"):
      anim[int(parts[0][4:])] = parts[1].upper()
    elif parts[0].upper().startswith("ARMOR"):
      armor[int(parts[0][5:])] = parts[1].upper()
  return anim, armor


def section_of(anim_id: int) -> int:
  """core/engine_names.h AnimSection: 0xF024 is [36], 0xF22E is [558]."""
  return anim_id - 0xF000 if 0xF000 <= anim_id <= 0xFFFF else anim_id


def material_of(anim_id: int, anim: dict[int, str], armor: dict[int, str], armor_of: dict[int, int]) -> str:
  """gore_logic.cpp MaterialTable::Of: the id itself, else its RESDATA section."""
  section = section_of(anim_id)
  for i in (anim_id, section):
    if i in anim:
      return anim[i]
  a = armor_of.get(anim_id, armor_of.get(section))
  return "FLESH" if a is None else armor.get(a) or MATERIALS.get(a, "FLESH")


def audit(rows: list[tuple[int, int, str]], want: str) -> None:
  import collections
  import swarm_scan as ss
  anim, armor = table_rows(os.path.join(ROOT, "data", "hitmat.2da"))
  armor_of, sect = {a: arm for a, arm, _ in rows}, {a: n for a, _, n in rows}
  races, by = ss.ids("RACE"), collections.defaultdict(list)
  for n in ss.names("CRE"):
    c = ss.cre(n)
    if c:
      by[c["anim"]].append(c)
  for a, v in sorted(by.items(), key=lambda kv: (kv[0] & 0xFF, kv[0])):
    top = lambda key, n: ", ".join(f"{k} {c}" for k, c in collections.Counter(map(key, v)).most_common(n))
    line = (f"{a:5X} {a & 0xFF:3d} {material_of(a, anim, armor, armor_of):12s} [{sect.get(a, sect.get(section_of(a), '?'))}] "
            f"race {top(lambda c: races.get(c['race'], c['race']), 4)} | {top(lambda c: c['name'] or c['res'], 6)} | {v[0]['res']}")
    if re.search(want, line, re.I):
      print(line)


def main(argv: list[str]) -> int:
  rows = parse(sd.read_res("RESDATA", "0x802").decode("latin1"))
  if argv and argv[0] == "show":
    anim, armor = table_rows(os.path.join(ROOT, "data", "hitmat.2da"))
    for a, arm, name in rows:
      print(f"{a:3d} armor {arm:2d} {anim.get(a) or armor.get(arm) or MATERIALS.get(arm, 'FLESH'):12s} {name}")
    return 0
  if argv and argv[0] == "audit":
    audit(rows, argv[1] if len(argv) > 1 else "")
    return 0
  with open(OUT, "w", encoding="ascii", newline="\n") as f:
    f.write("# SPDX-License-Identifier: GPL-2.0-or-later\n"
            "# Written by tools/hitmat.py from RESDATA.INI: animation id (low byte), armor (hit sound set), name.\n")
    for a, arm, name in rows:
      f.write(f"{a}\t{arm}\t# {name.encode('ascii', 'replace').decode()}\n")
  print(f"hitmat: {len(rows)} animations -> {OUT}")
  return 0


if __name__ == "__main__":
  sys.exit(main(sys.argv[1:]))
