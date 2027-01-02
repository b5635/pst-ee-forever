# SPDX-License-Identifier: GPL-2.0-or-later
r"""Builds the preview media of the options window (data/config_media/, deployed to the game folder under pst_forever/config_media).
  python -I tools/make_config_media.py [--only NAME,..] [--list]
Three kinds, one row each in the tables below (names = Feature::media in src/core/options_catalog.cpp):
  compare  NAME_before.jpg + NAME_after.jpg (1280x720): two full-size shots of one scene, the feature off then on, cropped to the
           same box at the game's own pixel size (no upscaling). Shots: tools\record_config_media.ps1 (build/cfgshots) and the
           tests that write them into the game's pst_forever\logs (docs/CONFIG_MEDIA.md).
  clip     NAME.mp4: silent H.264, 1280x720, 30 fps, looped by the window. Cut from 1080p/1440p screen recordings in build/rec
           (tools\record.ps1, tools\record_config_media.ps1): a time span and a crop box in the recording's own pixels.
  still    NAME.jpg: one picture, same size; from a picture file or a frame of a recording.
A row whose source is missing is skipped with a note, so the window just shows no preview for it.
Everything is checked in: keep each clip under ~3 MB (it is a loop, not a trailer)."""
import argparse, importlib.util, io, subprocess, sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "data" / "config_media"
GAME = Path(r"C:\GOG Games\Planescape Torment - Enhanced Edition")
LOGS = GAME / "pst_forever" / "logs"
SHOTS = ROOT / "build" / "cfgshots"
REC = ROOT / "build" / "rec"
W, H = 1280, 720
CARD_W, CARD_H = 480, 270  # the card picture is 300 x 169 px at 100 % scaling, 450 x 253 at 150 %

# name: (off shot, on shot, crop box (l, t, r, b) in the shots' pixels, 16:9; None = the whole shot)
COMPARE = {
    "lighting": (LOGS / "night_off.bmp", LOGS / "night_lit.bmp", None),
    "shadows": (LOGS / "night_off.bmp", LOGS / "night_lit.bmp", (320, 220, 960, 580)),
    "hd_areas": (SHOTS / "areas_sd.bmp", SHOTS / "areas_hd.bmp", (1220, 310, 2500, 1030)),
    "hd_sprites": (LOGS / "hds_stand_sd.bmp", LOGS / "hds_stand_hd.bmp", (847, 370, 1807, 910)),
    # one frame of Fire and Ice's explosion straight from the files, original vs HD (tools/hires/effect_compare.py)
    "hd_effects": (SHOTS / "hfx_cmp_sd.png", SHOTS / "hfx_cmp_hd.png", None),
    "anim_lights": (LOGS / "anim_light_off.bmp", LOGS / "anim_light_on.bmp", (373, 520, 1653, 1240)),
    # a tick apart, the switch flipped by PSTF_LightSet in between (tests/ingame/cfg_ab.lua): only the switch differs
    # Ignus at night throws the party's shadows away from his fire (tests/ingame/lighting_ignus_shadows.lua, full size)
    "point_shadows": (SHOTS / "ignus_shadows_off.bmp", SHOTS / "ignus_shadows_on.bmp", (190, 215, 830, 575)),
    "bloom": (SHOTS / "ab_bloom_040_off.bmp", SHOTS / "ab_bloom_040_on.bmp", (150, 400, 790, 760)),
    "ground_fog": (SHOTS / "cfgair_fog_1_off.bmp", SHOTS / "cfgair_fog_1_fog.bmp", (1232, 384, 2512, 1104)),
    "volumetric_fog": (SHOTS / "cfgair_volumetric_1_flat.bmp", SHOTS / "cfgair_volumetric_1_vol.bmp", (640, 260, 1920, 980)),
    "haze": (SHOTS / "cfgair_haze_1_off.bmp", SHOTS / "cfgair_haze_1_haze.bmp", (1040, 0, 2320, 720)),
    "particles": (SHOTS / "dust_foundry_off.bmp", SHOTS / "dust_foundry_on.bmp", (500, 400, 1460, 940)),
    "rain": (SHOTS / "ab_rain_160_off.bmp", SHOTS / "ab_rain_160_on.bmp", (760, 330, 1960, 1005)),
    "hd_portraits": ("portraits:before", "portraits:after", None),
}

