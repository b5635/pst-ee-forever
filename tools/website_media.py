# SPDX-License-Identifier: GPL-2.0-or-later
# Builds the website media under docs/assets/ from the game captures and the existing recordings:
#   - aligned vanilla/enhanced screenshot pairs per area (tools\website_captures.ps1 output)
#   - before/after pairs and UI stills reused from data\config_media (the options window sliders)
#   - short looping clips cut from the recordings in build\rec (ffmpeg), 720p/1080p, no audio
#   - favicon + Open Graph image
# Rerun after new captures:  python -I tools/website_media.py
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RECS = os.path.join(ROOT, "build", "rec")
CAP = os.path.join(RECS, "website")
CFG = os.path.join(ROOT, "data", "config_media")
MEDIA = os.path.join(ROOT, "docs", "media")
OUT = os.path.join(ROOT, "docs", "assets")
IMG = os.path.join(OUT, "img")
VID = os.path.join(OUT, "video")
FFMPEG = r"C:\ffmpeg\bin\ffmpeg.exe"

AREAS = ["mortuary", "corpse", "festhall", "ragpickers", "curst", "outlands", "hivenight", "hive"]

# (source under build/rec, start s, duration s, output name under docs/assets/video, width)
CUTS = [
    # hero: night melee segment late enough that the Discord/NVIDIA overlay toast
    # (visible for ~15 s after launch) is gone
    ("montage\\melee.mp4", 16, 16, "hero_night.mp4", 1920),
    ("light\\day.mp4", 10, 16, "exploration_hive.mp4", 1280),
    ("tbc.mp4", 14, 16, "combat_turnbased.mp4", 1280),
    ("spells\\curst.mp4", 6, 16, "combat_curst.mp4", 1280),
    ("montage\\melee.mp4", 40, 16, "combat_melee_night.mp4", 1280),
    ("montage\\spells.mp4", 40, 16, "lighting_spells_night.mp4", 1280),
]

# small clips already cut for the options window (1280x720), copied as-is
CFG_CLIPS = [
    "tbc_fight", "tbc_aoo", "maneuvers", "attack_die", "combat_text", "conditions",
    "damage", "bleeding", "blood", "die3d", "dialogue_roll", "init_dice", "party8",
    "formation8", "smooth", "hd_anims", "lighting_spell", "statusfx", "big_spell",
]

# aligned before/after pairs (and a few UI stills) reused from the options window media
CFG_PAIRS = [
    ("lighting_before", "lighting"), ("lighting_after", "lighting"),
    ("bloom_before", "bloom"), ("bloom_after", "bloom"),
    ("shadows_before", "shadows"), ("shadows_after", "shadows"),
    ("point_shadows_before", "point_shadows"), ("point_shadows_after", "point_shadows"),
    ("anim_lights_before", "anim_lights"), ("anim_lights_after", "anim_lights"),
    ("hd_areas_before", "hd_areas"), ("hd_areas_after", "hd_areas"),
    ("hd_sprites_before", "hd_sprites"), ("hd_sprites_after", "hd_sprites"),
    ("hd_effects_before", "hd_effects"), ("hd_effects_after", "hd_effects"),
    ("hd_portraits_before", "hd_portraits"), ("hd_portraits_after", "hd_portraits"),
]
CFG_STILLS = ["tbc_hud", "menu_title", "narration", "lock_roll"]
MEDIA_STILLS = ["options_window.png", "tbc_path.png", "tbc_aoo.png", "maneuver_run.png",
                "lock_roll.png", "lighting_night.png", "hires_hive.png"]


