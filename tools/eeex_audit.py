# SPDX-License-Identifier: GPL-2.0-or-later
"""Our offsets, addresses and names against the EEex port for our exact Torment.exe (docs/EEEX_FINDINGS.md).

    python -I tools/eeex_audit.py layout STRUCT[,STRUCT]   offset, field path, size (MSVC x64 rules over their header)
    python -I tools/eeex_audit.py offsets [--write]        every kOff* in src/engine with the EEex field at that offset
                                                            (--write: refresh tools/eeex_offsets.tsv, then review the diff)
    python -I tools/eeex_audit.py addrs                    every kRva*/kVa* that EEex labels too, with their names
    python -I tools/eeex_audit.py names [--labels|--all]   EEex names against ours (--labels: the 345 they call at run time;
                                                            --all: their function_names.db as well, low trust)
    python -I tools/eeex_audit.py compat [--patches LOG]   our checked bytes (or, with LOG = pst_forever.log of a run of
                                                            tests/ingame/patches_dump.lua, the bytes our DLL wrote) against
                                                            EEex's pattern windows and writes

The EEex folder: env PSTF_EEEX, default resources/EEex-Torment-main (git-ignored). Missing = exit 3.
Facts only: nothing of theirs is copied into this repository (they have no license file)."""
import glob, json, os, re, struct, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EEEX = os.environ.get("PSTF_EEEX") or os.path.join(ROOT, "resources", "EEex-Torment-main")
EXE = r"C:\GOG Games\Planescape Torment - Enhanced Edition\Torment.exe"
OFFSETS_TSV = os.path.join(ROOT, "tools", "eeex_offsets.tsv")
BASE = 0x140000000


