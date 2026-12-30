# SPDX-License-Identifier: GPL-2.0-or-later
"""What tools/nexus_upload.py uploads. Builds come from the newest GitHub release, art from the zip that NEXUS_PATH_<name> in .env names."""
from nexus_upload import Release, Zip

ART = ["lighting", "hd-areas", "hd-creatures", "hd-effects", "hd-portraits"]
HALF = ["hd-areas", "hd-creatures", "hd-effects"]
ROWS = [
    Release("WINDOWS", "PST Forever (Windows)", "b5635/pst-ee-forever", r"pst_forever-v[\d.]+\.zip"),
    Release("LINUX", "PST Forever (Linux)", "b5635/pst-ee-forever", r"pst_forever-linux-v[\d.]+\.7z"),
    Zip("AIO_X4", "All-in-one x4", ART),
    Zip("AIO_X2", "All-in-one x2", ART, HALF),
    Zip("LIGHTING", "Dynamic lighting", ["lighting"]),
    Zip("AREAS_X4", "HD areas x4", ["hd-areas"]),
    Zip("AREAS_X2", "HD areas x2", ["hd-areas"], HALF),
    Zip("CREATURES_X4", "HD creatures x4", ["hd-creatures"]),
    Zip("CREATURES_X2", "HD creatures x2", ["hd-creatures"], HALF),
    Zip("EFFECTS_X4", "HD effects x4", ["hd-effects"]),
    Zip("EFFECTS_X2", "HD effects x2", ["hd-effects"], HALF),
    Zip("PORTRAITS", "HD portraits", ["hd-portraits"]),
    Zip("ENC_LIGHTING", "Encounters lighting", ["pst-encounters-lighting"]),
    Zip("ENC_AREAS_X4", "Encounters HD areas x4", ["pst-encounters-hd-areas"]),
    Zip("ENC_AREAS_X2", "Encounters HD areas x2", ["pst-encounters-hd-areas"], ["pst-encounters-hd-areas"]),
    Zip("ENC_CREATURES_X4", "Encounters HD creatures x4", ["pst-encounters-hd-creatures"]),
    Zip("ENC_CREATURES_X2", "Encounters HD creatures x2", ["pst-encounters-hd-creatures"], ["pst-encounters-hd-creatures"]),
    Release("ENC_WINDOWS", "Encounters (Windows)", "b5635/pst-encounters", r"win-pst_encounters-v[\d.]+\.zip"),
    Release("ENC_LINUX", "Encounters (Linux)", "b5635/pst-encounters", r"lin-pst_encounters-v[\d.]+\.zip"),
    Release("ENC_MAC", "Encounters (Mac)", "b5635/pst-encounters", r"mac-pst_encounters-v[\d.]+\.zip"),
]
