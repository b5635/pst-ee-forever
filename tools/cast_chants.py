# SPDX-License-Identifier: GPL-2.0-or-later
"""BG2-style spell chants for creatures that are not in the party ([sound] cast_chants).

BG2:EE (the same EE engine: CGameSprite::ApplyCastingEffect, lin 4B4330 / win 1403FB660) plays
CHA_<g><t><nn>.WAV on the caster's casting sound while a spell is cast:
  g  = F for a female caster (CRE gender 2), S for genders 3/4 and for casting times of 2 or less, else M
  t  = P for priest spells (SPL type 2), else M
  nn = the school of the SPL's casting graphic (0x22): 9 necromancy 07, 10 alteration 08, 11 enchantment 05,
       12 abjuration 02, 13 illusion 01, 14 conjuration 03, 15 invocation 06, 16 divination 04; any other graphic
       plays no chant.
PST spells use graphics 35..45 (PST's own school auras), so the engine never chants. This tool:

  python -I tools/cast_chants.py extract [--bg2 DIR]   BG2:EE's 48 CHA_ sounds -> data/override/PFCH<g><t><nn>.WAV
  python -I tools/cast_chants.py table [--bg2 DIR]     every PST:EE spell -> src/modules/sound/cast_chant_table.h
  python -I tools/cast_chants.py check                 the table covers every SPL the game has (exit 1 if not)
  python -I tools/cast_chants.py list [REGEX]          the mapping, one line per spell, with the reason

Mapping of a spell (first rule that gives an answer):
  1. BG2:EE has a wizard/priest spell of the same name (or the name in ALIASES): its school (Cure Light Wounds -> 07, as BG2 casts it).
  2. Its PST casting graphic is a school (35 abj 02, 36 alt 08, 37 conj 03, 38 ench 05, 39/43 div 04, 40 ill 01,
     41 inv 06, 42 nec 07; 43 shares 39's aura in the engine, AURA06).
  3. No chant: graphic 0 (script and cutscene sub-spells: BG2 gives them none either) or 44/45 (innate tricks:
     Morte's taunts, Annah's kiss; not incantations).
"""
import argparse
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.append(HERE)  # after the standard library: tools/re.py must not shadow `re`
import ieres  # noqa: E402

BG2 = "E:/Baldur's Gate II - Enhanced Edition"
OVERRIDE = os.path.join(ROOT, "data", "override")
HEADER = os.path.join(ROOT, "src", "modules", "sound", "cast_chant_table.h")

# BG2 casting graphic -> chant number (the engine's switch, win 1403FB7EA).
BG2_SCHOOL = {9: 7, 10: 8, 11: 5, 12: 2, 13: 1, 14: 3, 15: 6, 16: 4}
# PST casting graphic -> chant number (the school of its aura: ApplyCastingEffect's AURA0N switch, lin 4B4330 L254-325).
PST_SCHOOL = {35: 2, 36: 8, 37: 3, 38: 5, 39: 4, 43: 4, 40: 1, 41: 6, 42: 7}
# PST names BG2 spells under another name.
ALIASES = {"cure moderate wounds": "cure medium wounds"}
SCHOOL_NAME = {1: "illusion", 2: "abjuration", 3: "conjuration", 4: "divination", 5: "enchantment", 6: "invocation",
               7: "necromancy", 8: "alteration"}


def spl_fields(d):
  """name strref, type, casting graphic, casting time of the first ability (-1: none)."""
  name = struct.unpack_from("<i", d, 8)[0]
  typ = struct.unpack_from("<H", d, 0x1C)[0]
  cg = struct.unpack_from("<H", d, 0x22)[0]
  nh = struct.unpack_from("<H", d, 0x68)[0]
  oh = struct.unpack_from("<I", d, 0x64)[0]
  ct = struct.unpack_from("<H", d, oh + 0x12)[0] if nh and oh + 0x14 <= len(d) else -1
  return name, typ, cg, ct


class Game:
  """One game's resources through ieres (which keeps its state in module globals: swap them per game)."""

  def __init__(self, path):
    self.path = path
    self.state = None

  def __enter__(self):
    self.saved = (ieres.GAME, ieres._key, ieres._bifs, ieres._override, ieres._tlk)
    if self.state:
      ieres.GAME, ieres._key, ieres._bifs, ieres._override, ieres._tlk = self.state
    else:
      ieres.GAME, ieres._key, ieres._bifs, ieres._tlk = self.path, None, {}, None
      ov = os.path.join(self.path, "override")
      ieres._override = {f.upper(): f for f in os.listdir(ov)} if os.path.isdir(ov) else {}
    return self

  def __exit__(self, *a):
    self.state = (ieres.GAME, ieres._key, ieres._bifs, ieres._override, ieres._tlk)
    ieres.GAME, ieres._key, ieres._bifs, ieres._override, ieres._tlk = self.saved

  def names(self, ext):
    ieres._key = ieres._key or ieres.load_key()
    n = {a for a, b in ieres._key if b == ext}
    n |= {f.rsplit(".", 1)[0] for f in ieres._override if f.endswith("." + ext)}
    return sorted(n)


def spells(game):
  out = {}
  with game:
    for n in game.names("SPL"):
      d = ieres.read(n, "SPL")
      if not d or d[:4] != b"SPL ":
        continue
      name, typ, cg, ct = spl_fields(d)
      try:
        title = ieres.tlk(name).strip() if 0 < name < 0x7FFFFFFF else ""
      except Exception:
        title = ""
      out[n] = (title, typ, cg, ct)
  return out