def load_header():
  """-> (layout(name) -> (size, align, [(offset, path, size)]), badpad dict, unparsed lines)"""
  src = open(os.path.join(EEEX, "bindings", "in", "Torment-v3.2.2.0.h"), encoding="utf-8", errors="replace").read()
  src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
  pack, unparsed = {}, []
  for l in open(os.path.join(EEEX, "bindings", "in", "packing_pt.txt"), encoding="utf-8"):
    p = l.rsplit(None, 1)
    if len(p) == 2: pack[p[0]] = int(p[1])
  structs = {}; enums = {}; typedefs = {}
  for m in re.finditer(r'^(struct|union)\s+(?:__cppobj\s+)?(?:__declspec\(align\((\d+)\)\)\s+)?(?:/\*VFT\*/[ \t]*)?([^\n]+?)(?:[ \t]+:[ \t]+([^\n]+?))?\n\{\n(.*?)^\};', src, re.M | re.S):
      kind, al, name, bases, body = m.groups()
      bl = []
      if bases:
          d = 0; cur = ''
          for ch in bases:
              if ch == '<': d += 1
              if ch == '>': d -= 1
              if ch == ',' and d == 0: bl.append(cur.strip()); cur = ''
              else: cur += ch
          bl.append(cur.strip())
      structs[name.strip()] = (kind, bl, body, int(al) if al else 0)
  for m in re.finditer(r'^enum\s+(?:__bitmask\s+)?(.+?)(?:\s*:\s*(.+?))?\n\{', src, re.M):
      enums[m.group(1).strip()] = m.group(2)
  for m in re.finditer(r'^enum\s+(\S.*?)\s+:\s+(\S+)\s*$', src, re.M):
      enums[m.group(1).strip()] = m.group(2)
  for m in re.finditer(r'^typedef\s+(.+?)\s+([\w:<>,\* ]+?);$', src, re.M):
      typedefs[m.group(2).strip()] = m.group(1).strip()
  SC = {'char':1,'unsigned char':1,'signed char':1,'bool':1,'short':2,'unsigned short':2,'int':4,'unsigned int':4,'long':4,'unsigned long':4,
        'long long':8,'unsigned long long':8,'float':4,'double':8,'long double':8,'wchar_t':2,'__int8':1,'__int16':2,'__int32':4,'__int64':8,
        '_BYTE':1,'_WORD':2,'_DWORD':4,'_QWORD':8,'_BOOL4':4,'_BOOL1':1,'_BOOL8':8,'void':0,'char16_t':2,'char32_t':4,'_OWORD':16,'CString':8,'CResRef':8,'CPoint':8,'CRect':16,'SDL_Point':8,'SDL_Rect':16,'CSize':8,'tagPOINT':8,'tagRECT':16,'CObject':8,'CAIObjectType':24,'_GUID':16}
  cache = {}; badpad = {}
  def norm(t):
      t = re.sub(r'\b(const|volatile|struct|union|enum|class|nobinding|unsigned __int8|__unaligned)\b', lambda m: 'unsigned char' if m.group(0)=='unsigned __int8' else '', t)
      t = t.replace('unsigned __int16','unsigned short').replace('unsigned __int32','unsigned int').replace('unsigned __int64','unsigned long long')
      t = t.replace('__int16','short').replace('__int32','int').replace('__int64','long long').replace('__int8','char')
      return ' '.join(t.split())
  def tsize(t, depth=0):
      t = norm(t)
      if t.startswith(('std::queue', 'std::deque')): return 40, 8
      if t in SC:
          if t in ('CRect','SDL_Rect','tagRECT','CPoint','SDL_Point','tagPOINT','CSize'): return SC[t], 4
          if t == 'CResRef': return 8, 1
          return SC[t], min(8, max(1, SC[t]))
      if t in structs: return layout(t)[:2]
      if t in enums:
          b = enums[t]; return (tsize(b)[0], tsize(b)[0]) if b else (4, 4)
      if t in typedefs and depth < 20: return tsize(typedefs[t], depth + 1)
      if t.startswith(('std::queue', 'std::deque')): return 40, 8
      if t in structs: return layout(t)[:2]
      m = re.match(r'Array<(.+),(\d+)>$', t)
      if m:
          es, ea = tsize(m.group(1)) if '*' not in m.group(1) else (8, 8)
          return es * int(m.group(2)), ea
      if t.startswith(('std::_Vector_alloc', 'std::vector')): return 24, 8
      if re.search(r':\s*int$', t): return 4, 4
      if re.search(r':\s*(unsigned )?char$|: __int8$', t): return 1, 1
      raise KeyError(t)
  def parse_fields(body):
      out = []
      for line in body.split('\n'):
          line = line.strip()
          if not line or line.startswith('#') or line in ('{','}'): continue
          line = line.rstrip(';').strip()
          line = re.sub(r'^nobinding\s+', '', line)
          if '(' in line and '*' in line:   # function pointer
              nm = re.search(r'\(\s*[\w ]*\*\s*(\w+)\s*\)', line)
              out.append(('ptr', nm.group(1) if nm else '?', [], None)); continue
          bf = re.match(r'(.+?)\s+(\w+)\s*:\s*(\d+)$', line)
          if bf: out.append((bf.group(1), bf.group(2), [], int(bf.group(3)))); continue
          m = re.match(r'(.+?)\s*(\b\w+)((?:\[\d+\])*)$', line)
          if not m: unparsed.append(line); continue
          t, n, arr = m.groups()
          out.append((t.strip(), n, [int(x) for x in re.findall(r'\[(\d+)\]', arr)], None))
      return out
  def layout(name):
      if name in cache: return cache[name]
      kind, bases, body, al = structs[name]
      pk = pack.get(name, 16)
      off = 0; maxal = 1; flat = []
      fields = parse_fields(body)
      if any(n == '__vftable' for _, n, _, _ in fields) and bases and not any(p.endswith('__vftable') and o == 0 for o, p, _ in layout(bases[0])[2]):
          flat.append((0, '__vftable', 8)); off = 8; maxal = 8
          fields = [f for f in fields if f[1] != '__vftable']
      for b in bases:
          bs, ba, bflat = (24, 8, []) if b.startswith('std::_Vector') else ((8, 8, []) if b.startswith('std::_Container_base12') else layout(b))
          ba = min(ba, pk); off = (off + ba - 1) // ba * ba
          flat += [(off + o, b + '::' + p, s) for o, p, s in bflat]
          off += bs; maxal = max(maxal, ba)
      bits = None
      for t, n, arr, bw in fields:
          isptr = t == 'ptr' or '*' in re.sub(r'<.*>', '', t)
          if isptr: s, a = 8, 8
          else: s, a = tsize(t)
          a = min(a, pk)
          if bw is not None:
              if bits and bits[0] == s and bits[1] + bw <= s * 8:
                  bits[1] += bw; continue
              off = (off + a - 1) // a * a if kind == 'struct' else 0
              flat.append((off, n, s)); bits = [s, bw]
              if kind == 'struct': off += s
              else: off = max(off, s)
              maxal = max(maxal, a); continue
          bits = None
          cnt = 1
          for x in arr: cnt *= x
          if kind == 'union':
              flat.append((0, n, s * cnt)); off = max(off, s * cnt)
          else:
              off = (off + a - 1) // a * a
              flat.append((off, n, s * cnt))
              mm = re.match(r'_ptpad_([0-9a-f]+)$', n)
              if mm and int(mm.group(1), 16) != off and name not in badpad: badpad[name] = (n, hex(off))
              if not isptr and norm(t) in structs and not arr:
                  flat += [(off + o, n + '.' + p, ss) for o, p, ss in layout(norm(t))[2]]
              off += s * cnt
          maxal = max(maxal, a)
      if al: maxal = max(maxal, al)
      size = (off + maxal - 1) // maxal * maxal if off else 1
      cache[name] = (size, maxal, flat)
      return cache[name]
  return layout, badpad, unparsed


