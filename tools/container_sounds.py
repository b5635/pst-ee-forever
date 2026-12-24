# SPDX-License-Identifier: GPL-2.0-or-later
"""Container open/close sounds for PST:EE - data, switched by [sound] container_sounds.

PST:EE's engine already carries the whole path: CScreenWorld::StartContainer (lin 424720 / win
140364350) and StopContainer (lin 424A30 / win 140367110) read the container's type word, look the
type up in CONTAINR.2DA (SOUND plays on open, CLOSE on close) and hand the resref to
CBaldurEngine::PlayGUISound - a 2D UI sound on the GUI channel, fire and forget. PST is silent only
because it ships neither CONTAINR.2DA nor the twelve sounds BG2:EE names there. This tool copies
BG2:EE's sounds as PFCS01..12.WAV and writes a CONTAINR.2DA that maps every container type onto
them, so the code already in the exe plays them. No engine code is changed. The sounds go to the
override folder (harmless alone: only the 2DA names them); the 2DA goes to data/containers, deployed
to pst_forever/assets/containers, which the DLL hands to the engine as an override folder only while
[sound] container_sounds is on (src/modules/sound/container_sounds.cpp). The engine reads the 2DA
once at startup, so the switch takes effect at the next start. 0.2.8 to 0.3.0 shipped the 2DA in the
override folder, where it is always found: the DLL takes that copy out at start.

  python -I tools/container_sounds.py extract [--bg2 DIR]  BG2:EE's 12 sounds -> data/override/PFCS*.WAV
  python -I tools/container_sounds.py gen     [--bg2 DIR]  data/containers/CONTAINR.2DA (type -> PFCS sound)
  python -I tools/container_sounds.py check                 the 2DA and the twelve sounds are present and sane
  python -I tools/container_sounds.py list                  the type -> sound mapping, one line per type

The CONTAINR.2DA rows are indexed by container type (the engine bounds-checks the type against the
loaded row count, win 140364350), so the rows stay in BG2's type order 0..12 and a type PST does not
use simply never is indexed. The BAM column is set to * : it drives the loot-window icon, and BG2's
icon BAMs (CONTSACK, CONTCHST, ...) do not exist in PST:EE, while * routes to the engine's own
fallback rather than a missing resource. PST-only oddities (coffins stored as chests, the "Spilled
Jar" urn stored as a barrel, ...) resolve through their ARE type, which is all a type-keyed 2DA can
express; the handful whose ARE type does not match their name play that type's sound.
"""
import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.append(HERE)  # after the standard library: tools/re.py must not shadow `re`
import ieres  # noqa: E402

BG2 = "E:/Baldur's Gate II - Enhanced Edition"
OVERRIDE = os.path.join(ROOT, "data", "override")
OUT_2DA = os.path.join(ROOT, "data", "containers", "CONTAINR.2DA")  # -> pst_forever/assets/containers ([sound] container_sounds)

# BG2:EE's twelve container sounds, renamed PFCS01..12. The BG2 names (GAM_12A1, AMB_D05A, ...) are
# also the engine's item/UI sound resrefs, so re-using them here could make other sounds fire; the
# PFCS prefix is ours alone. Every one is Ogg Vorbis in a WAV resource, mono 22050 Hz - the format
# PST:EE already reads for our PFCH* chants and PFSND* maneuver sounds.
SOUNDS = [
    ("PFCS01", "GAM_12A1", "bag / sack open"),
    ("PFCS02", "GAM_12A", "bag / sack close"),
    ("PFCS03", "AMB_D05A", "chest / drawer / crate open"),
    ("PFCS04", "AMB_D05B", "chest / drawer / crate close"),
    ("PFCS05", "AMB_D18", "ground pile / non-visible open"),
    ("PFCS06", "AMB_D08", "table open"),
    ("PFCS07", "AMB_D07", "shelf / altar open"),
    ("PFCS08", "GAM_06", "spellbook open"),
    ("PFCS09", "GAM_05", "spellbook close"),
    ("PFCS10", "AMB_D08G", "corpse / body open"),
    ("PFCS11", "AMB_D12", "barrel open"),
    ("PFCS12", "AMB_D13", "barrel close"),
]

# CONTAINR.2DA row (container type, in the engine's type order 0..12) -> (open resref, close resref).
# Kept in BG2's row order; the engine indexes the row by the container's type word.
TYPE_MAP = {
    "*": ("*", "*"),             # 0  default / unknown type: no sound
    "BAG": ("PFCS01", "PFCS02"),         # 1
    "CHEST": ("PFCS03", "PFCS04"),       # 2
    "DRAWER": ("PFCS03", "PFCS04"),      # 3
    "PILE": ("PFCS05", "*"),             # 4
    "TABLE": ("PFCS06", "*"),            # 5
    "SHELF": ("PFCS07", "*"),            # 6
    "ALTAR": ("PFCS07", "*"),            # 7
    "NONVISIBLE": ("PFCS05", "*"),       # 8
    "SPELLBOOK": ("PFCS08", "PFCS09"),   # 9
    "BODY": ("PFCS10", "*"),             # 10
    "BARREL": ("PFCS11", "PFCS12"),      # 11
    "CRATE": ("PFCS03", "PFCS04"),       # 12
}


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