def bg2_by_name(bg2):
  """BG2 wizard/priest spells with a chant, by lower-case name: [(resref, type, number)]."""
  by = {}
  for n, (title, typ, cg, _ct) in sorted(bg2.items()):
    if title and n[:4] in ("SPWI", "SPPR") and cg in BG2_SCHOOL:
      by.setdefault(title.lower(), []).append((n, typ, BG2_SCHOOL[cg]))
  return by


def map_spell(res, title, typ, cg, by_name):
  """-> (number 0..8, 0 = no chant, reason)."""
  key = ALIASES.get(title.lower(), title.lower())
  cands = by_name.get(key, []) if title else []
  if cands:
    # the same kind of caster first (a priest Remove Curse takes the priest spell), then BG2's resref order
    cands = sorted(cands, key=lambda c: (c[1] != typ, c[0]))
    n, _t, num = cands[0]
    return num, f"BG2 {n} ({title}) casts {SCHOOL_NAME[num]}"
  if cg in PST_SCHOOL:
    return PST_SCHOOL[cg], f"casting graphic {cg}: {SCHOOL_NAME[PST_SCHOOL[cg]]}"
  if cg == 0:
    return 0, "casting graphic 0: a script or sub-spell, BG2 chants none"
  if cg in (44, 45):
    return 0, f"casting graphic {cg}: an innate trick, not an incantation"
  return 0, f"casting graphic {cg}: no school"


def build_rows(bg2_dir):
  pst = spells(Game(ieres.GAME))
  by = bg2_by_name(spells(Game(bg2_dir)))
  rows = []
  for res, (title, typ, cg, ct) in sorted(pst.items()):
    num, why = map_spell(res, title, typ, cg, by)
    rows.append((res, num, typ, cg, title, why))
  return rows


def write_header(rows):
  lines = [
      "// SPDX-License-Identifier: GPL-2.0-or-later",
      "// Generated by tools/cast_chants.py table: do not edit. Every PST:EE spell -> its BG2 chant school number",
      "// (CHA_..01..08, see cast_chant.h), 0 = no chant. Spells not listed here (a mod's) go by their casting graphic.",
      "#pragma once",
      "#include <cstdint>",
      "",
      "namespace pstf::sound {",
      "",
      "struct ChantRow {",
      "  const char* resref;",
      "  uint8_t school;  // 1..8, 0 = no chant",
      "};",
      "",
      f"inline constexpr ChantRow kChantTable[{len(rows)}] = {{",
  ]
  for res, num, typ, cg, title, why in rows:
    lines.append(f'    {{"{res}", {num}}},  // {why}'.replace("\\", "/"))
  lines += ["};", "", "}  // namespace pstf::sound", ""]
  open(HEADER, "w", encoding="utf-8", newline="\n").write("\n".join(lines))


def read_header():
  rows = {}
  for m in re.finditer(r'\{"([A-Z0-9_#]+)", (\d)\}', open(HEADER, encoding="utf-8").read()):
    rows[m.group(1)] = int(m.group(2))
  return rows


def cmd_extract(a):
  os.makedirs(OVERRIDE, exist_ok=True)
  n = 0
  with Game(a.bg2):
    for g in "MFS":
      for t in "MP":
        for i in range(1, 9):
          d = ieres.read(f"CHA_{g}{t}{i:02d}", "WAV")
          if not d:
            sys.exit(f"CHA_{g}{t}{i:02d}.WAV is not in {a.bg2}")
          # BG2:EE keeps them as Ogg Vorbis in the WAV resource; PST:EE reads that the same way (our PFSND*.WAV)
          if d[:4] not in (b"OggS", b"RIFF", b"WAVC"):
            sys.exit(f"CHA_{g}{t}{i:02d}.WAV: unknown format {d[:4]!r}")
          open(os.path.join(OVERRIDE, f"PFCH{g}{t}{i:02d}.WAV"), "wb").write(d)
          n += 1
  print(f"{n} chants written to data/override/PFCH*.WAV")


def cmd_table(a):
  rows = build_rows(a.bg2)
  write_header(rows)
  chant = sum(1 for r in rows if r[1])
  print(f"{len(rows)} spells, {chant} chant, {len(rows) - chant} none -> {os.path.relpath(HEADER, ROOT)}")


def cmd_check(a):
  table = read_header()
  problems = 0
  for res in sorted(spells(Game(ieres.GAME))):
    if res not in table:
      print(f"{res}: not in cast_chant_table.h (python -I tools/cast_chants.py table)")
      problems += 1
  for g in "MFS":
    for t in "MP":
      for i in range(1, 9):
        if not os.path.isfile(os.path.join(OVERRIDE, f"PFCH{g}{t}{i:02d}.WAV")):
          print(f"data/override/PFCH{g}{t}{i:02d}.WAV missing (python -I tools/cast_chants.py extract)")
          problems += 1
  print(f"{len(table)} spells in the table, {problems} problems")
  return 1 if problems else 0


def cmd_list(a):
  for res, num, typ, cg, title, why in build_rows(a.bg2):
    if a.regex and not re.search(a.regex, f"{res} {title}", re.I):
      continue
    print(f"{res:9} {num or '-':>2} type {typ} graphic {cg:2} {title[:32]:32} {why}")


def main():
  p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
  sub = p.add_subparsers(dest="cmd", required=True)
  for name in ("extract", "table", "list"):
    s = sub.add_parser(name)
    s.add_argument("--bg2", default=BG2)
    if name == "list":
      s.add_argument("regex", nargs="?")
  sub.add_parser("check")
  a = p.parse_args()
  return {"extract": cmd_extract, "table": cmd_table, "check": cmd_check, "list": cmd_list}[a.cmd](a) or 0


if __name__ == "__main__":
  sys.exit(main())