# kOff<Prefix>...: the struct the offset is into
PREFIX = {"Sprite": "CGameSprite", "Area": "CGameArea", "Inf": "CInfinity", "Game": "CInfGame", "Stat": "CDerivedStats",
          "Eff": "CGameEffect", "Trig": "CGameTrigger", "Chitin": "CBaldurChitin", "Door": "CGameDoor",
          "Container": "CGameContainer", "World": "CScreenWorld", "Obj": "CGameObject", "Proj": "CProjectile",
          "Anim": "CGameAnimationType", "Cell": "CVidCell", "Bar": "CInfButtonArray", "Reply": "CGameDialogReply",
          "Entry": "CGameDialogEntry", "Dlg": "CGameDialogSprite", "Vid": "CVidMode"}


def our_constants(prefix):
  """name -> value of every `kX = 0x..` constant in src/engine"""
  out = {}
  for f in sorted(glob.glob(os.path.join(ROOT, "src", "engine", "*.[ch]*"))):
    if f.endswith("_linux.h"): continue  # the other game's addresses
    for m in re.finditer(r"\b(" + prefix + r"\w+)\s*=\s*(0x[0-9A-Fa-f]+)", open(f, encoding="utf-8", errors="replace").read()):
      out.setdefault(m.group(1), int(m.group(2), 16))
  return out


def offset_rows(hdr=None):
  """[(constant, offset, EEex field or '-')]"""
  layout = (hdr or load_header())[0]
  rows = []
  for name, v in our_constants("kOff").items():
    m = re.match(r"kOff([A-Z][a-z]+)", name)  # a name the prefix rule does not fit (kOffCText...) has no struct
    st = PREFIX.get(m.group(1)) if m else None
    field = "-"
    if st:
      try: flds = layout(st)[2]
      except KeyError: flds = []
      hits = [(o, p, s) for o, p, s in flds if o <= v < o + max(s, 1)]
      best = sorted([h for h in hits if h[0] == v] or hits, key=lambda h: (-h[1].count("."), h[2], h[1]))[:1]
      field = f"{st}: " + ("; ".join(p + ("" if o == v else "+%#x" % (v - o)) for o, p, _s in best) or "(past its end)")
    rows.append((name, v, field))
  return rows


def accepted_offsets():
  out = {}
  for line in open(OFFSETS_TSV, encoding="utf-8"):
    if line.startswith("#") or not line.strip(): continue
    n, v, f = line.rstrip("\r\n").split("\t")
    out[n] = (int(v, 16), f)
  return out


def labels():
  """label -> (va, confidence) of the functions/data EEex resolved by pattern"""
  rep = json.load(open(os.path.join(EEEX, "tools", "gen_report.json"), encoding="utf-8"))
  return {k: (BASE + int(v["addr"], 16), v.get("kind"), v.get("conf")) for k, v in rep.items() if v.get("addr")}


