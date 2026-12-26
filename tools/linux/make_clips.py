# SPDX-License-Identifier: GPL-2.0-or-later
"""The options windows' preview clips for the Linux package: data/config_media/NAME.mp4 -> OUT/NAME.mjpg (needs ffmpeg).

  python -I tools/linux/make_clips.py [--out build/linux_media] [--only NAME,..]

There is no video decoder to count on with a Linux game, so the clips are Motion JPEG, read by our own decoder
(src/linux/media_linux.cpp): "PFMJ", frames in 1000 seconds, number of frames, the size of each, then the JPEG files.
To keep the download small they have 15 frames a second, and the details view's are 720 pixels wide. Skips what is there and newer."""
import argparse, concurrent.futures, struct, subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
FPS = 15


def pack(rate, frames):
    return b"PFMJ" + struct.pack("<II", rate, len(frames)) + struct.pack(f"<{len(frames)}I", *map(len, frames)) + b"".join(frames)


def split(stream):  # JPEG files one after another; FF D9 never appears inside one
    return [b"\xff\xd8" + p + b"\xff\xd9" for p in stream[2:-2].split(b"\xff\xd9\xff\xd8")] if stream else []


def make(src, out):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(src), "-an", "-vf", f"fps={FPS},scale='min(720,iw)':-2:flags=lanczos,format=yuvj420p",
                          "-c:v", "mjpeg", "-q:v", "8", "-f", "image2pipe", "-"], capture_output=True, check=True).stdout
    frames = split(raw)
    if not frames:
        raise SystemExit(f"{src.name}: no frames")
    out.write_bytes(pack(FPS * 1000, frames))
    return f"{out.name}: {len(frames)} frames, {out.stat().st_size // 1024} KB"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", type=Path, default=ROOT / "build" / "linux_media")
    ap.add_argument("--only", default="")
    a = ap.parse_args()
    only = set(filter(None, a.only.split(",")))
    a.out.mkdir(parents=True, exist_ok=True)
    todo = []
    for src in sorted((ROOT / "data" / "config_media").glob("*.mp4")):
        out = a.out / (src.stem + ".mjpg")
        if (not only or src.stem in only) and not (out.exists() and out.stat().st_mtime >= src.stat().st_mtime):
            todo.append((src, out))
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        for line in pool.map(lambda t: make(*t), todo):
            print(line)
    print(f"make_clips: {len(todo)} made, {sum(f.stat().st_size for f in a.out.glob('*.mjpg')) >> 20} MB in {a.out}")


if __name__ == "__main__":
    main()