def cmd_extract(a):
  os.makedirs(OVERRIDE, exist_ok=True)
  n = 0
  with Game(a.bg2):
    for pfcs, resref, why in SOUNDS:
      d = ieres.read(resref, "WAV")
      if not d:
        sys.exit(f"{resref}.WAV ({why}) is not in {a.bg2}")
      # BG2:EE keeps them as Ogg Vorbis in the WAV resource; PST:EE reads that the same way.
      if d[:4] not in (b"OggS", b"RIFF", b"WAVC"):
        sys.exit(f"{resref}.WAV: unknown format {d[:4]!r}")
      open(os.path.join(OVERRIDE, f"{pfcs}.WAV"), "wb").write(d)
      n += 1
  print(f"{n} container sounds written to data/override/PFCS*.WAV")


def cmd_gen(a):
  with Game(a.bg2):
    d = ieres.read("CONTAINR", "2DA")
  if not d:
    sys.exit(f"CONTAINR.2DA is not in {a.bg2}")
  # BG2's file is the 2DA V1.0 text format with CRLF endings; normalise so either works.
  lines = d.decode("latin1").replace("\r\n", "\n").split("\n")
  hdr = None
  for i, ln in enumerate(lines):
    t = ln.split()
    if "SOUND" in t and "BAM" in t and "CLOSE" in t:
      hdr = i
      break
  if hdr is None:
    sys.exit("CONTAINR.2DA: no column-header line (SOUND / BAM / CLOSE) found")
  out = lines[:hdr + 1]
  seen = set()
  for ln in lines[hdr + 1:]:
    t = ln.split()
    if not t:
      continue
    key = t[0]
    if key not in TYPE_MAP:
      sys.exit(f"CONTAINR.2DA row {key!r}: add it to TYPE_MAP in tools/container_sounds.py")
    seen.add(key)
    open_s, close_s = TYPE_MAP[key]
    # 11-wide space-padded KEY / SOUND / BAM fields, CLOSE last and unpadded, exactly like BG2.
    # BAM = * : PST:EE has none of BG2's container-icon BAMs, and * takes the engine's own fallback.
    out.append(key.ljust(11) + open_s.ljust(11) + "*".ljust(11) + close_s)
  missing = sorted(set(TYPE_MAP) - seen)
  if missing:
    sys.exit(f"BG2 CONTAINR.2DA has no row for {missing} - check the BG2 install")
  os.makedirs(os.path.dirname(OUT_2DA), exist_ok=True)
  open(OUT_2DA, "wb").write(("\r\n".join(out) + "\r\n").encode("latin1"))
  print(f"CONTAINR.2DA written to {os.path.relpath(OUT_2DA, ROOT)} ({len(out) - hdr - 1} type rows)")


def cmd_check(_a):
  problems = 0
  for pfcs, resref, why in SOUNDS:
    if not os.path.isfile(os.path.join(OVERRIDE, f"{pfcs}.WAV")):
      print(f"data/override/{pfcs}.WAV missing ({why}); run: python -I tools/container_sounds.py extract")
      problems += 1
  if not os.path.isfile(OUT_2DA):
    print("data/containers/CONTAINR.2DA missing; run: python -I tools/container_sounds.py gen")
    return 1
  lines = open(OUT_2DA, encoding="latin1").read().replace("\r\n", "\n").split("\n")
  if not lines or lines[0].strip() != "2DA V1.0":
    print(f"CONTAINR.2DA: first line {(lines[0] if lines else '')!r}, expected '2DA V1.0'")
    problems += 1
  start = 0
  for i, ln in enumerate(lines):
    t = ln.split()
    if "SOUND" in t and "CLOSE" in t:
      start = i + 1
      break
  keys = []
  for ln in lines[start:]:
    t = ln.split()
    if not t:
      continue
    key, snd, bam, cls = (t + ["", "", "", ""])[:4]
    keys.append(key)
    if key not in TYPE_MAP:
      print(f"CONTAINR.2DA: unexpected row {key!r}")
      problems += 1
      continue
    want_o, want_c = TYPE_MAP[key]
    if (snd, bam, cls) != (want_o, "*", want_c):
      print(f"CONTAINR.2DA {key}: got SOUND={snd!r} BAM={bam!r} CLOSE={cls!r}, "
            f"expected SOUND={want_o!r} BAM='*' CLOSE={want_c!r}")
      problems += 1
  if keys != list(TYPE_MAP):
    print(f"CONTAINR.2DA: rows are {keys}, expected the type order {list(TYPE_MAP)}")
    problems += 1
  print(f"CONTAINR.2DA: {len(keys)} type rows checked, {problems} problems")
  return 1 if problems else 0


def cmd_list(_a):
  bg2_of = {p: r for p, r, _w in SOUNDS}

  def fmt(s):
    if s == "*":
      return "-"
    return f"{s} ({bg2_of[s]})" if s in bg2_of else s

  for key, (open_s, close_s) in TYPE_MAP.items():
    print(f"{key:<11} open {fmt(open_s):<18} close {fmt(close_s)}")


def main():
  p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
  sub = p.add_subparsers(dest="cmd", required=True)
  for name in ("extract", "gen"):
    s = sub.add_parser(name)
    s.add_argument("--bg2", default=BG2)
  sub.add_parser("check")
  sub.add_parser("list")
  a = p.parse_args()
  return {"extract": cmd_extract, "gen": cmd_gen, "check": cmd_check, "list": cmd_list}[a.cmd](a) or 0


if __name__ == "__main__":
  sys.exit(main())