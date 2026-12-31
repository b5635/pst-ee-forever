# SPDX-License-Identifier: GPL-2.0-or-later
"""The mod's own interface sounds as game resources: sounds/*.wav -> data/override/PF*.WAV (Ogg Vorbis, as the Enhanced
Edition keeps its own WAVs; the engine reads Ogg behind a .WAV name).

They play through the game's sound mixer on the interface channel (src/modules/sound/ui_sounds.cpp), so the game's volume
sliders reach them. Before 0.6.2 they played through Windows' PlaySound (the system's own volume, always full) and on Linux
straight into OpenAL at full gain. The table is UI_SOUNDS in src/modules/sound/ui_sound_logic.h; tests/tools/test_ui_sounds.py
checks that both agree and that every copy is as long as its recording.

buff_wear_off.wav and paralyze.wav are the .ogg beside them, 10 dB quieter (they came about 15 dB louder than the saving throws):
  ffmpeg -i sounds/paralyze.ogg -af volume=-10dB -c:a pcm_s16le sounds/paralyze.wav

  python -I tools/make_ui_sounds.py            (needs ffmpeg with libvorbis)
"""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TABLE = ROOT / "src" / "modules" / "sound" / "ui_sound_logic.h"


def table():
  """(file in sounds/, resref) pairs from the C++ table, so there is one list."""
  text = TABLE.read_text(encoding="utf-8")
  return re.findall(r'\{UiSound::\w+,\s*"([a-z_]+\.wav)",\s*"(PF[A-Z0-9]{1,6})"\}', text)


def main():
  rows = table()
  if not rows:
    sys.exit("no rows in " + str(TABLE))
  for wav, res in rows:
    src, out = ROOT / "sounds" / wav, ROOT / "data" / "override" / (res + ".WAV")
    # -ar/-ac kept: the roll panel's timings are counted in the recording (RollTiming in src/modules/rolls/d20.h)
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(src), "-c:a", "libvorbis", "-q:a", "6", "-map_metadata", "-1",
                    "-f", "ogg", str(out)], check=True)
    print(f"{wav} -> {out.name} ({out.stat().st_size // 1024} KB)")


if __name__ == "__main__":
  main()
