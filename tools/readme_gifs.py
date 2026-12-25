# SPDX-License-Identifier: GPL-2.0-or-later
"""Cuts the README GIFs (docs/media) out of screen recordings made with tools\\record.ps1.

    python -I tools/readme_gifs.py [--rec build/rec/short] [--only NAME,...]

Needs ffmpeg and gifski on PATH. Recordings (1920x1080, 30 fps) in build/rec/short:
  tools\\showcase\\record_short.ps1 -Only dice,party8,blood,hammer,moves,spells -Fps 30
    (hammer = Spiritual Hammer at night: lit, off, lit; moves = run, trip, AoO; spells = Ax of Torment, Hammer)
  tbc.mp4: tools\\record.ps1 -Out build\\rec\\short\\tbc.mp4 -Width 1920 -Fps 30 -NoAudio -Launch @{Save='000000126';
    Lua='tools\\showcase\\showcase_fight.lua'; Env=@{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'}; Until='tbc: fight 1 over'; Timeout=300}
smooth_ax.gif: build/rec/spells/outlands.mp4 (60 fps) from tools\\showcase\\record_spells.ps1 -Only outlands: Ax of Torment
  cast twice, engine art first ('title before ax'), then HD + in-between pictures ('title after ax'); times = those
  notes in outlands.events.txt + 1.9 s (as make_spells.py COMPARE).
The NVIDIA/Discord overlay toast shows for the first ~10 s: crop it out or start later.
Times are seconds into the recording: re-check them after a new recording (the log line times minus
'autoload: world ready' give them, ~0.3 s later in the video).
"""
import argparse
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "docs", "media")

# name: (inputs [(file, start, duration)], filter, fps, quality)
CLIPS = {
    "tbc_fight.gif": ([("tbc.mp4", 19.4, 12.5)], "scale=720:-2:flags=lanczos", 15, 75),
    "combat.gif": ([("moves.mp4", 14.6, 7.0)], "crop=1440:810:240:0,scale=720:-2:flags=lanczos", 18, 80),
    "maneuvers.gif": ([("moves.mp4", 32.9, 3.5)], "crop=1280:720:320:200,scale=640:-2:flags=lanczos", 18, 80),
    "spells.gif": ([("spells.mp4", 17.3, 9.0)], "crop=1440:810:240:0,scale=720:-2:flags=lanczos", 18, 80),
    "blood.gif": ([("blood.mp4", 20.5, 8.5)], "crop=1120:630:520:180,scale=640:-2:flags=lanczos", 18, 80),
    "dialogue_roll.gif": ([("dice.mp4", 12.5, 8.8)], "crop=960:1080:480:0,scale=420:-2:flags=lanczos", 18, 80),
    "party8.gif": ([("party8.mp4", 13.6, 27.0)], "scale=640:-2:flags=lanczos", 12, 70),
    # tools/showcase/make_air.py: without, fog and haze, rain. WebP: a GIF loses the thin rain and the dark colours
    "atmosphere.webp": ([("../light/atmosphere.mp4", 0.8, 17.5)], "scale=800:-2:flags=lanczos", 15, 86),
    "lighting_spell.gif": ([("hammer.mp4", 3.0, 2.9), ("hammer.mp4", 6.0, 2.9)],
                           "[0:v]crop=960:600:220:260,scale=450:-2:flags=lanczos,drawbox=x=8:y=8:w=170:h=34:color=black@0.7:t=fill,drawtext=fontfile='C\\:/Windows/Fonts/georgiab.ttf':text='Vanilla':x=16:y=14:fontsize=22:fontcolor=0xE8C478[a];"
                           "[1:v]crop=960:600:220:260,scale=450:-2:flags=lanczos,drawbox=x=8:y=8:w=170:h=34:color=black@0.7:t=fill,drawtext=fontfile='C\\:/Windows/Fonts/georgiab.ttf':text='PST Forever':x=16:y=14:fontsize=22:fontcolor=0xE8C478[b];"
                           "[a][b]hstack=inputs=2", 18, 80),
}


