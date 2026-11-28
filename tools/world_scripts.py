# SPDX-License-Identifier: GPL-2.0-or-later
"""Inventory of everything outside creature scripts that can act during a turn-based fight, for
docs/TBC_COVERAGE_PLAN.md (creature scripts: tools/bcs.py audit, docs/SCENARIO_TEST_PLAN.md).

  python -I tools/world_scripts.py summary              owner kind x category counts (blocks)
  python -I tools/world_scripts.py blocks [--cat C] [--owner K] [--script S] [--all]
                                                        one line per script block: id, owners, categories, text
                                                        (risk blocks only unless --all)
  python -I tools/world_scripts.py areas [AREA]         per area: script, spawn points, rest interruptions, actors with
                                                        an hour schedule, projectile traps, walkthrough saves in it
  python -I tools/world_scripts.py dlg [--cat C]        dialogue actions (DLG action table) with a risk category
  python -I tools/world_scripts.py cover [--list]       every risk block / area feature / dialogue action matched to a
                                                        scenario or an n/a reason in docs/world_cover.tsv; exit 1 if any
                                                        is uncovered (--list prints the match of each)

Owners: area (ARE +0x94), trap/info/travel (region +0x7C, type +0x20), door (+0x80), box (container +0x48),
global (BALDUR), cut (a script started by StartCutScene anywhere), dlg (dialogue action).
Block id = SCRIPT#N (N = block index from 0). Offsets: IESDP are_v1 (resources/iesdp-gh-pages).
"""
import importlib.util, os, re, struct, sys

_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
_spec = importlib.util.spec_from_file_location("bcs", os.path.join(_ROOT, "tools", "bcs.py"))
bcs = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(bcs)
ie = bcs.ieres
COVER = os.path.join(_ROOT, "docs", "world_cover.tsv")
SAVES = os.path.join(os.path.expanduser("~"), "Documents", "Planescape Torment - Enhanced Edition", "save")

# Category rules: (name, regex over the block's trigger text, regex over its action text). Order = display order.
CATS = [
  ("OVERRIDE", None, r'ActionOverride\((?![^,]*,(JoinParty|DestroySelf)\()'),
  ("REJOIN", None, r'ActionOverride\([^,]*,JoinParty\('),
  ("SPAWN", None, r'CreateCreature|CreateCreatureImpassable|CreateCreatureObject|CreateCreatureAtFeet|CreateCreatureOffScreen'),
  ("DESTROY", None, r'DestroySelf|DestroyCreature|ActionOverride\([^,]*,DestroySelf'),
  ("GTIMER", r'GlobalTimer|RealGlobalTimer', r'SetGlobalTimer|RealSetGlobalTimer'),
  ("LTIMER", r'TimerActive|TimerExpired', r'StartTimer|StartRandomTimer'),
  ("WAIT", None, r'\b(Wait|SmallWait|WaitRandom)\('),
  ("TOD", r'TimeOfDay|\bTime\(|TimeGT|TimeLT', r'DayNight'),
  ("DEATH", r'\bDead\(|NumDead|Die\(\)|Died', None),
  ("PROXIMITY", r'NearLocation|Range\(|See\(|Entered|HarmlessEntered|Clicked|Opened|Closed|Unlocked|Disarmed', None),
  ("CUTSCENE", None, r'StartCutScene|StartMovie|PlayMovie|EndCutSceneMode|SetGameFreeze|CutSceneId'),
  ("DIALOG", None, r'StartDialog|Dialogue\(|DialogueForceInterrupt|BeginDialog|PlayerDialog'),
  ("CAST", None, r'Spell\(|SpellNoDec|SpellPoint|ApplySpell|ForceSpell|ReallyForceSpell'),
  ("DAMAGE", None, r'ApplyDamage|\bKill\(|ReallyKill|Damage'),
  ("HOSTILE", None, r'Enemy\(|ChangeEnemyAlly|ChangeAIScript|ForceAIScript|ChangeAllegiance|Ally\(|\bHelp\(|Shout\(|'
                    r'\bAttack\(|ForceAttack'),
  ("POLY", None, r'Polymorph'),
  ("TRAVEL", None, r'LeaveArea|EscapeArea|MoveGlobal|JumpToPoint|Teleport|MoveToPoint|MoveToObject'),
  ("PARTY", None, r'(?<![,(])JoinParty|LeaveParty|MakeGlobal'),
  ("XP", None, r'AddexperienceParty|AddXPObject|GiveExperience|AddXP2DA|ChangeStat\([^)]*LEVEL'),
  ("ITEM", None, r'GivePartyAllEquipment|DestroyPartyItem|TakePartyItem|GiveItemCreate|CreateItem|DestroyItem|'
                 r'GivePartyGold|TakePartyGold|TakeItem|GiveItem|PickUpItem|DropItem|EquipItem'),
  ("STORE", None, r'StartStore|RestParty|Rest\(|RestUntilHealed'),
  ("DOOR", None, r'OpenDoor|CloseDoor|SetDoorLocked|Unlock|Lock\(|DetectSecretDoor|SetPortalCursor|TriggerActivation'),
  ("GAMEOVER", None, r'Game_Over|QuitGame|EndCredits|Quit_Game'),
  ("STATE", None, r'SetGlobal|IncrementGlobal|BitSet|BitClear|SetLocal|GlobalBit|SetNamelessClass|ChangeStat'),
  ("COSMETIC", None, r'VerbalConstant|PlaySound|DisplayString|FloatMessage|PlaySong|StickySinisterPoof|ChangeColor|'
                     r'PlaySequence|AmbientActivate|ScreenShake|FadeToColor|FadeFromColor|SetAnimState|ChangeAnimation|'
                     r'FaceObject|Face\(|ForceFacing|SetCorpseEnabled|PlayDead|SetDialog|SetNumTimesTalkedTo'),
]
# Categories that alone carry no fight risk (bookkeeping, sounds, the companion re-join hub boilerplate).
QUIET = {"STATE", "COSMETIC", "REJOIN", "PROXIMITY", "DEATH", "TOD", "ITEM"}


