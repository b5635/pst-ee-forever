# SPDX-License-Identifier: GPL-2.0-or-later
"""Speaker setups ([sound] surround): what the shipped OpenAL Soft does with the listener spatial_logic.h gives it.

Sounds are mixed into memory (ALC_SOFT_loopback), no sound card needed, and each speaker's level is measured. The scene is the
engine's: listener 200 above the map (CSoundMixer::SetListenPosition), sounds on the floor, reference distance 128,
x to the right and y down the screen."""
import ctypes as C
import math
import os
import struct
import sys

import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DLL = os.path.join(ROOT, "third_party", "openal-soft", "soft_oal.dll")
pytestmark = pytest.mark.skipif(sys.platform != "win32", reason="a Windows library")

ENGINE = (0, 0, -1, 0, 1, 0)  # what the game sets (win 14065CA40): it faces away from the map
STEREO, SURROUND_5_1, SURROUND_7_1 = 0x1501, 0x1504, 0x1506


def ours(depth):
  """ListenerOrientation in src/modules/sound/spatial_logic.h (its unit test has the same numbers)."""
  a = math.radians(90 * (1 - depth / 100))
  return (0, -math.cos(a), math.sin(a), 0, -math.sin(a), -math.cos(a))


@pytest.fixture(scope="module")
def al():
  lib = C.CDLL(DLL)
  for f in ("alcLoopbackOpenDeviceSOFT", "alcCreateContext"):
    getattr(lib, f).restype = C.c_void_p
  lib.alcLoopbackOpenDeviceSOFT.argtypes = [C.c_char_p]
  lib.alcCreateContext.argtypes = [C.c_void_p, C.c_void_p]
  lib.alcMakeContextCurrent.argtypes = lib.alcDestroyContext.argtypes = lib.alcCloseDevice.argtypes = [C.c_void_p]
  lib.alcRenderSamplesSOFT.argtypes = [C.c_void_p, C.c_void_p, C.c_int]
  lib.alSource3f.argtypes = [C.c_uint, C.c_int, C.c_float, C.c_float, C.c_float]
  lib.alListener3f.argtypes = [C.c_int, C.c_float, C.c_float, C.c_float]
  lib.alSourcei.argtypes = [C.c_uint, C.c_int, C.c_int]
  return lib


def levels(lib, mode, orient, pos, relative=False):
  """RMS per channel of a noise-like mono sound at `pos` (map px from the middle of the view)."""
  n = {STEREO: 2, SURROUND_5_1: 6, SURROUND_7_1: 8}[mode]
  dev = lib.alcLoopbackOpenDeviceSOFT(None)
  # channels, float samples, 44100 Hz, no HRTF
  ctx = lib.alcCreateContext(dev, (C.c_int * 9)(0x1990, mode, 0x1991, 0x1406, 0x1007, 44100, 0x1992, 0, 0))
  assert ctx
  lib.alcMakeContextCurrent(ctx)
  try:
    x, pcm = 1, []
    for _ in range(22050):
      x = (x * 1103515245 + 12345) & 0x7FFFFFFF
      pcm.append(((x >> 8) & 0x3FFF) - 0x2000)
    raw = struct.pack("<%dh" % len(pcm), *pcm)
    buf, src = C.c_uint(), C.c_uint()
    lib.alGenBuffers(1, C.byref(buf))
    lib.alBufferData(buf, 0x1101, raw, len(raw), 22050)
    lib.alGenSources(1, C.byref(src))
    lib.alDistanceModel(0xD002)
    lib.alListener3f(0x1004, 0, 0, -200)
    lib.alListenerfv(0x100F, (C.c_float * 6)(*orient))
    lib.alSourcei(src, 0x202, 1 if relative else 0)
    lib.alSource3f(src, 0x1004, *[float(v) for v in pos])
    lib.alSourcei(src, 0x1020, 128)
    lib.alSourcei(src, 0x1009, buf.value)
    lib.alSourcePlay(src)
    out = (C.c_float * (n * 22050))()
    lib.alcRenderSamplesSOFT(dev, out, 22050)
    return [math.sqrt(sum(v * v for v in out[c::n]) / 22050) for c in range(n)]
  finally:
    lib.alcMakeContextCurrent(None)
    lib.alcDestroyContext(ctx)
    lib.alcCloseDevice(dev)


def front_rear(v):  # 5.1 order: front left, front right, centre, LFE, back/side left, back/side right
  return math.hypot(v[0], v[1], v[2]), math.hypot(v[4], v[5])


def test_the_engines_listener_puts_the_area_behind_you(al):
  for pos in ((0, 0, 0), (0, -400, 0), (0, 400, 0)):
    front, rear = front_rear(levels(al, SURROUND_5_1, ENGINE, pos))
    assert rear > 2.5 * front, pos


def test_ours_plays_what_is_in_view_in_front(al):
  for pos in ((0, 0, 0), (0, -400, 0)):
    front, rear = front_rear(levels(al, SURROUND_5_1, ours(30), pos))
    assert front > 2.5 * rear, pos
  front, rear = front_rear(levels(al, SURROUND_5_1, ours(30), (0, 800, 0)))  # far below the middle: behind
  assert rear > 2 * front


def test_the_depth_moves_the_lower_half_behind(al):
  share = []
  for depth in (0, 30, 60, 100):
    front, rear = front_rear(levels(al, SURROUND_5_1, ours(depth), (0, 400, 0)))
    share.append(rear / math.hypot(front, rear))
  assert share == sorted(share) and share[0] < 0.65 and share[-1] > 0.99


@pytest.mark.parametrize("mode", [STEREO, SURROUND_5_1, SURROUND_7_1])
def test_right_stays_right(al, mode):
  for depth in (0, 30, 100):
    right, left = levels(al, mode, ours(depth), (400, 0, 0)), levels(al, mode, ours(depth), (-400, 0, 0))
    assert right[1] > 4 * right[0] and left[0] > 4 * left[1], depth


def test_menu_sounds_stay_in_front(al):
  front, rear = front_rear(levels(al, SURROUND_5_1, ours(30), (0, 0, 0), relative=True))
  assert front > 5 * rear


def test_it_has_what_the_game_and_we_call(al):
  names = ("alcMakeContextCurrent alcDestroyContext alcCloseDevice alcCreateContext alcOpenDevice alGenSources alDeleteSources alSourcef "
           "alSource3f alSourcei alGetSourcef alGetSourcei alSourcePlay alSourceStop alSourcePause alSourceQueueBuffers "
           "alSourceUnqueueBuffers alGenBuffers alDeleteBuffers alBufferData alcGetCurrentContext alIsBuffer alListenerf alListener3f "
           "alListenerfv alDistanceModel alIsSource alGetError alcGetContextsDevice alcIsExtensionPresent alcGetProcAddress "
           "alcGetIntegerv alcGetString alGetString alGetListenerfv").split()
  assert [n for n in names if not hasattr(al, n)] == []
