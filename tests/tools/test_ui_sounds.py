# SPDX-License-Identifier: GPL-2.0-or-later
"""Every sound the game library plays follows the game's volume sliders.

The engine scales each of its sounds by the slider of its channel (CSoundImp volume -> OpenAL AL_GAIN). A sound the mod starts
on its own, through Windows' PlaySound or a source of its own, skips that and plays at full volume whatever the player set:
up to 0.6.1 the roll results (also in every dialogue check), saving throws, the spell mantle and the combat mode button did.
They now go through the game's mixer (src/modules/sound/ui_sounds.cpp) from override\\PF*.WAV.

1. No code of the game library plays a sound past the engine's mixer (the options window is a program of its own, with no game
   sliders, and src/platform/ and src/linux/sdl_linux.cpp only define plat::PlayWav).
2. Each row of the table in ui_sound_logic.h has its recording in sounds/ and its game resource in data/override (Ogg, as the
   Enhanced Edition's own WAVs), as long as the recording: the roll panel's timings are counted in it.
"""
import re
import struct
import wave
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / "src"
TABLE = SRC / "modules" / "sound" / "ui_sound_logic.h"

# What starts a sound outside the engine's mixer. An OpenAL call of our own that only changes a voice the engine started
# (alSourcef gain, alSourceStop) is fine; starting one is not.
BYPASS = re.compile(r"\b(?:plat::)?PlayWav\s*\(|\bPlaySound[AW]?\s*\(|\bsndPlaySound\w*\s*\(|\bwaveOut\w+\s*\(|"
                    r"\bMCI_PLAY\b|\bmciSendString\w*\s*\(|\balSourcePlayv?\b|\bMix_Play\w*\s*\(|\bSDL_QueueAudio\s*\(")
# Places that may: where plat::PlayWav is defined, and the options window (its own program, outside the game).
ALLOWED = ("src/platform/", "src/linux/sdl_linux.cpp", "src/config_tool/")


def rows():
  text = TABLE.read_text(encoding="utf-8")
  found = re.findall(r'\{UiSound::(\w+),\s*"([a-z_]+\.wav)",\s*"(PF[A-Z0-9]{1,6})"\}', text)
  assert found, "no rows in " + str(TABLE)
  return found


def code_files():
  for p in sorted(SRC.rglob("*")):
    if p.suffix in (".cpp", ".h", ".inl", ".inc") and p.is_file():
      rel = p.relative_to(ROOT).as_posix()
      if not rel.startswith(ALLOWED):
        yield rel, p


def strip_comments(text):
  text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
  return re.sub(r"//[^\n]*", "", text)


def test_no_sound_skips_the_game_mixer():
  bad = []
  for rel, p in code_files():
    for n, line in enumerate(strip_comments(p.read_text(encoding="utf-8", errors="replace")).splitlines(), 1):
      if BYPASS.search(line):
        bad.append(f"{rel}:{n}: {line.strip()}")
  assert not bad, ("these play a sound past the game's mixer, so the volume sliders never reach it; play it with "
                   "sound::PlayUiSound or engine::PlaySoundFile* instead:\n" + "\n".join(bad))


def test_the_check_sees_a_bypass():
  """The pattern itself: each way the old code played a sound is caught (else test 1 proves nothing)."""
  for line in ("const bool ok = plat::PlayWav(plat::Local(f));", "PlaySoundW(p.c_str(), nullptr, SND_ASYNC);",
               "al.SourcePlay(source);".replace("al.SourcePlay", "alSourcePlay"), "waveOutWrite(h, &hdr, sizeof hdr);"):
    assert BYPASS.search(line), line
  assert not BYPASS.search("engine::PlaySoundFileHandle(f.resref, sym::kChannelGui, &g_playing);")
  assert not BYPASS.search("sound::PlayUiSound(sound::UiSound::CheckSuccess);")


def ogg_seconds(data):
  """Length of an Ogg Vorbis stream: the last page's granule position over the rate in the identification header."""
  assert data[:4] == b"OggS", "not Ogg"
  i = data.find(b"\x01vorbis")
  assert i > 0, "no Vorbis identification header"
  rate = struct.unpack_from("<I", data, i + 12)[0]
  last = data.rfind(b"OggS")
  granule = struct.unpack_from("<q", data, last + 6)[0]
  return granule / rate, rate


def wav_seconds(path):
  data = path.read_bytes()
  if data[:4] == b"RIFF" and data[20:22] == b"\x01\x00":
    with wave.open(str(path)) as w:
      return w.getnframes() / w.getframerate()
  # IMA ADPCM and other formats: the header's byte rate and the data chunk's size
  byte_rate = struct.unpack_from("<I", data, 28)[0]
  at = 12
  while at + 8 <= len(data):
    tag, size = data[at:at + 4], struct.unpack_from("<I", data, at + 4)[0]
    if tag == b"data":
      return size / byte_rate
    at += 8 + size + (size & 1)
  raise AssertionError("no data chunk in " + path.name)


@pytest.mark.parametrize("name,wav,res", rows())
def test_override_copy(name, wav, res):
  src, out = ROOT / "sounds" / wav, ROOT / "data" / "override" / (res + ".WAV")
  assert src.is_file(), f"sounds/{wav} is missing"
  assert out.is_file(), f"data/override/{res}.WAV is missing: python -I tools/make_ui_sounds.py"
  seconds, rate = ogg_seconds(out.read_bytes())
  want = wav_seconds(src)
  assert abs(seconds - want) < 0.03, f"{res}.WAV is {seconds:.3f} s, sounds/{wav} {want:.3f} s: python -I tools/make_ui_sounds.py"
  assert rate in (22050, 44100, 48000)


def test_names_are_game_resources():
  names = [r for _, _, r in rows()]
  assert len(set(names)) == len(names)
  for r in names:
    assert len(r) <= 8 and r.isupper() and r.startswith("PF"), r
