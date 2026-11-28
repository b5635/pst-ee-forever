# SPDX-License-Identifier: GPL-2.0-or-later
"""Inventory of the engine features turn-based combat touches, beyond scripts (tools/world_scripts.py), for
docs/TBC_COVERAGE_PLAN.md. Every item gets a scenario / suite or an n/a reason in docs/tbc_cover.tsv.

  python -I tools/tbc_coverage.py summary              counts per kind
  python -I tools/tbc_coverage.py list KIND [REGEX]    one line per item (KIND: action trigger opcode spell item proj
                                                       state keymap option ini)
  python -I tools/tbc_coverage.py cover [--list]       every item matched to docs/tbc_cover.tsv; exit 1 if any is not
  python -I tools/tbc_coverage.py economy              write tests/unit/economy_table.h (every used action + class)

Items (one line each, the cover rules match these):
  action  A<id> NAME uses=N class=<move|idle|free|cast|forced|wait|turn|undecided> instant=0|1
          class from src/modules/tbc/economy.h (IsMoveAction/IsIdleAction/IsFreeScriptAction/IsCastAction/
          IsForcedCast/IsWaitAction/IsTurnAction); "turn" = the turn's one action; "undecided" = in none of them (a
          new action, e.g. from a mod: decide it in economy.h, G12). instant = INSTANT.IDS.
          Uses = creature + world + cutscene scripts + dialogue actions.
  trigger T<id> NAME uses=N           (triggers used by any script)
  opcode  O<op> uses=N suite=0|1 e.g. RES..   (SPL/ITM/EFF effects; suite = an effect of a spell in tests/unit/spell_table.h)
  spell   S:RES origin=<player|innate|creature|item|script|other> name   (every SPL with a header)
  item    I:RES:h<n> type=<melee|ranged|magic|launcher> charges=N name    (every ITM ability header)
  proj    P:RES type=3 repeat=N flags=0x.. aoe=N    (area projectiles: repeating = lingering clouds, traps)
  state   ST:<bit> NAME   (STATE.IDS)
  keymap  K:<category>/<action>   (Baldur.lua keymap of this machine)
  option  OPT:<section>/<key>     (Baldur.lua SetPrivateProfileString entries)
  ini     INI:<section>.<key>     (data/pst_forever.ini)
"""
import importlib.util, os, re, struct, sys

_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
_spec = importlib.util.spec_from_file_location("world_scripts", os.path.join(_ROOT, "tools", "world_scripts.py"))
ws = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ws)
bcs, ie = ws.bcs, ws.ie
COVER = os.path.join(_ROOT, "docs", "tbc_cover.tsv")
BALDUR_LUA = os.path.join(os.path.expanduser("~"), "Documents", "Planescape Torment - Enhanced Edition", "Baldur.lua")


def _u16(d, o): return struct.unpack_from("<H", d, o)[0]
def _u32(d, o): return struct.unpack_from("<I", d, o)[0]


def economy_classes():
  src = open(os.path.join(_ROOT, "src", "modules", "tbc", "economy.h"), encoding="utf-8").read()
  out = {}
  for fn, cls in (("IsMoveAction", "move"), ("IsIdleAction", "idle"), ("IsFreeScriptAction", "free"), ("IsInstantFree", "free"),
                  ("IsCastAction", "cast"), ("IsWaitAction", "wait"), ("IsTurnAction", "turn")):
    m = re.search(r"inline bool %s\(uint16_t id\) \{(.*?)\n\}" % fn, src, re.S)
    if not m: continue
    for n in re.findall(r"case (\d+):", m.group(1)): out.setdefault(int(n), cls)
  m = re.search(r"inline bool IsForcedCast\(uint16_t id\) \{ return (.*?); \}", src)
  if m:
    for n in re.findall(r"id == (\d+)", m.group(1)): out[int(n)] = "forced"
  return out


def _script_texts():
  """(action ids, trigger ids) used by every compiled script, and the dialogue action / trigger names."""
  acts, trigs = {}, {}
  seen = set()
  for s in list(bcs.index()["users"]) + list(ws.owners()):
    if s in seen: continue
    seen.add(s)
    b = ie.read(s, "BCS")
    if not b: continue
    try:
      bl = bcs.parse(b)
    except ValueError:
      continue
    for trs, resp in bl:
      for _t, tid in trs: trigs[tid] = trigs.get(tid, 0) + 1
      for _w, al in resp:
        for _t, aid in al: acts[aid] = acts.get(aid, 0) + 1
  return acts, trigs