# name: (recording, start s, length s, crop box (x, y, w, h) in the recording's pixels or None = all of it)
CLIPS = {
    "tbc_fight": (REC / "short/tbc.mp4", 24.0, 8.0, None),
    "maneuvers": (REC / "short/moves.mp4", 15.0, 5.4, (200, 30, 1440, 810)),  # Run, then a Trip
    "tbc_aoo": (REC / "short/moves.mp4", 32.8, 3.4, (200, 30, 1440, 810)),
    "blood": (REC / "short/blood.mp4", 21.5, 7.0, (540, 110, 1280, 720)),
    "party8": (REC / "short/party8.mp4", 14.0, 8.0, None),
    "dialogue_roll": (REC / "short/dice.mp4", 11.8, 8.6, None),
    "die3d": (REC / "short/dice.mp4", 13.4, 3.8, (480, 200, 960, 540)),
    "lighting_spell": (REC / "light/spells.mp4", 13.6, 7.4, (100, 120, 1600, 900)),
    "smooth": (REC / "light/walk.mp4", 13.9, 6.0, (0, 40, 1920, 1080)),
    "init_dice": (REC / "init_dice/initiative.mp4", 0.0, 3.2, None),
    # from tools/record_config_media.ps1, 2560x1440
    "save_banner": (REC / "cfg/save_banner.mp4", 0.0, 3.8, (500, 380, 1600, 900)),
    "combat_text": (REC / "cfg/combat_text.mp4", 3.5, 8.4, (520, 240, 1280, 720)),
    "attack_die": (REC / "cfg/attack_die.mp4", 3.5, 6.4, (300, 560, 1280, 720)),
    "conditions": (REC / "cfg/conditions.mp4", 0.5, 9.0, (460, 380, 1280, 720)),
    # deaths_show.lua, joined from the game's own pictures. Damage: 24 HP hits of fire, magic fire, cold, lightning, acid
    "damage": (REC / "cfg/damage.mp4", 0.0, 3.9, (870, 470, 800, 450)),
    "damage_iwd": (REC / "cfg/damage_iwd.mp4", 0.0, 3.9, (870, 470, 800, 450)),
    "gibs": (REC / "cfg/gibs.mp4", 0.0, 3.4, (870, 470, 800, 450)),
    "petrify": (REC / "cfg/petrify.mp4", 0.0, 7.0, (870, 470, 800, 450)),
    "elemental_deaths": (REC / "cfg/elemental_deaths.mp4", 0.0, 9.0, (870, 470, 800, 450)),
    "statusfx": (REC / "cfg/statusfx.mp4", 0.0, 5.7, (800, 290, 960, 540)),  # 5.8 took in a frame of the desktop
    "statusfx_bg2": (REC / "cfg/statusfx_bg2.mp4", 0.4, 5.0, (260, 64, 720, 405)),  # game's own 1024x784 frames, cropped to 16:9 (head rings)
    "bleeding": (REC / "cfg/bleeding.mp4", 0.0, 7.9, (660, 500, 960, 540)),
    "formation8": (REC / "cfg/formation8.mp4", 2.0, 8.0, (360, 240, 1600, 900)),
    "hd_anims": (REC / "cfg/hd_anims_candles.mp4", 1.0, 6.0, (880, 300, 1280, 720)),
    "spell_area": (REC / "cfg/spell_area.mp4", 15.1, 10.2, (600, 222, 1792, 1008)),  # a wide spell over the thugs, then a splash on a thug and on Dak'kon
    "big_spell": (REC / "cfg/cinematic.mp4", 2.5, 9.0, (0, 240, 2133, 1200)),
}

