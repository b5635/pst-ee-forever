# SPDX-License-Identifier: GPL-2.0-or-later
"""Footsteps for PST:EE ([sound] footsteps), under the names the game asks for.

PST:EE's engine still plays a step every few ticks of a walk (CGameSprite::AIUpdateWalk, lin 51FFA0) on channels 18 and 19; it is
silent only because the game ships no such sounds. Two sets, both in data/footsteps:
  PFS<floor>[C|P]<n>  Torment's own bodies (src/modules/sound/footstep_logic.h): Icewind Dale's steps, the fuller set, alone or with
                      its chain (C) or plate (P) mixed in. IWD has no water: BG2's.
  WAL_nn[A..D]        what the engine asks for by itself, for BG2 bodies that mods bring: BG2's.
BG2 and IWD play these channels at 25 % (SNDCHANN.2DA), PST at 100 %, so our copies are that much quieter.

  python -I tools/footsteps.py extract   data/footsteps/*.WAV (needs BG2:EE, IWD:EE and ffmpeg)
  python -I tools/footsteps.py check     every sound that can be asked for is there
"""
import math
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)  # after the standard library: tools/re.py must not shadow `re`
BG2 = "E:/Baldur's Gate II - Enhanced Edition"
IWD = "E:/Icewind Dale Enhanced Edition"
OUT = os.path.join(os.path.dirname(HERE), "data", "footsteps")
VOLUME = 0.25

# CGameAnimationType*::GetSndWalk: WAL_01 water, 02 wood, 03 stone, 04 dirt and grass, 05 stone in tombs, 06 soft, MT metal feet.
WAL = [f"WAL_0{i}{v}" for i in range(1, 7) for v in ("", "A", "B", "C", "D")] + ["WAL_MT", "WAL_MTA", "WAL_MTB", "WAL_MTC"]

# floor letter -> (game, takes, loudness a step gets on average: dB of its loudest 50 ms). Letters and counts: footstep_logic.h.
FLOORS = {
    "S": (IWD, [f"FS_STON{i}" for i in range(1, 7)], -27),
    "W": (IWD, [f"FS_WOOD{i}" for i in range(1, 7)], -27),
    "D": (IWD, [f"FS_DIRT{i}" for i in range(1, 7)], -31),
    "G": (IWD, [f"FS_GRAS{i}" for i in range(1, 7)], -33),
    "T": (IWD, [f"FS_TOMB{i}" for i in range(1, 7)], -29),
    "A": (BG2, ["WAL_01", "WAL_01A", "WAL_01B", "WAL_01C", "WAL_01D"], -31),
}
# The armour over it, as loud on every floor.
ARMOR = {"C": ([f"A_CHAIN{i}" for i in range(1, 7)], -33), "P": ([f"A_PLATE{i}" for i in range(1, 9)], -30)}
NAMES = WAL + [f"PFS{f}{a}{i + 1}" for f, (_, takes, _) in FLOORS.items() for a in ("", "C", "P") for i in range(len(takes))]


def level(sound):
  """Loudest 50 ms in dB."""
  import array
  p = subprocess.run(["ffmpeg", "-v", "error", "-i", "-", "-f", "s16le", "-ac", "1", "-ar", "22050", "-"], input=sound, capture_output=True, check=True)
  d = array.array("h", p.stdout)
  w = 1102
  rms = max(math.sqrt(sum(x * x for x in d[i:i + w]) / w) for i in range(0, max(1, len(d) - w), w // 4))
  return 20 * math.log10(max(rms, 1) / 32768)


def extract():
  import tempfile

  import ieres
  os.makedirs(OUT, exist_ok=True)
  raw = {}
  for game, names in ((BG2, WAL), (IWD, [n for g, t, _ in FLOORS.values() if g == IWD for n in t] + [n for t, _ in ARMOR.values() for n in t])):
    ieres.GAME, ieres._bifs = game, {}
    key = ieres.load_key()
    raw.update({n: ieres.from_bif(*key[(n, "WAV")]) for n in names})

  with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(6) as ex:
    for n, b in raw.items():
      with open(os.path.join(tmp, n), "wb") as f:
        f.write(b)
    loud = dict(zip(raw, ex.map(level, raw.values())))

    def up(names, target):  # one gain a set: a soft take stays softer than a hard one
      return target - sum(loud[n] for n in names) / len(names)

    def make(job):
      out, parts = job
      inputs = [x for n, _ in parts for x in ("-i", os.path.join(tmp, n))]
      vol = ";".join(f"[{i}]aresample=22050,pan=mono|c0=c0,volume={g:.2f}dB[v{i}]" for i, (_, g) in enumerate(parts))
      mix = "".join(f"[v{i}]" for i in range(len(parts))) + f"amix=inputs={len(parts)}:duration=longest:normalize=0"
      subprocess.run(["ffmpeg", "-v", "error", "-y", *inputs, "-filter_complex", f"{vol};{mix}", "-ac", "1", "-ar", "22050", "-c:a", "libvorbis",
                      "-q:a", "5", "-map_metadata", "-1", "-fflags", "+bitexact", "-flags:a", "+bitexact", "-f", "ogg",
                      os.path.join(OUT, out + ".WAV")], check=True)
    jobs = [(n, [(n, 20 * math.log10(VOLUME))]) for n in WAL]
    for k, (f, (_, takes, target)) in enumerate(FLOORS.items()):
      for i, n in enumerate(takes):
        step = (n, up(takes, target))
        jobs.append((f"PFS{f}{i + 1}", [step]))
        for a, (layer, loudness) in ARMOR.items():
          jobs.append((f"PFS{f}{a}{i + 1}", [step, (layer[(i + k) % len(layer)], up(layer, loudness))]))
    list(ex.map(make, jobs))
  print(f"{len(jobs)} sounds -> {OUT}")


def check():
  have = {f for f in os.listdir(OUT)}
  want = {n + ".WAV" for n in NAMES}
  for f in sorted(want - have):
    print("missing", f)
  for f in sorted(have - want):
    print("nobody asks for", f)
  print(f"{len(have)} sounds, {len(want ^ have)} problems")
  return 1 if want ^ have else 0


if __name__ == "__main__":
  what = sys.argv[1] if len(sys.argv) > 1 else ""
  if what == "extract":
    extract()
  elif what == "check":
    sys.exit(check())
  else:
    sys.exit(__doc__)
