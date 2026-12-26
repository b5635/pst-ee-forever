# SPDX-License-Identifier: GPL-2.0-or-later
"""Level of every speaker while tests/ingame/surround.lua (pstfMeasure) played a sound at five places.

  python -I tools/speakers_measure.py WAV LOG [--old | --space]     (tools/speakers_measure.ps1 makes both)

WAV = what OpenAL Soft's file output wrote (its last sample = the moment the game closed), LOG = our log (wall clock per
line). Exit 1 when the sound at the centre of the view is not behind with the engine's listener and in front with ours.
--old = the run had surround=0, the OpenAL the game brings: the centre and rear speakers must be silent."""
import array
import datetime
import math
import os
import re
import struct
import sys


def read_wav(path):
  """(channels, rate, samples per channel interleaved as floats). The header's sizes are not trusted: a killed game
  leaves them at 0."""
  raw = open(path, "rb").read()
  assert raw[:4] == b"RIFF", "not a WAV"
  i, fmt = 12, None
  while raw[i:i + 4] != b"data":
    n = struct.unpack_from("<I", raw, i + 4)[0]
    if raw[i:i + 4] == b"fmt ":
      tag, ch, rate, _, _, bits = struct.unpack_from("<HHIIHH", raw, i + 8)
      if tag == 0xFFFE:
        tag = struct.unpack_from("<H", raw, i + 8 + 24)[0]
      fmt = tag, ch, rate, bits
    i += 8 + n + (n & 1)
  tag, ch, rate, bits = fmt
  body = raw[i + 8:]
  frame = ch * bits // 8
  body = body[:len(body) // frame * frame]
  kind = {(3, 32): "f", (1, 16): "h"}[(tag, bits)]
  a = array.array(kind, body)
  return ch, rate, a, 1.0 if kind == "f" else 1 / 32768


def space(a, ch, rate, scale, end, log):
  """--space: tests/ingame/sound_space.lua. Level, treble (the share of the level in the steps between samples) and the level
  after a short sound is over (the echo), each setting off and on."""
  got = {}
  frames = len(a) // ch
  for line in open(log, encoding="utf-8", errors="replace"):
    m = re.match(r"(\d\d):(\d\d):(\d\d)\.(\d+) .*sound_space: measure (\w+)", line)
    if not m:
      continue
    at = end.replace(hour=int(m[1]), minute=int(m[2]), second=int(m[3]), microsecond=int(m[4]) * 1000)
    start = frames - int((end - at).total_seconds() * rate)

    def level(t0, t1):
      lo, hi = start + int(t0 * rate), start + int(t1 * rate)
      assert 0 <= lo < hi <= frames, "the recording does not cover " + m[5]
      power = step = 0.0
      for c in range(ch):
        s = a[lo * ch + c:hi * ch:ch]
        power += sum(x * x for x in s)
        step += sum((x - y) ** 2 for x, y in zip(s[1:], s))
      n = hi - lo
      return 1000 * scale * math.sqrt(power / n), math.sqrt(step / power) if power else 0.0

    got[m[5]] = level(-0.15, 0.75) + (level(0.75, 1.1)[0],)
    print("%-9s level %7.2f  treble %.3f  after it %6.3f" % ((m[5],) + got[m[5]]))
  assert len(got) == 7, "%d of 7 rows in the log" % len(got)
  checks = {
      "zoomed out, the edge of the picture: silent before, heard now": got["edge_off"][0] < 0.05 and got["edge_on"][0] > 1,
      "behind a wall: quieter": got["wall_on"][0] < 0.8 * got["wall_off"][0],
      "behind a wall: duller": got["wall_on"][1] < 0.8 * got["wall_off"][1],
      "echo: more left after the sound": got["echo_on"][2] > 3 * got["echo_off"][2] + 0.1,
  }
  for what, ok in checks.items():
    print("%-4s %s" % ("ok" if ok else "FAIL", what))
  return 0 if all(checks.values()) else 1


def main():
  wav, log = sys.argv[1], sys.argv[2]
  ch, rate, a, scale = read_wav(wav)
  assert ch == 6, "%d channels, not 5.1" % ch
  frames = len(a) // ch
  end = datetime.datetime.fromtimestamp(os.path.getmtime(wav))
  if "--space" in sys.argv:
    sys.exit(space(a, ch, rate, scale, end, log))
  names = ["FL", "FR", "FC", "LFE", "RL", "RR"]
  got = {}
  print("%-8s %-7s " % ("listener", "place") + " ".join("%6s" % n for n in names) + "   (level x 1000)")
  for line in open(log, encoding="utf-8", errors="replace"):
    m = re.match(r"(\d\d):(\d\d):(\d\d)\.(\d+) .*surround: measure (\w+) (\w+)", line)
    if not m:
      continue
    at = end.replace(hour=int(m[1]), minute=int(m[2]), second=int(m[3]), microsecond=int(m[4]) * 1000)
    first = frames - int(((end - at).total_seconds() - 0.4) * rate)  # from 0.4 s after the start, for 1.1 s
    last = first + int(1.1 * rate)
    assert 0 <= first < last <= frames, "the recording does not cover %s %s" % (m[5], m[6])
    seg = a[first * ch:last * ch]
    lv = [1000 * scale * math.sqrt(sum(x * x for x in seg[c::ch]) / (last - first)) for c in range(ch)]
    got[m[5], m[6]] = lv
    print("%-8s %-7s " % (m[5], m[6]) + " ".join("%6.1f" % v for v in lv))
  assert len(got) == 10, "%d of 10 places in the log" % len(got)

  def share_behind(k):
    v = got[k]
    front, rear = sum(x * x for x in v[:3]), sum(x * x for x in v[4:])
    return rear / (front + rear)

  def right(k):
    v = got[k]
    left_, right_ = v[0] ** 2 + v[4] ** 2, v[1] ** 2 + v[5] ** 2
    return right_ / (left_ + right_)

  for k in ("engine", "ours"):
    print("%s: %d %% of a sound in the middle of the view comes from behind" % (k, round(100 * share_behind((k, "centre")))))
  if "--old" in sys.argv:
    ok = all(max(v[2:]) < 0.02 * max(v[:2]) for v in got.values())
  else:
    ok = share_behind(("engine", "centre")) > 0.8 and share_behind(("ours", "centre")) < 0.2
    ok = ok and all(right((k, "left")) < 0.4 and right((k, "right")) > 0.6 for k in ("engine", "ours"))
  print("speakers_measure: " + ("ok" if ok else "FAIL"))
  return 0 if ok else 1


sys.exit(main())
