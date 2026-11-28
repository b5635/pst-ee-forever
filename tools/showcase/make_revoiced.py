# SPDX-License-Identifier: GPL-2.0-or-later
"""Cuts the "Planescape: Torment, fully revoiced" Short (1080x1920, 60 fps) from the clips of
tools\\showcase\\record_revoiced.ps1 (build/rec/revoiced/<clip>.mp4), with make_short.py's layout (title band, 4:5
footage over its own blurred frame, cross-fades, loudness -14 LUFS).

    python -I tools/showcase/make_revoiced.py [--music FILE] [--music-start S] [--preview] [--out FILE]

Music: "Deionarra ambient guitar lofi" (sounds/), low under the voices. SEGMENTS rows as in make_short.py: clip,
start s, length s, focus x/y (0..1 of the 16:9 frame), zoom, title, subtitle (the speaker), game volume, music
volume, transition into the next row. Times come from build/rec/revoiced/<clip>.events.txt (the 'short_talk: X
talks' / 'line N' notes and 'voice: dialogue started' lines at their second in the video).
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_short as ms  # noqa: E402

ROOT = ms.ROOT
MUSIC = os.path.join(ROOT, "sounds", "deionarra ambient guitar lofi.mp3")
MUSIC_START = 0.0

T = "PLANESCAPE: TORMENT"
#            clip         start  len   fx    fy    zoom  title subtitle                          game music next
# word times: python -P tools/showcase/transcribe.py --words build/rec/revoiced/<clip>.mp4
SEGMENTS = [
    ("deionarra",  59.1, 10.5, 0.50, 0.50, 1.00, T, "Deionarra",        1.0, 0.30, "fade"),  # thieves of the mind .. my love?
    ("deionarra", 137.0,  9.9, 0.50, 0.50, 1.00, T, "Morte",            1.0, 0.30, "fade"),  # one hell of a book
    ("dhall",      89.9,  6.3, 0.50, 0.50, 1.00, T, "Dhall",            1.0, 0.30, "fade"),  # I have never known you
    ("annah",      42.8,  8.0, 0.50, 0.50, 1.00, T, "Annah",            1.0, 0.30, "fade"),  # pike off, you clueless sod
    ("dakkon",     59.4,  9.5, 0.50, 0.50, 1.00, T, "Dak'kon",          1.0, 0.30, "fade"),  # hail, traveler
    ("ravel",      15.5,  5.2, 0.50, 0.50, 1.00, T, "Ravel Puzzlewell", 1.0, 0.30, "fade"),  # doesn't look much like a myth
    ("ravel",      79.8,  5.9, 0.50, 0.50, 1.00, T, "Fall-from-Grace",  1.0, 0.30, "fade"),  # a lesser tanar'ri, a succubus
    ("deionarra", 117.1,  5.3, 0.50, 0.50, 1.00, T, "Deionarra",        1.0, 0.30, "fade"),  # leave and do not return!
]
NOTES = {c: "Every line voiced, the narration too" for c in ("deionarra", "dhall", "annah", "dakkon", "ravel")}
NAME = "Planescape: Torment EE Forever + PST Revoiced"
OUTRO = (("PLANESCAPE: TORMENT", "FULLY REVOICED"), "PST Revoiced + EE Forever", "github.com/b5635/pst-ee-forever", 4.0)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rec", default=os.path.join(ROOT, "build", "rec", "revoiced"))
    ap.add_argument("--music", default=MUSIC)
    ap.add_argument("--music-start", type=float, default=MUSIC_START)
    ap.add_argument("--out", default=None)
    ap.add_argument("--preview", action="store_true")
    a = ap.parse_args()
    missing = sorted({s[0] for s in SEGMENTS if not os.path.exists(os.path.join(a.rec, s[0] + ".mp4"))})
    if missing:
        sys.exit("revoiced: missing clips " + ", ".join(missing) + " (tools\\showcase\\record_revoiced.ps1 -Only ...)")
    if not os.path.exists(a.music):
        sys.exit("revoiced: no music file " + a.music + " (--music)")
    ms.SEGMENTS, ms.NAME, ms.NOTES, ms.OUTRO = SEGMENTS, NAME, NOTES, OUTRO
    ms.MUSIC, ms.MUSIC_START = a.music, a.music_start
    out = a.out or os.path.join(a.rec, "revoiced_short_preview.mp4" if a.preview else "revoiced_short.mp4")
    sys.exit(ms.build(a.rec, out, a.preview))


if __name__ == "__main__":
    main()
