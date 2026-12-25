# SPDX-License-Identifier: GPL-2.0-or-later
# Builds the website media under docs/assets/ from the game captures and the existing recordings:
#   - aligned vanilla/enhanced screenshot pairs per area (tools\website_captures.ps1 output)
#   - before/after pairs and UI stills reused from data\config_media (the options window sliders)
#   - short looping clips cut from the recordings in build\rec (ffmpeg), 720p/1080p, no audio
#   - favicon + Open Graph image
# Only what the pages show is built (tools/website_check.py fails on a file no page uses).
# Rerun after new captures:  python -I tools/website_media.py [--only cuts,stills,icons,..]
# hero_bg.mp4 is a hand-made crop of montage\melee.mp4 and is not built here.
import argparse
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

AREAS = ["mortuary", "corpse", "festhall", "curst", "hivenight"]

# (source under build/rec, start s, duration s, output name under docs/assets/video, width[, poster s])
CUTS = [
    # Discord/NVIDIA overlay popups (one of them lists a friend's name) sit over the first
    # seconds of a recording and can come back later: look at every frame of a new cut
    ("light\\day.mp4", 10, 16, "exploration_hive.mp4", 1280),
    ("tbc.mp4", 14, 16, "combat_turnbased.mp4", 1280),
    ("spells\\curst.mp4", 16, 16, "combat_curst.mp4", 1280),
    ("montage\\melee.mp4", 40, 16, "combat_melee.mp4", 1280),
    ("montage\\spells.mp4", 18, 16, "fiery_rain.mp4", 1280),
    ("montage\\spells.mp4", 94, 12, "spiritual_hammer.mp4", 1280),
    # vanilla, then each map the lighting reads, then the lit scene (light_layers.lua)
    ("light\\layers.mp4", 14.2, 31, "lighting_layers.mp4", 1280, 8.4),
    ("montage\\party8.mp4", 76, 14, "party8_fight.mp4", 1280),
    ("light\\atmosphere.mp4", 0, 22, "atmosphere.mp4", 1280, 7.5),  # tools/showcase/make_air.py
]
CRF = {"atmosphere.mp4": 25}  # thin rain is gone at the usual 31

# small clips already cut for the options window (1280x720), copied as-is
CFG_CLIPS = [
    "tbc_fight", "tbc_aoo", "save_banner", "maneuvers", "attack_die", "combat_text", "conditions",
    "damage", "bleeding", "blood", "die3d", "dialogue_roll", "init_dice", "party8",
    "formation8", "smooth", "hd_anims", "lighting_spell", "statusfx", "big_spell",
]

