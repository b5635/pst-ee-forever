# SPDX-License-Identifier: GPL-2.0-or-later
"""Transcribes a recorded clip's sound with faster-whisper (python -m pip install --user faster-whisper), one line per
spoken segment with its second in the video, so a Short's cut points can be read instead of listened to.

    python -P tools/showcase/transcribe.py build/rec/revoiced/dhall.mp4 [--model small.en] [--words]

Writes <clip>.words.txt next to the clip (default) and prints it.
"""
import argparse
import os
import subprocess

import numpy as np

from faster_whisper import WhisperModel


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("clips", nargs="+")
    ap.add_argument("--model", default="small.en")
    ap.add_argument("--words", action="store_true", help="also each word's start second (exact cut points)")
    a = ap.parse_args()
    model = WhisperModel(a.model, device="cpu", compute_type="int8")
    for clip in a.clips:
        # decoded by ffmpeg (faster-whisper's PyAV call breaks with newer av releases)
        pcm = subprocess.run(["ffmpeg", "-loglevel", "error", "-i", clip, "-ac", "1", "-ar", "16000", "-f", "s16le", "-"],
                             capture_output=True, check=True).stdout
        audio = np.frombuffer(pcm, np.int16).astype(np.float32) / 32768.0
        segs, _ = model.transcribe(audio, language="en", vad_filter=True, word_timestamps=a.words)
        lines = []
        for s in segs:
            lines.append(f"{s.start:8.2f} {s.end:8.2f}  {s.text.strip()}")
            if a.words:
                lines.append("          " + " ".join(f"{w.start:.2f}|{w.word.strip()}" for w in s.words))
        out = os.path.splitext(clip)[0] + ".words.txt"
        with open(out, "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
        print(f"== {clip}")
        print("\n".join(lines))


if __name__ == "__main__":
    main()