def actions():
  ids = bcs.ACT
  inst = set()
  try:
    inst = set(bcs.ids("INSTANT"))
  except Exception:
    pass
  cls = economy_classes()
  acts, _ = _script_texts()
  # dialogue actions are text: map names back to ids
  by_name = {}
  for i, n in ids.items(): by_name.setdefault(bcs._nm(n).lower(), i)
  for _d, _i, t in ws.dlg_actions():
    for m in re.finditer(r"([A-Za-z]\w*)\s*\(", t):
      i = by_name.get(m.group(1).lower())
      if i is not None: acts[i] = acts.get(i, 0) + 1
  out = []
  for i, n in sorted(acts.items()):
    out.append("A%d %s uses=%d class=%s instant=%d" % (i, bcs._nm(ids.get(i, "A%d" % i)), n, cls.get(i, "undecided"), 1 if i in inst else 0))
  return out


def triggers():
  _, trigs = _script_texts()
  return ["T%x %s uses=%d" % (i, bcs._nm(bcs.TRG.get(i, "T%x" % i)), n) for i, n in sorted(trigs.items())]


def _features(d, ext):
  """[(header or -1, op, resref)] of a SPL/ITM."""
  out = []
  oext, next_, ofeat, ocast, ncast = struct.unpack_from("<IHIHH", d, 0x64)
  ehs = 0x38 if ext == "ITM" else 0x28
  try:
    for i in range(ncast):
      o = ofeat + (ocast + i) * 0x30
      out.append((-1, _u16(d, o), d[o + 20:o + 28].split(b"\0")[0].decode("latin1").upper()))
    for h in range(next_):
      n, first = struct.unpack_from("<HH", d, oext + h * ehs + 0x1E)
      for i in range(n):
        o = ofeat + (first + i) * 0x30
        out.append((h, _u16(d, o), d[o + 20:o + 28].split(b"\0")[0].decode("latin1").upper()))
  except struct.error:
    pass
  return out


def _suite_ops():
  p = os.path.join(_ROOT, "tests", "unit", "spell_table.h")
  if not os.path.exists(p): return set()
  return {int(x) for x in re.findall(r"\{(\d+), \d+, \d+, \d+\}", open(p).read())}


_SPL = None


def _spells():
  global _SPL
  if _SPL is None:
    _SPL = {}
    for n in bcs._names("SPL"):
      d = ie.read(n, "SPL")
      if d and d[:4] == b"SPL " and len(d) >= 0x72: _SPL[n] = d
  return _SPL


_ITM = None


def _items():
  global _ITM
  if _ITM is None:
    _ITM = {}
    for n in bcs._names("ITM"):
      d = ie.read(n, "ITM")
      if d and d[:4] == b"ITM " and len(d) >= 0x72: _ITM[n] = d
  return _ITM


def opcodes():
  use, ex = {}, {}
  for ext, src in (("SPL", _spells()), ("ITM", _items())):
    for n, d in src.items():
      for _h, op, _r in _features(d, ext):
        use[op] = use.get(op, 0) + 1
        ex.setdefault(op, []).append(n)
  for n in bcs._names("EFF"):
    d = ie.read(n, "EFF")
    if d and d[:4] == b"EFF " and len(d) >= 0x18:
      op = _u32(d, 0x10)
      use[op] = use.get(op, 0) + 1
      ex.setdefault(op, []).append(n + ".EFF")
  suite = _suite_ops()
  return ["O%d uses=%d suite=%d e.g. %s" % (op, n, 1 if op in suite else 0, ",".join(sorted(set(ex[op]))[:4]))
          for op, n in sorted(use.items())]