# aligned before/after pairs (and a few UI stills) reused from the options window media
CFG_PAIRS = [
    ("hd_areas_before", "hd_areas"), ("hd_areas_after", "hd_areas"),
    ("lighting_before", "lighting"), ("lighting_after", "lighting"),
    ("bloom_before", "bloom"), ("bloom_after", "bloom"),
    ("shadows_before", "shadows"), ("shadows_after", "shadows"),
    ("point_shadows_before", "point_shadows"), ("point_shadows_after", "point_shadows"),
    ("anim_lights_before", "anim_lights"), ("anim_lights_after", "anim_lights"),
    ("hd_sprites_before", "hd_sprites"), ("hd_sprites_after", "hd_sprites"),
    ("hd_effects_before", "hd_effects"), ("hd_effects_after", "hd_effects"),
    ("hd_portraits_before", "hd_portraits"), ("hd_portraits_after", "hd_portraits"),
]
CFG_STILLS = ["menu_title", "tbc_hud", "lock_roll", "narration"]
MEDIA_STILLS = ["options_window", "tbc_path", "tbc_aoo", "lighting_night", "hires_hive",
                "maneuver_run"]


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
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", default="areas,stills,cuts,gifs,wipes,clips,icons")
    only = ap.parse_args().only.split(",")
    for d in (IMG, VID, os.path.join(IMG, "areas"), os.path.join(IMG, "compare"),
              os.path.join(IMG, "ui"), os.path.join(IMG, "hero")):
        os.makedirs(d, exist_ok=True)

    # 1. aligned area pairs from the game captures
    if "areas" in only:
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
    if "stills" in only:
        for name, _grp in CFG_PAIRS:
            src = os.path.join(CFG, name + ".jpg")
            if os.path.exists(src):
                shutil.copyfile(src, os.path.join(IMG, "compare", name + ".jpg"))
        for name in CFG_STILLS:
            src = os.path.join(CFG, name + ".jpg")
            if os.path.exists(src):
                shutil.copyfile(src, os.path.join(IMG, "ui", name + ".jpg"))
        for name in MEDIA_STILLS:
            src = os.path.join(MEDIA, name + ".png")
            if os.path.exists(src):
                bmp_to_jpg(src, os.path.join(IMG, "ui", name + ".jpg"), 90)

    # 3. clips cut from the recordings
    if "cuts" in only:
        for src_rel, start, dur, out, width, *at in CUTS:
            src = os.path.join(RECS, src_rel)
            dst = os.path.join(VID, out)
            poster = os.path.join(IMG, "hero", out.replace(".mp4", "_poster.jpg"))
            if not os.path.exists(src):
                print("MISSING source:", src_rel)
                continue
            sh([FFMPEG, "-y", "-v", "error", "-ss", str(start), "-t", str(dur), "-i", src,
                "-vf", f"scale={width}:-2,fps=30", "-c:v", "libx264", "-crf", str(CRF.get(out, 31)),
                "-preset", "medium", "-pix_fmt", "yuv420p", "-an", "-movflags", "+faststart", dst])
            sh([FFMPEG, "-y", "-v", "error", "-ss", str(at[0] if at else dur / 2), "-i", dst,
                "-frames:v", "1", "-q:v", "4", poster])
            print(f"cut {out}: {os.path.getsize(dst) / 1e6:.1f} MB")

    # 3a. two of the README's side-by-side gifs as small mp4s (the hammer one holds its last
    # frame for seconds: cut there)
    if "gifs" in only:
        for name, dur, at in (("smooth_ax", 60, 2), ("hammer_compare", 4.5, 1.5)):
            gif = os.path.join(MEDIA, {"hammer_compare": "lighting_spell"}.get(name, name) + ".gif")
            dst = os.path.join(VID, name + ".mp4")
            sh([FFMPEG, "-y", "-v", "error", "-t", str(dur), "-i", gif, "-vf", "scale=960:-2,fps=20",
                "-c:v", "libx264", "-crf", "28", "-preset", "medium", "-pix_fmt", "yuv420p",
                "-an", "-movflags", "+faststart", dst])
            sh([FFMPEG, "-y", "-v", "error", "-ss", str(at), "-i", dst,
                "-frames:v", "1", "-q:v", "4", os.path.join(IMG, "hero", name + "_poster.jpg")])

    # 3b. animated vanilla<->HD wipe recordings, copied as-is
    if "wipes" in only:
        for name in ("emoric_wipe", "fortress_wipe"):
            src = os.path.join(RECS, "hires", name + ".mp4")
            if os.path.exists(src):
                # remuxed, not copied: the index goes first so the clip starts while it loads
                sh([FFMPEG, "-y", "-v", "error", "-i", src, "-c", "copy", "-an",
                    "-movflags", "+faststart", os.path.join(VID, name + ".mp4")])

    # 4. small options-window clips + their posters
    if "clips" in only:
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
    if "icons" in only:
        ico = os.path.join(ROOT, "src", "config_tool", "app.ico")
        if os.path.exists(ico):
            from PIL import Image
            with Image.open(ico) as im:
                im.save(os.path.join(IMG, "favicon.ico"), sizes=[(16, 16), (32, 32), (48, 48)])
                sizes = {64: "favicon-64.png", 180: "apple-touch-icon.png"}
                for px, name in sizes.items():
                    im.resize((px, px), Image.LANCZOS).save(os.path.join(IMG, name))
        # link preview: Fiery Rain at night, a frame with no overlay popup on it
        poster = os.path.join(CAP, "og_src.png")
        if sh([FFMPEG, "-y", "-v", "error", "-ss", "30", "-i", os.path.join(RECS, "montage\\spells.mp4"),
               "-frames:v", "1", poster]):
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
