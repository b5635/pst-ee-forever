# SPDX-License-Identifier: GPL-2.0-or-later
"""The sound of rain (src/modules/atmosphere): sounds/rain.ogg -> data/override/PFRAIN.WAV, 16-bit stereo PCM. The recording's ends
already meet, so it loops as it is, and it keeps its own quiet level (the user's call).

  python -I tools/make_rain_sound.py
"""
import subprocess
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
SRC, OUT = ROOT / "sounds" / "rain.ogg", ROOT / "data" / "override" / "PFRAIN.WAV"
RATE = 22050  # the recording's own rate


def main():
  raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(SRC), "-f", "f32le", "-ac", "2", "-ar", str(RATE), "-"],
                       capture_output=True, check=True).stdout
  s = np.frombuffer(raw, "<f4").reshape(-1, 2)
  with wave.open(str(OUT), "wb") as w:
    w.setnchannels(2), w.setsampwidth(2), w.setframerate(RATE)
    w.writeframes((s * 32767).astype("<i2").tobytes())
  print(f"{OUT.name}: {len(s) / RATE:.2f} s, rms {20 * np.log10(s.std()):.1f} dB, peak {np.abs(s).max():.2f}, step at the seam "
        f"{np.abs(s[0] - s[-1]).max():.3f} (largest inside {np.abs(np.diff(s, axis=0)).max():.3f})")


if __name__ == "__main__": main()