def cats_of(trig, act):
  out = []
  for n, tr, ar in CATS:
    if (tr and re.search(tr, trig)) or (ar and re.search(ar, act)): out.append(n)
  return out


def risky(cats):
  return bool(set(cats) - QUIET)


def _u16(d, o): return struct.unpack_from("<H", d, o)[0]
def _u32(d, o): return struct.unpack_from("<I", d, o)[0]


_AREAS = None


def areas():
  """{area: {script, regions [(name, kind, script)], doors, boxes, spawns, rests, sched, ptraps}}"""
  global _AREAS
  if _AREAS is not None: return _AREAS
  out = {}
  for a in bcs._names("ARE"):
    d = ie.read(a, "ARE")
    if not d or d[:4] != b"AREA": continue
    r = dict(script=bcs._rs(d, 0x94), regions=[], doors=[], boxes=[], spawns=[], rests=[], sched=[], ptraps=0)
    rc, ro = _u16(d, 0x5A), _u32(d, 0x5C)
    for i in range(rc):
      o = ro + i * 0xC4
      t = _u16(d, o + 0x20)
      r["regions"].append((d[o:o + 32].split(b"\0")[0].decode("latin1"), ("trap", "info", "travel")[t] if t < 3 else "r%d" % t,
                           bcs._rs(d, o + 0x7C)))
    co, cc = _u32(d, 0x70), _u16(d, 0x74)
    for i in range(cc):
      o = co + i * 0xC0
      r["boxes"].append((d[o:o + 32].split(b"\0")[0].decode("latin1"), bcs._rs(d, o + 0x48)))
    dc, do = _u32(d, 0xA4), _u32(d, 0xA8)
    for i in range(dc):
      o = do + i * 0xC8
      r["doors"].append((d[o:o + 32].split(b"\0")[0].decode("latin1"), bcs._rs(d, o + 0x80)))
    so, sc = _u32(d, 0x60), _u32(d, 0x64)
    for i in range(sc):
      o = so + i * 0xC8
      n = _u16(d, o + 0x74)
      cres = [bcs._rs(d, o + 0x24 + 8 * j) for j in range(min(n, 10))]
      r["spawns"].append(dict(name=d[o:o + 32].split(b"\0")[0].decode("latin1"), x=_u16(d, o + 0x20), y=_u16(d, o + 0x22),
                              cres=cres, freq=_u16(d, o + 0x78), method=_u16(d, o + 0x7A), max=_u16(d, o + 0x84),
                              enabled=_u16(d, o + 0x86), hours=_u32(d, o + 0x88) & 0xFFFFFF))
    ri = _u32(d, 0xC0)
    if ri and ri + 0xE4 <= len(d):
      n = _u16(d, ri + 0x98)
      r["rests"].append(dict(cres=[bcs._rs(d, ri + 0x48 + 8 * j) for j in range(min(n, 10))], enabled=_u16(d, ri + 0xA6),
                             day=_u16(d, ri + 0xA8), night=_u16(d, ri + 0xAA)))
    ao, ac = _u32(d, 0x54), _u16(d, 0x58)
    for i in range(ac):
      o = ao + i * 0x110
      h = _u32(d, o + 0x40) & 0xFFFFFF
      if h not in (0, 0xFFFFFF):
        r["sched"].append((d[o:o + 32].split(b"\0")[0].decode("latin1"), bcs._rs(d, o + 0x80), h))
    r["ptraps"] = _u32(d, 0xD0) if len(d) > 0xD4 else 0
    out[a] = r
  _AREAS = out
  return out


