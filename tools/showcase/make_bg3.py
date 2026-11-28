# SPDX-License-Identifier: GPL-2.0-or-later
"""Cuts the "What if Planescape: Torment's combat was like Baldur's Gate 3?" Short (1080x1920, 60 fps) from the clips
of tools\\showcase\\record_bg3.ps1 (build/rec/bg3/<clip>.mp4), with make_short.py's layout (title band, 4:5 footage
over its own blurred frame, cross-fades, loudness -14 LUFS).

    python -I tools/showcase/make_bg3.py [--music FILE] [--music-start S] [--preview] [--out FILE]

Music: the PST soundtrack's "Sewer Battle" from 0:50 (not in git: pass --music if it is elsewhere). The game sound
(swings, spells, voices) stays under it. SEGMENTS rows as in make_short.py: clip, start s, length s, focus x/y
(0..1 of the 16:9 frame), zoom, title, subtitle, game volume, music volume, transition into the next row.
Times come from build/rec/bg3/<clip>.events.txt (log notes at their second in the video).
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_short as ms  # noqa: E402

ROOT = ms.ROOT
MUSIC = r"E:\ffDownloads\31. Sewer Battle.mp3"
MUSIC_START = 50.0

#            clip     start  len   fx    fy    zoom  title                         subtitle                            game music next
T, U = "WHAT IF PLANESCAPE: TORMENT", "had Baldur's Gate 3 combat?"
# combat clips only: one title for the whole Short, the fight named under the footage (NOTES)
SEGMENTS = [
    ("ax",           38.0,  4.0, 0.40, 0.45, 1.10, T, U, 0.9, 0.8, "cut"),
    ("ax",           42.2,  5.6, 0.45, 0.45, 1.10, T, U, 1.0, 0.7, "fade"),
    ("trias",        32.0,  4.0, 0.42, 0.42, 1.25, T, U, 0.9, 0.7, "fade"),
    ("fiend",        45.0,  4.6, 0.50, 0.42, 1.35, T, U, 0.9, 0.7, "fade"),
    ("bar",          60.5,  5.0, 0.40, 0.42, 1.25, T, U, 1.0, 0.7, "fade"),
    ("spells",       28.0,  5.4, 0.45, 0.48, 1.05, T, U, 0.9, 0.7, "fade"),
    ("transcendent", 47.6,  3.6, 0.48, 0.58, 1.20, T, U, 1.0, 0.7, "fade"),
    ("hezobol",      48.8,  3.8, 0.49, 0.42, 1.20, T, U, 0.9, 0.7, "fade"),
    ("trias",        57.4,  5.2, 0.52, 0.40, 1.25, T, U, 0.9, 0.7, "fade"),
    ("spells",       75.2,  3.2, 0.50, 0.50, 1.10, T, U, 0.9, 0.7, "fade"),
    ("thorn",        66.8,  4.4, 0.50, 0.45, 1.10, T, U, 0.9, 0.7, "fade"),
    ("spells",       51.0,  4.0, 0.50, 0.50, 1.15, T, U, 0.9, 0.7, "fade"),
    ("hezobol",     117.8,  3.8, 0.50, 0.40, 1.20, T, U, 0.9, 0.7, "fade"),
    ("transcendent", 80.4,  5.4, 0.50, 0.55, 1.15, T, U, 1.0, 0.7, "fade"),
]
NOTES = {
    "ax": "Dak'kon: Ax of Torment",
    "trias": "Trias the Betrayer",
    "fiend": "The Fiend from Moridor's Box",
    "spells": "The Hive at night",
    "hezobol": "Hezobol, Carceri",
    "thorn": "Lady Thorncombe",
    "transcendent": "The Transcendent One",
    "bar": "The Smoldering Corpse Bar",
}
NAME = "Planescape: Torment EE Forever"
OUTRO = (("PLANESCAPE: TORMENT", "EE FOREVER"), "a free mod for Planescape: Torment EE", "github.com/b5635/pst-ee-forever", 4.0)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rec", default=os.path.join(ROOT, "build", "rec", "bg3"))
    ap.add_argument("--music", default=MUSIC)
    ap.add_argument("--music-start", type=float, default=MUSIC_START)
    ap.add_argument("--out", default=None)
    ap.add_argument("--preview", action="store_true")
    a = ap.parse_args()
    missing = sorted({s[0] for s in SEGMENTS if not os.path.exists(os.path.join(a.rec, s[0] + ".mp4"))})
    if missing:
        sys.exit("bg3: missing clips " + ", ".join(missing) + " (tools\\showcase\\record_bg3.ps1 -Only ...)")
    if not os.path.exists(a.music):
        sys.exit("bg3: no music file " + a.music + " (--music)")
    ms.SEGMENTS, ms.NAME, ms.NOTES, ms.OUTRO = SEGMENTS, NAME, NOTES, OUTRO
    ms.MUSIC, ms.MUSIC_START = a.music, a.music_start
    out = a.out or os.path.join(a.rec, "bg3_short_preview.mp4" if a.preview else "bg3_short.mp4")
    sys.exit(ms.build(a.rec, out, a.preview))


if __name__ == "__main__":
    main()
