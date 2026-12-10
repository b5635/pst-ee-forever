# SPDX-License-Identifier: GPL-2.0-or-later
"""Dice sounds for the initiative throw (src/modules/tbc/init_dice.h InitSoundRes), from real recordings: Kenney's
"Casino Audio" 1.1 (CC0, https://kenney.nl/assets/casino-audio, mirrored on OpenGameArt). Credit is not required by
CC0; Kenney is named here all the same.

  python -I tools/make_dice_sounds.py

downloads the pack to build/sfx_src/kenney_casino/ when it is not there (checked by SHA-256), and writes
data/override/PFDTHR1..4.WAV (one die landing, with its own bounces and roll: die-throw-1..4) and PFDMNY1..3.WAV
(a handful landing together: dice-throw-1..3) as 16-bit mono PCM WAV, 44.1 kHz, the leading silence cut so the
first click lands on the die's first floor hit. Needs ffmpeg (C:/ffmpeg/bin or on PATH).
"""
import hashlib
import shutil
import subprocess
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "build" / "sfx_src" / "kenney_casino"
ZIP = SRC / "kenney_casino-audio.zip"
URL = "https://opengameart.org/sites/default/files/kenney_casino-audio.zip"
SHA256 = "f36250766ac5bc378c13708ddf12a23a8e54a3251f8d482c7536e51b5dbafa18"
OUT = ROOT / "data" / "override"
SOUNDS = {f"PFDTHR{i}": f"die-throw-{i}.ogg" for i in range(1, 5)}
SOUNDS.update({f"PFDMNY{i}": f"dice-throw-{i}.ogg" for i in range(1, 4)})
OLD = [f"PFD{k}{i}.WAV" for k in ("CLK", "SFT") for i in range(1, 5)] + [f"PFD{k}{i}.WAV" for k in ("KNK", "ROL") for i in range(1, 4)]


def ffmpeg():
  for p in (Path("C:/ffmpeg/bin/ffmpeg.exe"), shutil.which("ffmpeg")):
    if p and Path(p).exists():
      return str(p)
  raise SystemExit("ffmpeg not found")


def fetch():
  SRC.mkdir(parents=True, exist_ok=True)
  if not ZIP.exists():
    print(f"downloading {URL}")
    with urllib.request.urlopen(URL) as r:
      ZIP.write_bytes(r.read())
  got = hashlib.sha256(ZIP.read_bytes()).hexdigest()
  if got != SHA256:
    raise SystemExit(f"{ZIP}: SHA-256 {got}, expected {SHA256} (a changed pack: check it, then update SHA256)")


def main():
  fetch()
  ff = ffmpeg()
  OUT.mkdir(parents=True, exist_ok=True)
  with zipfile.ZipFile(ZIP) as z:
    names = {Path(n).name: n for n in z.namelist()}
    for res, ogg in SOUNDS.items():
      tmp = SRC / ogg
      tmp.write_bytes(z.read(names[ogg]))
      dst = OUT / f"{res}.WAV"
      # cut the silence before the first hit (-50 dB), keep the rest as recorded
      subprocess.run([ff, "-v", "error", "-y", "-i", str(tmp), "-af", "silenceremove=start_periods=1:start_threshold=-50dB",
                      "-ac", "1", "-ar", "44100", "-c:a", "pcm_s16le", str(dst)], check=True)
      print(f"{dst.name} <- {ogg} ({dst.stat().st_size} bytes)")
  for old in OLD:  # the earlier synthesized set
    if (OUT / old).exists():
      (OUT / old).unlink()
      print(f"removed {old}")


if __name__ == "__main__":
  main()