def owners():
  """{script: [kind@AREA[:object]]} for every non-creature script, cutscenes included."""
  ow = {}
  for a, r in areas().items():
    if r["script"] not in ("", "NONE"): ow.setdefault(r["script"], []).append("area@" + a)
    for n, k, s in r["regions"]:
      if s not in ("", "NONE"): ow.setdefault(s, []).append("%s@%s:%s" % (k, a, n.replace(" ", "_")))
    for n, s in r["doors"]:
      if s not in ("", "NONE"): ow.setdefault(s, []).append("door@%s:%s" % (a, n.replace(" ", "_")))
    for n, s in r["boxes"]:
      if s not in ("", "NONE"): ow.setdefault(s, []).append("box@%s:%s" % (a, n.replace(" ", "_")))
  ow.setdefault("BALDUR", []).append("global")
  # creature scripts (the Wait audit of docs/SCENARIO_TEST_PLAN.md looked at their queues, not at what they start)
  for s, us in bcs.index()["users"].items():
    if s not in ow: ow[s] = ["cre@" + u.replace(" ", ":") for u in us[:3]]
  # cutscene scripts: StartCutScene("X") in any script (creature ones too) or dialogue action
  todo = set()
  for s in list(bcs.index()["users"]) + list(ow):
    b = ie.read(s, "BCS")
    if b:
      for m in re.finditer(rb'"([A-Za-z0-9_#]{1,8})"', b):
        pass
      try:
        for _, resp in bcs.parse(b):
          for _, al in resp:
            for t, _a in al:
              for m in re.finditer(r'StartCutScene\("([^"]+)"\)', t): todo.add((m.group(1).upper(), s))
      except ValueError:
        pass
  for dname, _i, txt in dlg_actions():
    for m in re.finditer(r'StartCutScene\(\s*"([^"]+)"\s*\)', txt, re.I): todo.add((m.group(1).upper(), "dlg:" + dname))
  seen = set()
  while todo:
    c, by = todo.pop()
    ow.setdefault(c, []).append("cut<" + by)
    if c in seen: continue
    seen.add(c)
    b = ie.read(c, "BCS")
    if not b: continue
    try:
      for _, resp in bcs.parse(b):
        for _, al in resp:
          for t, _a in al:
            for m in re.finditer(r'StartCutScene\("([^"]+)"\)', t): todo.add((m.group(1).upper(), c))
    except ValueError:
      pass
  return ow


_DLG = None


