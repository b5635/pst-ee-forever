# SPDX-License-Identifier: GPL-2.0-or-later
"""Baldur's Gate II's original player voices as voice sets for a character a player makes. Data only: nothing in the DLL
reads it yet, and neither deploy nor the release zip takes it along.

  python -I tools/voicesets.py import [--bg2 DIR]   BG2:EE -> data/voicesets/*.WAV + voicesets.tsv (old files there go)
  python -I tools/voicesets.py check                files and table agree (exit 1 if not)

Left out: the BDTP* voices Beamdog added, the battle cry and the critical hit line. Casting has no line here: [sound]
cast_chants does that.

voicesets.tsv: set, slot (index into a CRE's sounds at 0xA4), file, text. Some lines move, because PST:EE uses their BG2 slot
for something else (LINES below): the rare select lines go to 35 and 36, where PST looks for them (BG2 has action 4..7 there,
now 79..82), and hidden / spell interrupted / trap set go from 70..72 (PST: Negative Plane, Carceri, Curst) to 76..78.
The last letter of a file follows PST:EE's CSOUND.2DA; it has none yet for slots 66..69, 76..82 (ours: free characters).
"""
import argparse
import os
import re
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.append(HERE)  # after the standard library: tools/re.py must not shadow `re`
import ieres  # noqa: E402

BG2 = "E:/Baldur's Gate II - Enhanced Edition"
OUT = os.path.join(ROOT, "data", "voicesets")
VOICES = ["FEMALE1", "FEMALE2", "FEMALE3", "FEMALE4", "MALE1", "MALE2", "MALE3", "MALE4", "MALE5"]
# BG2 slot -> (our slot, last letter of our file)
LINES = {
    6: (6, "B"), 7: (7, "C"), 8: (8, "D"),                                  # leader, tired, bored
    18: (18, "L"), 19: (19, "M"), 20: (20, "E"),                            # damage, dying, hurt
    26: (26, "F"), 27: (27, "G"), 28: (28, "H"),                            # select 1..3
    32: (32, "I"), 33: (33, "J"), 34: (34, "K"),                            # action 1..3
    63: (35, "S"), 64: (36, "T"),                                           # rare select 1, 2
    66: (66, "1"), 67: (67, "2"), 68: (68, "3"), 69: (69, "4"),             # critical miss, no effect, inventory full, pickpocket
    70: (76, "5"), 71: (77, "6"), 72: (78, "7"),                            # hidden, spell interrupted, trap set
    35: (79, "8"), 36: (80, "9"), 37: (81, "X"), 38: (82, "Y"),             # action 4..7
}
LEFT_OUT = {9, 10, 11, 65}  # battle cry (the same file three times), critical hit
# BG2's lines are quieter than PST's companions (median RMS of the spoken parts -23.6 against -20.5 dBFS). One gain in dB
# per set, so a set's shouts and mutters keep their distance; a limiter holds the peaks at -1 dBFS.
GAINS = {"FEMALE1": 1.0, "FEMALE2": 5.8, "FEMALE3": 0.9, "FEMALE4": 2.0, "MALE1": 3.9, "MALE2": 8.4, "MALE3": 1.1,
         "MALE4": 3.3, "MALE5": 3.2}


def clean(text):
  """The spoken words: without the voice director's notes in brackets."""
  return " ".join(re.sub(r"\[[^\]]*\]", " ", text).split())


def louder(data, db):
  """The Ogg file `db` louder (needs ffmpeg)."""
  af = f"volume={db}dB,alimiter=limit=0.891:level=false:latency=true"
  return subprocess.run(["ffmpeg", "-v", "error", "-i", "pipe:0", "-af", af, "-c:a", "libvorbis", "-q:a", "6",
                         "-fflags", "+bitexact", "-flags:a", "+bitexact", "-f", "ogg", "pipe:1"],
                        input=data, capture_output=True, check=True).stdout


def cmd_import(a):
  ieres.GAME, ieres._override = a.bg2, {}
  sounds = os.path.join(a.bg2, "lang", "en_US", "sounds")
  loose = {f.upper(): f for f in os.listdir(sounds)}
  rows = [r.split() for r in ieres.read("CHARSND", "2DA").decode("latin1").split("\n")[2:] if r.strip()]
  ieres.tlk(0)
  table, files = [], {}
  for name in VOICES:
    col = rows[0].index(name) + 1
    for r in rows[1:]:
      slot, ref = int(r[0]), int(r[col])
      if ref <= 0 or slot in LEFT_OUT:
        continue
      ours, letter = LINES[slot]  # a KeyError = a line nobody decided about
      res = struct.unpack_from("8s", ieres._tlk, 18 + ref * 26 + 2)[0].rstrip(b"\0").decode("latin1").upper()
      f = f"{name}{letter}.WAV"
      with open(os.path.join(sounds, loose[res + ".WAV"]), "rb") as h:
        files[f] = louder(h.read(), GAINS[name])
      table.append((name, ours, f, clean(ieres.tlk(ref).encode("latin1").decode("utf-8"))))
  os.makedirs(OUT, exist_ok=True)
  for f in os.listdir(OUT):
    if f.endswith(".WAV") and f not in files:
      os.remove(os.path.join(OUT, f))
  for f, data in files.items():
    with open(os.path.join(OUT, f), "wb") as h:
      h.write(data)
  with open(os.path.join(OUT, "voicesets.tsv"), "w", encoding="utf-8", newline="\n") as h:
    h.write("set\tslot\tfile\ttext\n")
    h.writelines("\t".join(map(str, r)) + "\n" for r in sorted(table))
  return cmd_check(a)


def cmd_check(_a):
  letters = dict(LINES.values())
  bad, seen, count = [], set(), {}
  with open(os.path.join(OUT, "voicesets.tsv"), encoding="utf-8") as h:
    rows = [r.rstrip("\n").split("\t") for r in h][1:]
  for name, slot, f, _text in rows:
    seen.add(f)
    count.setdefault(name, set()).add(int(slot))
    if f != f"{name}{letters.get(int(slot), '?')}.WAV" or len(f) > 12:
      bad.append(f"{f}: wrong name for slot {slot}")
    p = os.path.join(OUT, f)
    if not os.path.exists(p):
      bad.append(f"{f}: missing")
      continue
    with open(p, "rb") as h:
      if h.read(4) != b"OggS":
        bad.append(f"{f}: not Ogg")
  bad += [f"{f}: not in the table" for f in os.listdir(OUT) if f.endswith(".WAV") and f not in seen]
  bad += [f"{n}: slots differ" for n in VOICES if count.get(n) != set(letters)]
  bad += [f"{n}: not a voice of ours" for n in count if n not in VOICES]
  print(*bad, sep="\n", end="\n" if bad else "")
  print(f"{len(count)} voice sets, {len(rows)} lines, {len(bad)} problems")
  return 1 if bad else 0


def main():
  p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
  p.add_argument("cmd", choices=["import", "check"])
  p.add_argument("--bg2", default=BG2)
  a = p.parse_args()
  return {"import": cmd_import, "check": cmd_check}[a.cmd](a)


if __name__ == "__main__":
  sys.exit(main())