# Ax of Torment, same moment of two casts side by side: real time, then the flight again at 40 % speed (60 fps source:
# every recorded frame is kept, so the in-between pictures show).
_AX = "../spells/outlands.mp4"
_AX_BEFORE, _AX_AFTER = 22.58 + 1.9, 39.47 + 1.9
_FONT = "fontfile='C\\:/Windows/Fonts/georgiab.ttf'"


def _ax_half(i, label, speed, tag):
    rate = f",setpts=(PTS-STARTPTS)/{speed}" if speed != 1.0 else ",setpts=PTS-STARTPTS"
    return (f"[{i}:v]crop=800:500:600:220{rate},fps=30,scale=480:-2:flags=lanczos,"
            f"drawbox=x=6:y=6:w={len(label) * 12 + 18}:h=30:color=black@0.7:t=fill,"
            f"drawtext={_FONT}:text='{label}':x=14:y=11:fontsize=19:fontcolor=0xE8C478[{tag}]")


CLIPS["smooth_ax.gif"] = (
    [(_AX, _AX_BEFORE, 5.0), (_AX, _AX_AFTER, 5.0), (_AX, _AX_BEFORE + 0.4, 1.8), (_AX, _AX_AFTER + 0.4, 1.8)],
    ";".join([_ax_half(0, "Original", 1.0, "a"), _ax_half(1, "HD + smoothed", 1.0, "b"),
              _ax_half(2, "Original (slow)", 0.4, "c"), _ax_half(3, "HD + smoothed (slow)", 0.4, "d"),
              "[a][b]hstack=inputs=2[r]", "[c][d]hstack=inputs=2[s]", "[r][s]concat=n=2:v=1:a=0"]),
    30, 80)


def make(name, rec):
    inputs, vf, fps, quality = CLIPS[name]
    cmd = ["ffmpeg", "-hide_banner", "-loglevel", "error"]
    for f, start, dur in inputs:
        cmd += ["-ss", str(start), "-t", str(dur), "-i", os.path.join(rec, f)]
    cmd += ["-filter_complex" if len(inputs) > 1 else "-vf", f"{vf},fps={fps}" if len(inputs) == 1 else f"{vf}[c];[c]fps={fps}",
            "-an", "-f", "yuv4mpegpipe", "-"]
    out = os.path.join(OUT, name)
    if name.endswith(".webp"):
        subprocess.run(cmd[:cmd.index("-an")] + ["-an", "-y", "-c:v", "libwebp_anim", "-quality", str(quality), "-compression_level", "4",
                                                "-loop", "0", out], check=True)
        print(f"{name}: {os.path.getsize(out) / 1e6:.1f} MB")
        return
    gif = ["gifski", "--fps", str(fps), "--quality", str(quality), "--lossy-quality", "50",
           "--motion-quality", "50", "-o", out, "-"]
    ff = subprocess.Popen(cmd, stdout=subprocess.PIPE)
    subprocess.run(gif, stdin=ff.stdout, check=True)
    ff.wait()
    print(f"{name}: {os.path.getsize(out) / 1048576:.1f} MB")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rec", default=os.path.join(ROOT, "build", "rec", "short"))
    ap.add_argument("--only")
    a = ap.parse_args()
    for tool in ("ffmpeg", "gifski"):
        if not shutil.which(tool):
            sys.exit(f"{tool} not on PATH")
    names = a.only.split(",") if a.only else list(CLIPS)
    for n in names:
        missing = [f for f, _, _ in CLIPS[n][0] if not os.path.exists(os.path.join(a.rec, f))]
        if missing:
            print(f"skip {n}: {', '.join(missing)} missing")
            continue
        make(n, a.rec)
    return 0


if __name__ == "__main__":
    sys.exit(main())