def spells():
  # origin: player (suite), innate (SPIN), creature (a CRE knows it / scripts cast its number), item (cast by an item effect)
  sid = {}
  try:
    for k, v in bcs.ids("SPELL").items(): sid[k] = v.upper()
  except Exception:
    pass
  by_script = set()
  acts_names = {}
  for s in list(bcs.index()["users"]):
    b = ie.read(s, "BCS")
    if not b: continue
    for m in re.finditer(rb"SP\s*\(\s*\d+\s*,\s*(\d+)", b): pass
  # spells cast by number from creature/world scripts: Spell(o, N) etc. -> SPxxNNN resref
  for s in set(bcs.index()["users"]) | set(ws.owners()):
    b = ie.read(s, "BCS")
    if not b: continue
    try:
      for _trs, resp in bcs.parse(b):
        for _w, al in resp:
          for t, aid in al:
            m = re.search(r"\b(\d{4})\b", t)
            if m and ("Spell" in t): by_script.add(int(m.group(1)))
    except ValueError:
      pass
  def res_of(num):
    p = {1: "SPPR", 2: "SPWI", 3: "SPIN", 4: "SPCL"}.get(num // 1000)
    return "%s%03d" % (p, num % 1000) if p else None
  scripted = {res_of(x) for x in by_script if res_of(x)}
  item_cast = set()
  for n, d in _items().items():
    for _h, op, r in _features(d, "ITM"):
      if op in (146, 148, 326, 333, 177) and r: item_cast.add(r)
  known = set()
  for c in bcs.index()["cre"]:
    d = ie.read(c, "CRE")
    if not d or len(d) < 0x2D0: continue
    try:
      ko, kc = _u32(d, 0x2A0), _u32(d, 0x2A4)
      for i in range(min(kc, 400)):
        known.add(d[ko + i * 12:ko + i * 12 + 8].split(b"\0")[0].decode("latin1").upper())
    except (struct.error, IndexError):
      pass
  suite = set(re.findall(r'\{"(SP(?:WI|PR)\d{3})"', open(os.path.join(_ROOT, "tests", "unit", "spell_table.h")).read()))
  out = []
  for n, d in sorted(_spells().items()):
    if _u16(d, 0x68) == 0: continue  # no ability header: never cast
    name = ie.tlk(_u32(d, 0x08)).strip()[:40]
    o = ("player" if n in suite else "innate" if n.startswith("SPIN") else "item" if n in item_cast else
         "creature" if n in known else "script" if n in scripted else "other")
    out.append("S:%s origin=%s %s" % (n, o, name))
  return out


def items():
  kinds = {1: "melee", 2: "ranged", 3: "magic", 4: "launcher"}
  out = []
  for n, d in sorted(_items().items()):
    oext, next_ = _u32(d, 0x64), _u16(d, 0x68)
    name = ie.tlk(_u32(d, 0x0C)).strip()[:36] or ie.tlk(_u32(d, 0x08)).strip()[:36]
    for h in range(next_):
      o = oext + h * 0x38
      if o + 0x38 > len(d): break
      t = d[o]
      if t not in kinds: continue
      out.append("I:%s:h%d type=%s charges=%d %s" % (n, h, kinds[t], _u16(d, o + 0x22), name))
  return out


def projectiles():
  names = {}
  try:
    for k, v in bcs.ids("PROJECTL").items(): names[k] = v.upper()
  except Exception:
    pass
  out = []
  for n in bcs._names("PRO"):
    d = ie.read(n, "PRO")
    if not d or d[:4] != b"PRO " or len(d) < 0x218: continue
    if _u16(d, 0x08) != 3: continue
    fl, rep, delay, aoe = _u16(d, 0x200), d[0x216], _u16(d, 0x210), _u16(d, 0x206)
    out.append("P:%s type=3 repeat=%d delay=%d flags=0x%x aoe=%d%s" % (n, rep, delay, fl, aoe,
               " lingering" if (rep > 1 or fl & 0x300) else ""))
  return out


def states():
  try:
    return ["ST:0x%x %s" % (k, v) for k, v in sorted(bcs.ids("STATE").items())]
  except Exception:
    return []


def keymap():
  """Every bindable action of the UI's keybindings table (BGEE.LUA; default key = last column)."""
  b = ie.read("BGEE", "LUA")
  if not b: return []
  t = b.decode("latin1")
  t = t[t.find("keybindings"):]
  t = re.sub(r"(?m)^\s*--.*$", "", t)  # commented-out bindings
  rx = r"\{\s*(\d+),\s*(\d+),\s*(?:'([^']*)'|\"([^\"]*)\"),\s*[^,]+,\s*'[^']*',\s*-?\d+,\s*(-?\d+)\s*\}"
  return ["K:%s/%s key=%s" % (c, n1 or n2, k) for _i, c, n1, n2, k in re.findall(rx, t)]


def options():
  if not os.path.exists(BALDUR_LUA): return []
  t = open(BALDUR_LUA, encoding="latin1").read()
  return sorted({"OPT:%s/%s" % (a, b) for a, b in re.findall(r"SetPrivateProfileString\('([^']*)','([^']*)'", t)
                 if not a.startswith("Keymap")})


def ini_keys():
  out, sec = [], ""
  for ln in open(os.path.join(_ROOT, "data", "pst_forever.ini"), encoding="utf-8"):
    m = re.match(r"\[(\w+)\]", ln)
    if m: sec = m.group(1); continue
    m = re.match(r"(\w+)\s*=", ln)
    if m: out.append("INI:%s.%s" % (sec, m.group(1)))
  return out


KINDS = dict(action=actions, trigger=triggers, opcode=opcodes, spell=spells, item=items, proj=projectiles,
             state=states, keymap=keymap, option=options, ini=ini_keys)


def all_items():
  return [(k, line) for k, f in KINDS.items() for line in f()]


def load_cover():
  rules = []
  if not os.path.exists(COVER): return rules
  for ln in open(COVER, encoding="utf-8"):
    ln = ln.rstrip("\n")
    if not ln or ln.startswith("#") or "\t" not in ln: continue
    p = ln.split("\t")
    rules.append((re.compile(p[0]), p[1]))
  return rules


def main(a):
  if not a or a[0] in ("-h", "--help"): print(__doc__); return 0
  if a[0] == "summary":
    for k, f in KINDS.items(): print("%-8s %d" % (k, len(f())))
  elif a[0] == "list":
    rx = re.compile(a[2], re.I) if len(a) > 2 else None
    for line in KINDS[a[1]]():
      if not rx or rx.search(line): print(line)
  elif a[0] == "cover":
    rules, miss, n = load_cover(), [], 0
    for _k, line in all_items():
      n += 1
      m = next((t for rx, t in rules if rx.search(line)), None)
      if m is None: miss.append(line)
      if "--list" in a: print("%-28s %s" % ((m or "UNCOVERED")[:28], line[:150]))
    print("cover: %d items, %d uncovered, %d rules" % (n, len(miss), len(rules)))
    if "--list" not in a:
      for m in miss[:500]: print("  UNCOVERED " + m[:200])
    return 1 if miss else 0
  elif a[0] == "economy":
    rows = []
    for line in actions():
      m = re.match(r"A(\d+) (\S+) uses=(\d+) class=(\w+) instant=(\d)", line)
      rows.append('  {%s, "%s", %s, pstf::tbc::ActClass::%s, %s},' % (m.group(1), m.group(2), m.group(3),
                                                       m.group(4).capitalize(), "true" if m.group(5) == "1" else "false"))
    out = os.path.join(_ROOT, "tests", "unit", "economy_table.h")
    head = ("// SPDX-License-Identifier: GPL-2.0-or-later\n"
            "// Generated by `python -I tools/tbc_coverage.py economy`: every action the game's scripts and dialogues use,\n"
            "// with its economy class (src/modules/tbc/economy.h) and INSTANT.IDS flag. Re-run after a mod or an\n"
            "// economy.h change.\n#pragma once\n#include <cstdint>\n#include \"modules/tbc/economy.h\"\n\n"
            "struct EconomyRow { uint16_t id; const char* name; int uses; pstf::tbc::ActClass cls; bool instant; };\n"
            "inline const EconomyRow kEconomyTable[] = {\n")
    with open(out, "w", encoding="utf-8", newline="\n") as f:
      f.write(head + "\n".join(rows) + "\n};\n")
    print("economy: %d actions -> %s" % (len(rows), out))
  else:
    print(__doc__)
  return 0


if __name__ == "__main__":
  sys.exit(main(sys.argv[1:]))
