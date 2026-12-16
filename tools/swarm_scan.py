# SPDX-License-Identifier: GPL-2.0-or-later
"""Survey of the creatures for the turn-based swarms ([tbc] swarm, src/modules/tbc/swarm.h).

  python -I tools/swarm_scan.py kinds [REGEX]   every hostile-able kind (animation + class), its CREs, HP, APR, spells
  python -I tools/swarm_scan.py groups          areas that place 2+ of one kind within the join radius, and the average
                                                party max HP from which they swarm (swarm.h FitsSwarm; "any" = vermin)
"""
import collections, os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ieres


# swarm.h kSwarmHpPercent, kSwarmVerminHp, kSwarmXpPerHp, kSwarmXpFloor, kSwarmXpCap
HP_PERCENT, VERMIN_HP, XP_PER_HP, XP_FLOOR, XP_CAP = 60, 10, 50, 1500, 5000


def fits(c):
  """The average party max HP from which this CRE is a swarm creature once hostile; None = it always acts alone."""
  if c["caster"] or c["xp"] > XP_CAP or not c["name"]: return None
  by_hp = 0 if c["hp"] <= VERMIN_HP else -(-c["hp"] * 100 // HP_PERCENT)
  return max(by_hp, 0 if c["xp"] <= XP_FLOOR else -(-c["xp"] // XP_PER_HP))


def ids(name):
  d = ieres.read(name, "IDS")
  out = {}
  for l in (d or b"").decode("latin1").splitlines():
    m = re.match(r"\s*(0x[0-9a-fA-F]+|\d+)\s+(\S+)", l)
    if m: out.setdefault(int(m[1], 0), m[2])
  return out


def names(ext):
  ieres._key = ieres._key or ieres.load_key()
  s = {n for n, e in ieres._key if e == ext}
  s |= {f[:-4].upper() for f in os.listdir(os.path.join(ieres.GAME, "override")) if f.upper().endswith("." + ext)}
  return sorted(s)


def cre(name):
  d = ieres.read(name, "CRE")
  if not d or d[:8] != b"CRE V1.0" or len(d) < 0x2D4: return None
  u8 = lambda o: d[o]
  u16 = lambda o: struct.unpack_from("<H", d, o)[0]
  u32 = lambda o: struct.unpack_from("<I", d, o)[0]
  mi, ni = u32(0x2A8), u32(0x2AC)  # memorisation info: level, n, n, type (0 priest, 1 mage, 2 innate), first, count
  caster = any(struct.unpack_from("<HHHHII", d, mi + i * 16)[3] != 2 and struct.unpack_from("<I", d, mi + i * 16 + 12)[0]
               for i in range(ni))
  rs = lambda o: d[o:o + 8].split(b"\0")[0].decode("latin1").upper()
  return dict(res=name, name=ieres.tlk(struct.unpack_from("<i", d, 8)[0]), xp=u32(0x14), hp=u16(0x26), cur=u16(0x24),
              anim=u32(0x28), thac0=struct.unpack_from("<b", d, 0x52)[0], apr=u8(0x53), lvl=u8(0x234), ea=u8(0x270),
              general=u8(0x271), race=u8(0x272), cls=u8(0x273), spec=u8(0x274), gender=u8(0x275),
              dv=d[0x280:0x2A0].split(b"\0")[0].decode("latin1"), spells=u32(0x2A4), mem=u32(0x2B4), caster=caster,
              scripts=[s for s in (rs(o) for o in (0x248, 0x250, 0x258, 0x260, 0x268)) if s and s != "NONE"],
              dlg=rs(0x2CC))


def actors(are):
  d = ieres.read(are, "ARE")
  if not d or d[:4] != b"AREA": return []
  off, n = struct.unpack_from("<IH", d, 0x54)
  out = []
  for i in range(n):
    o = off + i * 0x110
    x, y = struct.unpack_from("<HH", d, o + 0x20)
    out.append((d[o + 0x80:o + 0x88].split(b"\0")[0].decode("latin1").upper(), x, y))
  return out


def main(a):
  G, R, C = ids("GENERAL"), ids("RACE"), ids("CLASS")
  cres = {n: c for n in names("CRE") if (c := cre(n))}
  if a[:1] == ["kinds"]:
    by = collections.defaultdict(list)
    for c in cres.values(): by[(c["anim"], c["cls"])].append(c)
    for (anim, cls), v in sorted(by.items(), key=lambda kv: (kv[0][1], kv[0][0])):
      nm = collections.Counter(c["name"] for c in v)
      line = (f"{anim:5X} cls {cls:3}:{C.get(cls, '?'):22} gen {G.get(v[0]['general'], '?'):12} race {R.get(v[0]['race'], '?'):14} "
              f"n={len(v):3} hp {min(c['hp'] for c in v)}-{max(c['hp'] for c in v)} lvl {min(c['lvl'] for c in v)}-{max(c['lvl'] for c in v)} "
              f"xp {min(c['xp'] for c in v)}-{max(c['xp'] for c in v)} apr {max(c['apr'] for c in v)} spells {sum(1 for c in v if c['mem'] or c['spells'])} "
              f"names {', '.join(k for k, _ in nm.most_common(5))}")
      if len(a) < 2 or re.search(a[1], line, re.I): print(line)
  elif a[:1] == ["groups"]:
    tot = collections.Counter(); hps = collections.defaultdict(set)
    for are in names("ARE"):
      ks = collections.defaultdict(list)
      for res, x, y in actors(are):
        c = cres.get(res)
        if c: ks[(c["anim"], c["cls"], c["name"])].append((c, x, y))
      for (anim, cls, nm), v in ks.items():
        if len(v) < 2: continue
        near = max(sum(1 for _, x2, y2 in v if (x - x2) ** 2 + 16 * (y - y2) ** 2 / 9 <= 650 ** 2) for _, x, y in v)
        if near < 2: continue
        f = [fits(c) for c, _, _ in v]
        need = [x for x in f if x is not None]
        say = "alone" if not need else ("any" if max(need) == 0 else str(max(need))) + ("*" if None in f else "")
        print(f"{say:>6} {are:8} {near:2} of {len(v):2}  {nm[:28]:28} cls {cls}:{C.get(cls, '?'):20} anim {anim:X} hp {sorted({c['hp'] for c, _, _ in v})} "
              f"ea {sorted({c['ea'] for c, _, _ in v})} apr {sorted({c['apr'] for c, _, _ in v})} spells {sorted({c['mem'] for c, _, _ in v})}")
  else:
    print(__doc__)


if __name__ == "__main__": main(sys.argv[1:])