def our_names():
  ours = {}
  for line in open(os.path.join(ROOT, "resources", "re", "win", "dump", "names_win.tsv"), encoding="utf-8"):
    p = line.rstrip("\n").split("\t")
    if p[0] != "win_ea": ours[int(p[0], 16)] = (p[5], p[1] + " " + p[2])
  for line in open(os.path.join(ROOT, "resources", "re", "win", "manual_names.tsv"), encoding="utf-8"):
    if line.startswith("#") or not line.strip(): continue
    p = line.rstrip("\n").split("\t")
    ours[int(p[0], 16)] = (p[1], "manual")
  return ours


def _base(n):  # last part of a name, lower case, no argument list, no template arguments
  n = re.sub(r"\(.*$", "", n)
  while re.search(r"<[^<>]*>", n): n = re.sub(r"<[^<>]*>", "", n)
  return [p.lower() for p in n.split("::")]


def same_name(theirs, ours):
  a, b = _base(theirs), _base(ours)
  if a[-1] == b[-1]: return True
  # EEex writes constructors Class::Construct / Class::Destruct
  cls = a[-2] if len(a) > 1 else ""
  return (a[-1] == "construct" and b[-1] == cls) or (a[-1] == "destruct" and b[-1].lstrip("~_") == cls and b[-1] != cls)


def name_rows(all_names=False):
  """[(agree|differ|missing, va, their name, our name)]"""
  ours, rows = our_names(), []
  src = {va: k for k, (va, kind, _c) in labels().items()
         if kind == "A" and not k.startswith(("Hook-", "Data-", "Hardcoded_"))}
  if all_names:
    for line in open(os.path.join(EEEX, "poc", "profiler", "function_names.db"), encoding="utf-8", errors="replace"):
      a, _, n = line.rstrip("\n").partition("\t")
      try: src.setdefault(int(a, 16), n)
      except ValueError: pass
  for va, n in sorted(src.items()):
    o = ours.get(va)
    rows.append(("missing" if not o else "agree" if same_name(n, o[0]) else "differ", va, n, f"{o[0]}  [{o[1]}]" if o else ""))
  return rows


def shared_addrs():
  """[(our constant, va, [EEex labels there])]"""
  by_va = {}
  for k, (va, _kind, _c) in labels().items():
    if not k.startswith("Hook-"): by_va.setdefault(va, []).append(k)
  out = []
  for pre in ("kRva", "kVa"):
    for n, v in our_constants(pre).items():
      va = v if v >= BASE else BASE + v
      if va in by_va: out.append((n, va, sorted(by_va[va])))
  return sorted(out, key=lambda r: r[1])


def _site_name(rva, _names=[]):
  """our constant for an address ('party' for the generated party sites)"""
  if not _names:
    _names.append({(v - BASE if v >= BASE else v): n for pre in ("kRva", "kVa") for n, v in our_constants(pre).items()})
  return _names[0].get(rva, "party site")


