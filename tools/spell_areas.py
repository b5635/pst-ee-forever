# SPDX-License-Identifier: GPL-2.0-or-later
"""Which spells and items carry an area projectile (the spell area preview, docs/SPELL_AREAS.md).

  python -I tools/spell_areas.py list [REGEX]   every castable SPL ability / ITM magic ability: projectile, target, range, name
  python -I tools/spell_areas.py check          each one that has an area projectile is in src/modules/spellarea/spell_area.h
                                                (or its .PRO file says what it covers); exit 1 lists the rest
Run it again after a mod adds spells or items.
"""
import os, re, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bcs, ieres  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TABLE = os.path.join(ROOT, "src", "modules", "spellarea", "spell_area.h")


def pro_names():
  """projectile number (as in the SPL / ITM header) -> .PRO name (PROJECTL.IDS counts from 0, the headers from 1)"""
  try:
    return {int(k) + 1: v.upper() for k, v in bcs.ids("PROJECTL").items()}
  except Exception:
    return {}


def uses():
  """(resref, ability, projectile, target, range, name)"""
  out = []
  for ext, size, tgt, rng, prj in (("SPL", 0x28, 0x0C, 0x0E, 0x26), ("ITM", 0x38, 0x0C, 0x0E, 0x2A)):
    for n in bcs._names(ext):
      d = ieres.read(n, ext)
      if not d or d[:4] != ext.encode() + b" " or len(d) < 0x72:
        continue
      off, count = struct.unpack_from("<IH", d, 0x64)
      name = (ieres.tlk(struct.unpack_from("<I", d, 0x0C)[0]) if ext == "ITM" else "") or ieres.tlk(struct.unpack_from("<I", d, 0x08)[0])
      seen = set()
      for h in range(count):
        o = off + h * size
        if o + size > len(d) or (ext == "ITM" and d[o] != 3):
          continue
        p = struct.unpack_from("<H", d, o + prj)[0]
        spell = cast_by(d, o) if ext == "ITM" else None
        if spell:  # a scroll or a charm: the spell's projectile
          s = ieres.read(spell, "SPL")
          if s and s[:4] == b"SPL " and struct.unpack_from("<H", s, 0x68)[0]:
            p = struct.unpack_from("<H", s, struct.unpack_from("<I", s, 0x64)[0] + 0x26)[0]
            name = "casts " + spell + " " + ieres.tlk(struct.unpack_from("<I", s, 0x08)[0])
        if p in seen:
          continue
        seen.add(p)
        out.append((n + "." + ext, h, p, d[o + tgt], struct.unpack_from("<H", d, o + rng)[0], (name or "").strip()[:40]))
  return out


def attached_searches():
  """spells whose attached object (op 375, kind 8 or 13) looks for creatures round its owner by itself"""
  out = []
  for n in bcs._names("SPL"):
    d = ieres.read(n, "SPL")
    if not d or d[:4] != b"SPL " or len(d) < 0x72:
      continue
    for f in range(struct.unpack_from("<I", d, 0x6A)[0], len(d) - 0x2F, 0x30):
      if struct.unpack_from("<H", d, f)[0] == 375 and struct.unpack_from("<I", d, f + 8)[0] in (8, 13):
        out.append(n)
  return sorted(set(out))


def cast_by(d, o):
  """the spell an item ability casts (opcodes 146 cast at a creature, 148 at a point)"""
  feat = struct.unpack_from("<I", d, 0x6A)[0]
  count, first = struct.unpack_from("<HH", d, o + 0x1E)
  for i in range(count):
    f = feat + (first + i) * 0x30
    if f + 0x30 <= len(d) and struct.unpack_from("<H", d, f)[0] in (146, 148):
      return d[f + 0x14:f + 0x1C].split(b"\0")[0].decode("latin1").upper()
  return None


def area_pro(name):
  d = ieres.read(name, "PRO") if name else None
  if not d or d[:4] != b"PRO " or len(d) < 0x218 or struct.unpack_from("<H", d, 8)[0] != 3:
    return None
  return dict(radius=struct.unpack_from("<H", d, 0x206)[0], flags=struct.unpack_from("<H", d, 0x200)[0], cone=struct.unpack_from("<H", d, 0x218)[0] if len(d) >= 0x21A else 0)


def main(a):
  names = pro_names()
  if a[:1] == ["list"]:
    rx = re.compile(a[1] if len(a) > 1 else ".", re.I)
    for n, h, p, t, r, name in sorted(uses(), key=lambda u: (u[2], u[0])):
      pro = area_pro(names.get(p))
      line = "%-12s h%d proj %3d %-9s target %d range %5d %s%s" % (n, h, p, names.get(p, "-"), t, r, "area r%(radius)d flags %(flags)x " % pro if pro else "", name)
      if rx.search(line):
        print(line)
    return 0
  if a[:1] == ["check"]:
    text = open(TABLE, encoding="utf-8").read()
    known = {int(x) for x in re.findall(r"^\s*\{(\d+), ", text, re.M)}
    single = {int(x) for x in re.findall(r"\d+", re.search(r"kSingle\[\] = \{(.*?)\};", text, re.S).group(1))}
    bad = sorted({(p, n, name) for n, h, p, t, r, name in uses() if p > 1 and p not in known and p not in single and not area_pro(names.get(p)) and p >= 200})
    for p, n, name in bad:
      print("projectile %d (%s): %s %s is in no table" % (p, names.get(p, "-"), n, name))
    lost = [n for n in attached_searches() if n not in text]
    for n in lost:
      print("%s: its attached object looks round itself, but no row names it" % n)
    bad += lost
    print("spell_areas: %d uses, %d unknown" % (len(uses()), len(bad)))
    return 1 if bad else 0
  print(__doc__)
  return 2


if __name__ == "__main__":
  sys.exit(main(sys.argv[1:]))