def dlg_actions():
  """[(DLG, action index, text)] from every DLG's action table."""
  global _DLG
  if _DLG is not None: return _DLG
  out = []
  for n in bcs._names("DLG"):
    d = ie.read(n, "DLG")
    if not d or d[:4] != b"DLG ": continue
    ao, ac = _u32(d, 0x28), _u32(d, 0x2C)
    for i in range(ac):
      o, l = struct.unpack_from("<II", d, ao + i * 8)
      out.append((n, i, d[o:o + l].decode("latin1", "replace").replace("\r", " ").replace("\n", " ")))
  _DLG = out
  return out


def blocks():
  """[(id, script, owners, cats, trig, act)] for every block of every non-creature script."""
  out = []
  for s, ow in sorted(owners().items()):
    b = ie.read(s, "BCS")
    if not b: continue
    try:
      bl = bcs.parse(b)
    except ValueError:
      continue
    for i, (trs, resp) in enumerate(bl):
      trig = " & ".join(t for t, _ in trs)
      act = " | ".join("; ".join(t for t, _ in al) for _, al in resp)
      out.append(("%s#%d" % (s, i), s, ow, cats_of(trig, act), trig, act))
  return out


def area_features():
  """[(id, area, kind, text)] per area feature that can put a creature into a fight: spawn points, rest
  interruptions, actors with an hour schedule, projectile traps."""
  out = []
  for a, r in sorted(areas().items()):
    for i, s in enumerate(r["spawns"]):
      out.append(("%s/spawn%d" % (a, i), a, "SPAWNPOINT", "%s at %d,%d %s every %ds max %d %s hours %06x method %x" % (
        s["name"], s["x"], s["y"], ",".join(c for c in s["cres"] if c), s["freq"], s["max"],
        "on" if s["enabled"] else "off", s["hours"], s["method"])))
    for i, s in enumerate(r["rests"]):
      if any(s["cres"]) and s["enabled"] and (s["day"] or s["night"]):
        out.append(("%s/rest%d" % (a, i), a, "RESTSPAWN", "%s day %d%% night %d%%" % (",".join(c for c in s["cres"] if c), s["day"], s["night"])))
    for n, c, h in r["sched"]:
      out.append(("%s/sched:%s" % (a, c), a, "SCHEDULE", "%s (%s) hours %06x" % (c, n, h)))
    if r["ptraps"]:
      out.append(("%s/ptraps" % a, a, "PTRAP", "%d projectile traps" % r["ptraps"]))
  return out


def dlg_rows():
  out = []
  for n, i, t in dlg_actions():
    c = cats_of("", t)
    out.append(("%s@a%d" % (n, i), n, c, t))
  return out


def saves_by_area():
  m = {}
  if not os.path.isdir(SAVES): return m
  for s in sorted(os.listdir(SAVES)):
    p = os.path.join(SAVES, s)
    if not os.path.isdir(p): continue
    g = [f for f in os.listdir(p) if f.lower().endswith(".gam")]
    if not g: continue
    d = open(os.path.join(p, g[0]), "rb").read(0x48)
    m.setdefault(d[0x40:0x48].split(b"\0")[0].decode("latin1").upper(), []).append(s)
  return m


def load_cover():
  """[(regex over 'id owners cats text', target)] in file order; target = scenario id(s) or 'n/a: reason'."""
  rules = []
  if not os.path.exists(COVER): return rules
  for ln in open(COVER, encoding="utf-8"):
    ln = ln.rstrip("\n")
    if not ln or ln.startswith("#"): continue
    p = ln.split("\t")
    if len(p) < 2: continue
    rules.append((re.compile(p[0]), p[1]))
  return rules


def cover_items():
  """Everything that needs a scenario or an n/a reason: risk blocks, area features, risk dialogue actions."""
  out = []
  for bid, s, ow, c, tr, ac in blocks():
    if risky(c): out.append(("%s %s [%s] IF %s THEN %s" % (bid, ",".join(ow[:4]), " ".join(c), tr, ac), bid))
  for fid, a, k, t in area_features():
    out.append(("%s %s [%s] %s" % (fid, a, k, t), fid))
  for did, n, c, t in dlg_rows():
    if risky(c): out.append(("%s dlg [%s] %s" % (did, " ".join(c), t), did))
  return out


