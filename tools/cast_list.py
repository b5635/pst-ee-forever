# SPDX-License-Identifier: GPL-2.0-or-later
"""Lists for the cast suites (coverage plan G14/G15), as Lua tables for a scenario prefix.
  python -I tools/cast_list.py spells   -> pstfCastList = {{'RES', target, 'name'}, ...}: every SPL with an ability
                                           header that is not a player spell or an innate (S134, origin creature/script/item/other)
  python -I tools/cast_list.py items    -> pstfItemList = {{'RES', header, target, charges, 'name'}, ...}: every magic item ability (S130)
  python -I tools/cast_list.py weapons  -> pstfItemList for melee/ranged/launcher abilities (S132)
  python -I tools/cast_list.py wear     -> pstfItemList = {{'RES', slot, type, equipped effects, 'name'}, ...} (S131)
target = the ability header's target type (1 creature, 4 area, 5 self, 7 self-ignore)."""
import importlib.util, os, sys

_spec = importlib.util.spec_from_file_location(
    "tbc_coverage", os.path.join(os.path.dirname(os.path.abspath(__file__)), "tbc_coverage.py"))
tc = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(tc)


def lua_str(s): return "'" + s.replace(chr(92), chr(92) * 2).replace(chr(39), chr(92) + chr(39)) + "'"


def spells():
  out = []
  for line in tc.spells():
    n, origin = line.split()[0][2:], line.split()[1][7:]
    if origin in ("player", "innate"): continue
    d = tc._spells()[n]
    oext = tc._u32(d, 0x64)
    tgt = d[oext + 0x0C] if oext + 0x0C < len(d) else 1
    out.append("{%s, %d, %s}" % (lua_str(n), tgt, lua_str(" ".join(line.split()[2:])[:30])))
  return "pstfCastList = {" + ",\n  ".join(out) + "}"


def items(kinds):
  out = []
  for n, d in sorted(tc._items().items()):
    oext, next_ = tc._u32(d, 0x64), tc._u16(d, 0x68)
    name = tc.ie.tlk(tc._u32(d, 0x0C)).strip()[:30] or tc.ie.tlk(tc._u32(d, 0x08)).strip()[:30]
    for h in range(next_):
      o = oext + h * 0x38
      if o + 0x38 > len(d) or d[o] not in kinds: continue
      out.append("{%s, %d, %d, %d, %s}" % (lua_str(n), h, d[o + 0x0C], tc._u16(d, o + 0x22), lua_str(name)))
  return "pstfItemList = {" + ",\n  ".join(out) + "}"


# wearable item types -> the slot XEquipItem puts them in (SLOTS.IDS): rings, tattoos, lenses, eyes, earrings,
# bracelets/charms, body armour
_WEAR = {10: 4, 39: 2, 40: 7, 74: 1, 75: 1, 77: 3, 2: 8}


def wearables():
  """pstfItemList = {{'RES', slot, item type, equipped effects, 'name'}, ...}: items with equipped effects (timing 2)."""
  import struct
  out = []
  for n, d in sorted(tc._items().items()):
    t = tc._u16(d, 0x1C)
    if t not in _WEAR: continue
    oext, next_, ofeat, ocast, ncast = struct.unpack_from("<IHIHH", d, 0x64)
    try:
      eq = sum(1 for i in range(ncast) if d[ofeat + (ocast + i) * 0x30 + 12] == 2)
    except IndexError:
      continue
    if not eq: continue
    name = tc.ie.tlk(tc._u32(d, 0x0C)).strip()[:30] or tc.ie.tlk(tc._u32(d, 0x08)).strip()[:30]
    out.append("{%s, %d, %d, %d, %s}" % (lua_str(n), _WEAR[t], t, eq, lua_str(name)))
  return "pstfItemList = {" + ",\n  ".join(out) + "}"


if __name__ == "__main__":
  k = sys.argv[1] if len(sys.argv) > 1 else "spells"
  print(spells() if k == "spells" else items({3}) if k == "items" else wearables() if k == "wear" else items({1, 2, 4}))
