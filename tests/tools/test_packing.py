# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/packing.py: zlib files become zstd ones with the same pictures, and nothing is replaced that differs."""
import os
import struct
import sys
import zlib

import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.append(os.path.join(ROOT, "tools"))
import packing  # noqa: E402

RAW = [bytes(range(200)) * 9, b"", bytes(3000)]


def hds():
  blobs = [zlib.compress(r, 6) if r else b"" for r in RAW]
  at, table = 32 + 48 + 4 + 6, b""
  for b in blobs:
    table += struct.pack("<HHhhII", 5, 6, 1, 2, at if b else 0, len(b))
    at += len(b)
  return (struct.pack("<4sHBBHHIIIII", b"HDS1", 1, 4, 2, 3, 1, 32, 80, 84, 3, 77) + table + struct.pack("<HH", 3, 0)
          + struct.pack("<3H", 0, 1, 2) + b"".join(blobs))


def hdm():
  z = zlib.compress(RAW[0])
  return struct.pack("<4sHHII", b"HDM1", 1, 1, 5, 0) + struct.pack("<HHhhHHHHII", 0, 1, -3, -4, 9, 50, 16, 0, 40, len(z)) + z


def dep():
  z = zlib.compress(RAW[0])
  return (struct.pack("<4sHHHHIIIII", b"SPD1", 1, 0, 1, 1, 32, 52, 56, 1, 2) + struct.pack("<HHhhfII", 40, 45, 1, 2, .5, 58, len(z))
          + struct.pack("<HHH", 1, 0, 0) + z)


@pytest.mark.parametrize("make", [hds, hdm, dep])
def test_streams_move_to_zstd_and_nothing_else_changes(tmp_path, make):
  old, p = make(), tmp_path / "X.HDS"
  p.write_bytes(old)
  os.utime(p, (1e9, 1e9))
  packing.repack_file(str(p))
  new = p.read_bytes()
  assert new != old and packing.is_packed(str(p))
  assert list(packing.streams(new).values()) == list(packing.streams(old).values())
  assert packing.tables(new) == packing.tables(old)
  assert p.stat().st_mtime == 1e9  # effects.py motion compares dates
  packing.repack_file(str(p))  # a second run changes nothing
  assert p.read_bytes() == new and os.listdir(tmp_path) == ["X.HDS"]


def test_a_lighting_map_is_one_stream(tmp_path):
  p = tmp_path / "ao.bin"
  raw = b"GLA1" + bytes(5000)
  p.write_bytes(raw)
  packing.repack_file(str(p))
  assert p.stat().st_size < 200 and packing.unpack(p.read_bytes()) == raw


def test_a_damaged_file_is_left_alone(tmp_path):
  p = tmp_path / "X.HDS"
  bad = bytearray(hds())
  bad[-6] ^= 1
  p.write_bytes(bad)
  with pytest.raises(Exception): packing.repack_file(str(p))
  assert p.read_bytes() == bad
