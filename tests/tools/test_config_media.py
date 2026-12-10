# SPDX-License-Identifier: GPL-2.0-or-later
"""Preview clips of the options window (data/config_media): no clip ends on a frame from outside the game (a recording
that ran past the game closing put a desktop frame at the end of statusfx.mp4), and every clip has its card copy."""
import shutil, subprocess
from pathlib import Path

import numpy as np
import pytest

MEDIA = Path(__file__).resolve().parents[2] / "data" / "config_media"
FFMPEG = shutil.which("ffmpeg") or (r"C:\ffmpeg\bin\ffmpeg.exe" if Path(r"C:\ffmpeg\bin\ffmpeg.exe").exists() else None)
CLIPS = sorted(p for p in MEDIA.glob("*.mp4") if not p.stem.endswith("_card"))


def frames(path):
    raw = subprocess.run([FFMPEG, "-v", "error", "-i", str(path), "-vf", "scale=160:90", "-f", "rawvideo", "-pix_fmt", "rgb24",
                          "-"], capture_output=True, check=True).stdout
    return np.frombuffer(raw, np.uint8).reshape(-1, 90, 160, 3).astype(int)


@pytest.mark.skipif(FFMPEG is None, reason="no ffmpeg")
@pytest.mark.parametrize("clip", CLIPS, ids=lambda p: p.stem)
def test_last_frame_belongs(clip):
    f = frames(clip)
    jump = np.abs(f[-1] - f[-2]).mean()
    assert jump < 25, f"{clip.name}: the last frame differs from the one before by {jump:.1f} (a frame from outside the game?)"


@pytest.mark.parametrize("clip", CLIPS, ids=lambda p: p.stem)
def test_card_copy(clip):
    assert (MEDIA / f"{clip.stem}_card.mp4").exists(), f"{clip.name} has no _card.mp4: make_config_media.py --cards"