def sh(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        print("FAIL:", " ".join(cmd)[:200])
        print(r.stderr[-800:])
        return False
    return True


def bmp_to_jpg(bmp, jpg, quality=85):
    from PIL import Image
    with Image.open(bmp) as im:
        im.convert("RGB").save(jpg, "JPEG", quality=quality, optimize=True)


def latest_shot(d):
    if not os.path.isdir(d):
        return None
    shots = sorted(f for f in os.listdir(d) if f.startswith("shot_") and f.endswith(".bmp"))
    return os.path.join(d, shots[-1]) if shots else None


def main():
    for d in (IMG, VID, os.path.join(IMG, "areas"), os.path.join(IMG, "compare"),
              os.path.join(IMG, "ui"), os.path.join(IMG, "hero")):
        os.makedirs(d, exist_ok=True)

    # 1. aligned area pairs from the game captures
    missing = []
    for a in AREAS:
        for mode in ("van", "enh"):
            src = latest_shot(os.path.join(CAP, f"{mode}_{a}"))
            if not src:
                missing.append(f"{mode}_{a}")
                continue
            bmp_to_jpg(src, os.path.join(IMG, "areas", f"{a}_{mode}.jpg"))
    if missing:
        print("MISSING captures:", ", ".join(missing))

    # 2. options-window pairs and stills
    for name, _grp in CFG_PAIRS:
        src = os.path.join(CFG, name + ".jpg")
        if os.path.exists(src):
            shutil.copyfile(src, os.path.join(IMG, "compare", name + ".jpg"))
    for name in CFG_STILLS:
        src = os.path.join(CFG, name + ".jpg")
        if os.path.exists(src):
            shutil.copyfile(src, os.path.join(IMG, "ui", name + ".jpg"))
    for name in MEDIA_STILLS:
        src = os.path.join(MEDIA, name)
        if os.path.exists(src):
            shutil.copyfile(src, os.path.join(IMG, "ui", name))

    # 3. clips cut from the recordings
    for src_rel, start, dur, out, width in CUTS:
        src = os.path.join(RECS, src_rel)
        dst = os.path.join(VID, out)
        poster = os.path.join(IMG, "hero", out.replace(".mp4", "_poster.jpg"))
        if not os.path.exists(src):
            print("MISSING source:", src_rel)
            continue
        sh([FFMPEG, "-y", "-v", "error", "-ss", str(start), "-t", str(dur), "-i", src,
            "-vf", f"scale={width}:-2,fps=30", "-c:v", "libx264", "-crf", "31",
            "-preset", "medium", "-pix_fmt", "yuv420p", "-an", "-movflags", "+faststart", dst])
        sh([FFMPEG, "-y", "-v", "error", "-ss", str(dur / 2), "-i", dst,
            "-frames:v", "1", "-q:v", "4", poster])
        print(f"cut {out}: {os.path.getsize(dst) / 1e6:.1f} MB")

    # 3a. the README's smooth_ax gif as a small mp4 (renders everywhere, has controls)
    gif = os.path.join(MEDIA, "smooth_ax.gif")
    if os.path.exists(gif):
        sh([FFMPEG, "-y", "-v", "error", "-i", gif, "-vf", "scale=960:-2,fps=20",
            "-c:v", "libx264", "-crf", "31", "-preset", "medium", "-pix_fmt", "yuv420p",
            "-an", "-movflags", "+faststart", os.path.join(VID, "smooth_ax.mp4")])
        sh([FFMPEG, "-y", "-v", "error", "-ss", "2", "-i", os.path.join(VID, "smooth_ax.mp4"),
            "-frames:v", "1", "-q:v", "5", os.path.join(IMG, "hero", "smooth_ax_poster.jpg")])
        print("cut smooth_ax.mp4")

    # 3b. animated vanilla<->HD wipe recordings, copied as-is
    for name in ("emoric_wipe", "fortress_wipe"):
        src = os.path.join(RECS, "hires", name + ".mp4")
        if os.path.exists(src):
            shutil.copyfile(src, os.path.join(VID, name + ".mp4"))

    # 4. small options-window clips + their posters
    for name in CFG_CLIPS:
        src = os.path.join(CFG, name + ".mp4")
        if os.path.exists(src):
            shutil.copyfile(src, os.path.join(VID, name + ".mp4"))
            sh([FFMPEG, "-y", "-v", "error", "-ss", "1", "-i", src,
                "-frames:v", "1", "-vf", "scale=1280:-2", "-q:v", "5",
                os.path.join(IMG, "hero", name + "_poster.jpg")])
    for name in ("emoric_wipe", "fortress_wipe"):
        src = os.path.join(RECS, "hires", name + ".mp4")
        if os.path.exists(src):
            sh([FFMPEG, "-y", "-v", "error", "-ss", "1", "-i", src,
                "-frames:v", "1", "-q:v", "5",
                os.path.join(IMG, "hero", name + "_poster.jpg")])

    # 5. favicon + OG image
    ico = os.path.join(ROOT, "src", "config_tool", "app.ico")
    if os.path.exists(ico):
        from PIL import Image
        with Image.open(ico) as im:
            im.save(os.path.join(IMG, "favicon.ico"))
            sizes = {64: "favicon-64.png", 180: "apple-touch-icon.png"}
            for px, name in sizes.items():
                im.resize((px, px), Image.LANCZOS).save(os.path.join(IMG, name))
    poster = os.path.join(IMG, "hero", "hero_night_poster.jpg")
    if os.path.exists(poster):
        from PIL import Image
        with Image.open(poster) as im:
            w, h = im.size
            tw, th = 1200, 630
            # center-crop to 1200x630 then keep
            scale = max(tw / w, th / h)
            nw, nh = int(w * scale + 0.5), int(h * scale + 0.5)
            im = im.resize((nw, nh), Image.LANCZOS)
            left, top = (nw - tw) // 2, (nh - th) // 2
            im.crop((left, top, left + tw, top + th)).save(
                os.path.join(IMG, "hero", "og.jpg"), "JPEG", quality=85, optimize=True)

    print("website media done")
    return 0


if __name__ == "__main__":
    sys.exit(main())