def main(a):
  if not a or a[0] in ("-h", "--help"): print(__doc__); return 0
  cmd, rest = a[0], a[1:]
  opt = {}
  i = 0
  while i < len(rest):
    if rest[i].startswith("--"):
      k = rest[i][2:]
      if k in ("all", "list"): opt[k] = True; i += 1
      else: opt[k] = rest[i + 1]; i += 2
    else:
      opt.setdefault("arg", rest[i]); i += 1
  if cmd == "summary":
    from collections import Counter
    c, kinds = Counter(), Counter()
    for bid, s, ow, cs, tr, ac in blocks():
      ks = sorted({o.split("@")[0].split("<")[0] for o in ow})
      for k in ks:
        kinds[k] += 1
        for x in cs: c[(k, x)] += 1
        if risky(cs): c[(k, "*risk")] += 1
    allc = sorted({x for _, x in c})
    print("%-7s %6s " % ("owner", "blocks") + " ".join("%-9s" % x[:9] for x in allc))
    for k in sorted(kinds):
      print("%-7s %6d " % (k, kinds[k]) + " ".join("%-9s" % (c[(k, x)] or "") for x in allc))
    from collections import Counter as C2
    print("area features:", dict(C2(k for _, _, k, _ in area_features())))
    dc = C2(x for _, _, cs, _ in dlg_rows() for x in cs)
    print("dialogue actions: %d, risk %d; %s" % (len(dlg_actions()), sum(1 for r in dlg_rows() if risky(r[2])), dict(dc)))
  elif cmd == "blocks":
    for bid, s, ow, cs, tr, ac in blocks():
      if not opt.get("all") and not risky(cs): continue
      if opt.get("cat") and opt["cat"].upper() not in cs: continue
      if opt.get("owner") and not any(o.startswith(opt["owner"]) for o in ow): continue
      if opt.get("script") and s != opt["script"].upper(): continue
      print("%-12s %-34s [%s] IF %s THEN %s" % (bid, ",".join(ow[:2])[:34] + ("+%d" % (len(ow) - 2) if len(ow) > 2 else ""),
                                               " ".join(cs), tr[:140], ac[:220]))
  elif cmd == "areas":
    sv = saves_by_area()
    for ar, r in sorted(areas().items()):
      if opt.get("arg") and ar != opt["arg"].upper(): continue
      feats = [f for f in area_features() if f[1] == ar]
      if not opt.get("arg") and not feats and r["script"] in ("", "NONE"): continue
      print("%s script %s  saves %s" % (ar, r["script"] or "-", " ".join(x[3:9] for x in sv.get(ar, [])) or "-"))
      for f in feats: print("   %-10s %s" % (f[2], f[3][:150]))
  elif cmd == "dlg":
    for did, n, cs, t in dlg_rows():
      if not risky(cs): continue
      if opt.get("cat") and opt["cat"].upper() not in cs: continue
      print("%-14s [%s] %s" % (did, " ".join(cs), t[:200]))
  elif cmd == "cover":
    rules, miss, hit = load_cover(), [], {}
    for line, key in cover_items():
      m = next((t for rx, t in rules if rx.search(line)), None)
      if m is None: miss.append(line)
      else: hit.setdefault(m, []).append(key)
      if opt.get("list"): print("%-24s %s" % ((m or "UNCOVERED")[:24], line[:170]))
    print("cover: %d items, %d covered by %d rules, %d uncovered" % (len(miss) + sum(len(v) for v in hit.values()),
                                                                     sum(len(v) for v in hit.values()), len(rules), len(miss)))
    if not opt.get("list"):
      for m in miss[:400]: print("  UNCOVERED " + m[:200])
    return 1 if miss else 0
  else:
    print(__doc__)
  return 0


if __name__ == "__main__":
  sys.exit(main(sys.argv[1:]))