def compat_rows(patches=None):
  """overlaps of our bytes with EEex: [(pattern|write, ours, a0, a1, theirs, b0, b1)], plus (found, total, ours)"""
  data = open(EXE, "rb").read()
  pe = struct.unpack_from("<I", data, 0x3C)[0]
  n, opt = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
  secs = []
  for k in range(n):
    _v, va, rsz, raw = struct.unpack_from("<IIII", data, pe + 24 + opt + 40 * k + 8)
    secs.append((va, raw, rsz))
  pats = []
  for db in ("poc/InfinityLoader.db", "poc/extra_pattern_dbs/pstee.db"):
    cur = None
    for line in open(os.path.join(EEEX, db), encoding="utf-8", errors="replace"):
      line = line.strip()
      m = re.match(r"^\[(.+)\]$", line)
      if m: cur = {"name": m.group(1), "ops": ""}
      elif cur and line.startswith("Pattern="): cur["pat"] = bytes.fromhex(line[8:]); pats.append(cur)
      elif cur and line.startswith("Operations="): cur["ops"] = line[11:]
  win = []
  for p in pats:
    i = data.find(p["pat"])
    r = next((va + i - raw for va, raw, rsz in secs if raw <= i < raw + rsz), None) if i >= 0 else None
    if r is None: continue
    add = re.match(r"ADD (-?\d+)", p["ops"])
    win.append((r, r + len(p["pat"]), r + (int(add.group(1)) if add else 0), p["name"]))
  if patches:
    ours = []
    sites = re.findall(r"PSTF_Patches -> \d+ sites: (\S+)", open(patches, encoding="utf-8", errors="replace").read())
    if not sites: raise SystemExit(f"eeex_audit: no 'PSTF_Patches' line in {patches} (run tests/ingame/patches_dump.lua)")
    for w in sites[-1].split(","):
      a, n = w.split("+")
      ours.append((int(a, 16), int(a, 16) + int(n), _site_name(int(a, 16))))
  else:
    src = open(os.path.join(ROOT, "src", "engine", "symbols.h"), encoding="utf-8").read()
    consts = our_constants("k")
    arrays = {m.group(1): len(re.findall(r"0x[0-9A-Fa-f]{2}", m.group(2)))
              for m in re.finditer(r"(k\w+)\[\]\s*=\s*\{([^}]*)\}", src)}
    ours = [(consts[rv], consts[rv] + arrays[by], nm)
            for nm, rv, by in re.findall(r'PSTF_(?:SYM|FN)\("([^"]+)",\s*(k\w+),\s*(k\w+)', src) if rv in consts and by in arrays]
  hits = set()
  for a0, a1, nm in ours:
    for p0, p1, lab, en in win:
      if a0 < p1 and p0 < a1: hits.add(("pattern", nm, a0, a1, en, p0, p1))
      wl = 14 if "FirstInstruction" in en else 6  # JITAt writes 14 bytes, the jump hooks 5-6
      if en.startswith("Hook-") and a0 < lab + wl and lab < a1: hits.add(("write", nm, a0, a1, en, lab, lab + wl))
  return sorted(hits, key=lambda h: (h[2], h[0], h[4])), (len(win), len(pats), len(ours))


def main(argv):
  cmd = argv[0] if argv else ""
  if cmd not in ("layout", "offsets", "addrs", "names", "compat"): print(__doc__); return 2
  if not os.path.isdir(EEEX): print(f"eeex_audit: no EEex folder at {EEEX} (set PSTF_EEEX)"); return 3
  if cmd == "layout":
    layout, badpad, _u = load_header()
    for st in argv[1].split(","):
      size, _a, flds = layout(st)
      print(f"{st}: {size:#x} bytes")
      for o, p, s in flds: print(f"  {o:#07x} {s:#6x} {p}")
    if badpad: print("pad mismatches:", badpad)
  elif cmd == "offsets":
    rows = offset_rows()
    for n, v, f in rows: print(f"{n:34} {v:#7x}  {f}")
    if "--write" in argv:
      with open(OFFSETS_TSV, "w", encoding="utf-8", newline="\n") as fo:
        fo.write("# Our struct offsets and the field the EEex port has there (python -I tools/eeex_audit.py offsets --write).\n"
                 "# '-' = no EEex struct for that prefix; _ptpad_* = bytes EEex has not proven, our evidence is the only one.\n"
                 "# tests/tools/test_eeex_audit.py fails on a constant that is not here: check the field, then add its row.\n")
        for n, v, f in rows: fo.write(f"{n}\t{v:#x}\t{f}\n")
        for n, va, ls in shared_addrs(): fo.write(f"{n}\t{va:#x}\tlabel: {ls[-1]}\n")
  elif cmd == "addrs":
    for n, va, ls in shared_addrs(): print(f"{n:34} {va:X}  {', '.join(ls)}")
  elif cmd == "names":
    rows = name_rows("--all" in argv)
    for st, va, a, b in rows:
      if st != "agree": print(f"{st:8}{va:X}  {a:60} {b}")
    print({k: sum(1 for r in rows if r[0] == k) for k in ("agree", "differ", "missing")})
  else:
    f = argv[argv.index("--patches") + 1] if "--patches" in argv else None
    hits, (found, total, ours) = compat_rows(f)
    print(f"EEex patterns found in the exe: {found} of {total}; our {'writes' if f else 'checked symbols'}: {ours}")
    for kind, nm, a0, a1, en, b0, b1 in hits:
      print(f"{kind:7} ours {nm:40} {a0:#08x}-{a1:#08x}  EEex {en:70} {b0:#08x}-{b1:#08x}")
  return 0


if __name__ == "__main__":
  sys.exit(main(sys.argv[1:]))