# name: (picture file, or (recording, second), crop box (x, y, w, h) or None)
STILLS = {
    "tbc_hud": ((REC / "short/moves.mp4", 15.4), None),
    "lock_roll": (ROOT / "docs/media/lock_roll.png", "fit"),
    "narration": ((REC / "narration/journal.mp4", 184.0), (470, 30, 960, 540)),
    "menu_title": (SHOTS / "menu_title.png", None),  # python -I tools/make_menu_title.py --preview build/cfgshots/menu_title.png
}


def fit(im, mode):
    """A 16:9 frame: "fit" letterboxes over a blurred, darkened copy (a tall picture), else cover."""
    im = im.convert("RGB")
    s = max(W / im.width, H / im.height)
    cov = im.resize((round(im.width * s), round(im.height * s)), Image.LANCZOS)
    cov = cov.crop(((cov.width - W) // 2, (cov.height - H) // 2, (cov.width - W) // 2 + W, (cov.height - H) // 2 + H))
    if mode != "fit":
        return cov
    bg = cov.filter(ImageFilter.GaussianBlur(24)).point(lambda v: int(v * 0.45))
    s = min(W / im.width, H / im.height) * 0.94
    fg = im.resize((round(im.width * s), round(im.height * s)), Image.LANCZOS)
    bg.paste(fg, ((W - fg.width) // 2, (H - fg.height) // 2))
    return bg


def video_frame(src, t):
    r = subprocess.run(["ffmpeg", "-v", "error", "-ss", str(t), "-i", str(src), "-frames:v", "1", "-f", "image2pipe",
                        "-vcodec", "png", "-"], capture_output=True, check=True)
    return Image.open(io.BytesIO(r.stdout)).convert("RGB")


def crop_to(im, box):
    """box (l, t, r, b) -> W x H; the box is 16:9 and at least W wide in practice, so this only scales down."""
    if box is not None:
        im = im.crop(box)
    return im.resize((W, H), Image.LANCZOS) if im.size != (W, H) else im


def portraits(which):
    """Three sheet portraits of the companions, original (stretched the way the engine does) | HD."""
    spec = importlib.util.spec_from_file_location("portraits", ROOT / "tools/hires/portraits.py")
    p = importlib.util.module_from_spec(spec)
    sys.argv = ["portraits"]
    spec.loader.exec_module(p)
    out = Image.new("RGB", (W, H), (22, 17, 14))
    size, gap = 400, 24
    x = (W - 3 * size - 2 * gap) // 2
    for n in ("STPANN", "STPDKK", "STPMRT"):
        im = p.mos.mos(n) if which == "before" else p.hd_picture(n)
        im = im.resize((size, size), Image.BILINEAR if which == "before" else Image.LANCZOS)
        out.paste(im, (x, (H - size) // 2), im)
        x += size + gap
    return out


def compare(name):
    off, on, box = COMPARE[name]
    if str(off).startswith("portraits:"):
        pics = [portraits("before"), portraits("after")]
    else:
        if not (Path(off).exists() and Path(on).exists()):
            return print(f"  {name}: shots missing ({Path(off).name}, {Path(on).name}), skipped")
        pics = [crop_to(Image.open(p).convert("RGB"), box) for p in (off, on)]
    for tag, im in zip(("before", "after"), pics):
        im.save(OUT / f"{name}_{tag}.jpg", quality=90, optimize=True)
    print(f"  {name}: compare ok")


def join_frames(name, folder):
    """FOLDER/<ms>.bmp (the game's own pictures, tests/ingame/deaths_show.lua) as cfg/NAME.mp4, each shown until the next."""
    folder = Path(folder)
    shots = sorted(folder.glob("*.bmp"))
    if len(shots) < 2:
        raise SystemExit(f"{name}: no pictures in {folder}")
    ms = [int(p.stem) for p in shots]
    held = [b - a for a, b in zip(ms, ms[1:])] + [40]
    listing = folder / "list.txt"
    listing.write_text("".join(f"file '{p.name}'\nduration {h / 1000:.3f}\n" for p, h in zip(shots, held)))
    out = REC / "cfg" / f"{name}.mp4"
    subprocess.run(["ffmpeg", "-y", "-v", "error", "-f", "concat", "-i", str(listing), "-vf", "crop=trunc(iw/2)*2:trunc(ih/2)*2,fps=60,format=yuv420p",
                    "-c:v", "libx264", "-crf", "14", "-preset", "fast", str(out)], check=True)
    for p in shots:
        p.unlink()
    listing.unlink()
    folder.rmdir()
    print(f"  {name}: {len(shots)} pictures, {ms[-1] / 1000:.1f} s, longest gap {max(held)} ms")


def clip(name):
    src, ss, t, box = CLIPS[name]
    if not src.exists():
        return print(f"  {name}: {src.name} missing, skipped")
    crop = f"crop={box[2]}:{box[3]}:{box[0]}:{box[1]}," if box else ""
    vf = f"{crop}scale={W}:{H}:flags=lanczos,fps=30,format=yuv420p"
    out = OUT / f"{name}.mp4"
    cmd = ["ffmpeg", "-y", "-v", "error", "-ss", str(ss), "-t", str(t), "-i", str(src), "-an", "-vf", vf,
           "-c:v", "libx264", "-crf", "24", "-preset", "slow", "-tune", "film", "-movflags", "+faststart", str(out)]
    subprocess.run(cmd, check=True)
    kb = out.stat().st_size // 1024
    print(f"  {name}: clip {kb} KB" + ("  (big: shorten it)" if kb > 3072 else ""))
    card(name)


def card(name):
    src = OUT / f"{name}.mp4"
    if not src.exists():
        return
    out = OUT / f"{name}_card.mp4"
    vf = f"scale={CARD_W}:{CARD_H}:flags=lanczos,format=yuv420p"
    cmd = ["ffmpeg", "-y", "-v", "error", "-i", str(src), "-an", "-vf", vf,
           "-c:v", "libx264", "-crf", "22", "-preset", "slow", "-tune", "film", "-movflags", "+faststart", str(out)]
    subprocess.run(cmd, check=True)
    print(f"  {name}: card {out.stat().st_size // 1024} KB")


def still(name):
    src, box = STILLS[name]
    if isinstance(src, tuple):
        if not src[0].exists():
            return print(f"  {name}: {src[0].name} missing, skipped")
        im = video_frame(*src)
    else:
        if not src.exists():
            return print(f"  {name}: {src.name} missing, skipped")
        im = Image.open(src)
    if box == "fit" or box is None:
        im = fit(im, box or "cover")
    else:
        im = crop_to(im, (box[0], box[1], box[0] + box[2], box[1] + box[3]))
    im.save(OUT / f"{name}.jpg", quality=90, optimize=True)
    print(f"  {name}: still ok")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--cards", action="store_true", help="only remake NAME_card.mp4 from the NAME.mp4 there")
    ap.add_argument("--frames", metavar="NAME", help="join the pictures a recording run saved to build/rec/cfg/NAME.mp4")
    ap.add_argument("--folder", help="where they are")
    a = ap.parse_args()
    if a.frames:
        return join_frames(a.frames, a.folder)
    only = set(a.only.split(",")) if a.only else None
    OUT.mkdir(parents=True, exist_ok=True)
    if a.cards:
        for name in CLIPS:
            if only is None or name in only:
                card(name)
        return
    for table, fn in ((COMPARE, compare), (CLIPS, clip), (STILLS, still)):
        for name in table:
            if a.list:
                print(name, fn.__name__)
            elif only is None or name in only:
                fn(name)


main()
