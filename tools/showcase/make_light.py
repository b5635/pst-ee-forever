# SPDX-License-Identifier: GPL-2.0-or-later
"""Cuts the two lighting Shorts from the clips of tools\\showcase\\record_light.ps1 (same layout and sound as
make_short.py: 1080x1920, 60 fps, titles above the 4:5 footage, lofi music under it).

    python -I tools/showcase/make_light.py [--only ignus|layers] [--rec build/rec/light] [--preview]

  ignus  -> build/rec/light/ignus_short.mp4   Ignus at night: his fire lights the Hive, spells, before/after wipes
  layers -> build/rec/light/layers_short.mp4  behind the scenes: height map, normals, AO, creature depth, light, glow

Cut points come from the clips' events files: a row names a 'title X' note of its clip (light_<clip>: title X)
and starts `offset` seconds after it, so a re-recorded clip needs no new times.
Row: clip, title note, offset s, length s, focus x, focus y, zoom, title, subtitle, game volume, music volume, next.
"""
import argparse
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_short  # noqa: E402

ROOT = make_short.ROOT
SHORTS = {
    "ignus": [
        ("walk", "walk", 1.0, 4.5, 0.5, 0.48, 1.25, "IGNUS AT NIGHT", "his fire actually lights the street now", 0.8, 0.8, "fade"),
        ("walk", "walk", 5.5, 3.0, 0.5, 0.48, 1.25, "IGNUS AT NIGHT", "and everyone he passes", 0.8, 0.8, "fade"),
        ("walk", "wipe", 0.5, 7.5, 0.5, 0.48, 1.10, "BEFORE / AFTER", "the original game on the left", 0.8, 0.8, "fade"),
        ("spells", "fiery rain", 0.3, 4.0, 0.5, 0.45, 1.20, "FIERY RAIN", "spells light up the whole scene", 0.9, 0.6, "fade"),
        ("spells", "ball lightning", 0.3, 3.5, 0.5, 0.45, 1.20, "BALL LIGHTNING", "", 0.9, 0.6, "fade"),
        ("spells", "hammer", 0.2, 3.0, 0.5, 0.45, 1.20, "SPIRITUAL HAMMER", "", 0.9, 0.6, "fade"),
        ("spells", "magic missile", 0.2, 2.6, 0.5, 0.45, 1.20, "MAGIC MISSILE", "", 0.9, 0.6, "fade"),
        ("spells", "infernal orb", 0.2, 3.0, 0.5, 0.45, 1.20, "INFERNAL ORB", "", 0.9, 0.6, "fade"),
        ("spells", "split", 0.2, 4.5, 0.5, 0.45, 1.10, "ORIGINAL | NEW", "same frame, same spell", 0.9, 0.6, "fade"),
        ("walk", "half", 0.3, 3.5, 0.5, 0.48, 1.10, "ORIGINAL | NEW", "", 0.8, 0.8, "fade"),
    ],
    "layers": [
        ("layers", "vanilla", 0.2, 2.4, 0.5, 0.48, 1.15, "HOW IT WORKS", "the original: one flat painting", 0.6, 0.8, "fade"),
        ("layers", "height", 0.0, 4.6, 0.5, 0.48, 1.15, "HEIGHT MAP", "every pixel knows how high it is", 0.6, 0.8, "fade"),
        ("layers", "normals", 0.0, 4.6, 0.5, 0.48, 1.15, "NORMALS", "which way every surface faces", 0.6, 0.8, "fade"),
        ("layers", "ao", 0.0, 3.6, 0.5, 0.48, 1.15, "AMBIENT OCCLUSION", "how tucked away each spot is", 0.6, 0.8, "fade"),
        ("layers", "sprites", 0.0, 4.4, 0.5, 0.48, 1.15, "CREATURE DEPTH", "every animation frame has its own depth map", 0.6, 0.8, "fade"),
        ("layers", "light", 0.0, 5.6, 0.5, 0.48, 1.15, "LIGHT + SHADOWS", "worked out per pixel, every frame", 0.6, 0.8, "fade"),
        ("layers", "lit", 0.0, 5.3, 0.5, 0.48, 1.15, "ALL TOGETHER", "", 0.7, 0.8, "fade"),
        ("layers", "glow", 0.2, 3.8, 0.5, 0.45, 1.15, "GLOW MASK", "what counts as a light source", 0.8, 0.6, "fade"),
        ("layers", "glow lit", 0.2, 3.8, 0.5, 0.45, 1.15, "GLOW MASK", "so spells light the room", 0.8, 0.6, "fade"),
        ("layers", "back to vanilla", 0.0, 7.0, 0.5, 0.48, 1.10, "BEFORE / AFTER", "", 0.7, 0.8, "fade"),
    ],
}
OUTROS = {
    "ignus": (("PLANESCAPE: TORMENT", "EE FOREVER BETA"), "dynamic lighting, free mod", "github.com/b5635/pst-ee-forever", 4.0),
    "layers": (("PLANESCAPE: TORMENT", "EE FOREVER BETA"), "depth maps from the GemRB project", "github.com/b5635/pst-ee-forever", 4.0),
}


def titles(rec, clip):
    """'title X' notes of a clip -> {X: second in the video}"""
    out = {}
    path = os.path.join(rec, clip + ".events.txt")
    for line in open(path, encoding="utf-8-sig"):
        m = re.match(r"\s*(-?[\d.]+)\s+lua note: light_\w+: title (.+?)\s*$", line)
        if m and m.group(2) not in out:
            out[m.group(2)] = float(m.group(1))
    return out


def segments(rec, rows):
    marks, segs = {}, []
    for clip, mark, off, dur, fx, fy, zoom, title, sub, gv, mv, nxt in rows:
        if clip not in marks:
            marks[clip] = titles(rec, clip)
        if mark not in marks[clip]:
            sys.exit(f"light: {clip}.events.txt has no 'title {mark}' (re-record: tools\\showcase\\record_light.ps1 -Only {clip})")
        segs.append((clip, round(marks[clip][mark] + off, 2), dur, fx, fy, zoom, title, sub, gv, mv, nxt))
    return segs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rec", default=os.path.join(ROOT, "build", "rec", "light"))
    ap.add_argument("--only", choices=sorted(SHORTS))
    ap.add_argument("--preview", action="store_true")
    a = ap.parse_args()
    rc = 0
    for name, rows in SHORTS.items():
        if a.only and a.only != name:
            continue
        missing = sorted({r[0] for r in rows if not os.path.exists(os.path.join(a.rec, r[0] + ".mp4"))})
        if missing:
            sys.exit("light: missing clips " + ", ".join(missing) + " (tools\\showcase\\record_light.ps1 -Only ...)")
        make_short.SEGMENTS = segments(a.rec, rows)
        make_short.NOTES = {}
        make_short.OUTRO = OUTROS[name]
        out = os.path.join(a.rec, f"{name}_short{'_preview' if a.preview else ''}.mp4")
        rc = rc or make_short.build(a.rec, out, a.preview)
    sys.exit(rc)


if __name__ == "__main__":
    main()
