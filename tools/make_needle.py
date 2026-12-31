# SPDX-License-Identifier: GPL-2.0-or-later
"""Makes data/needle ([sound] needle_sound): the game's NEEDLE.ITM with one effect more, opcode 174 (play sound), the way
BANDAGE.ITM and the charms play theirs, and its sound PFNEEDLE.WAV (sounds/needle_thread.ogg as it is: the engine reads Ogg).
The folder goes to pst_forever/assets/needle, which the DLL hands to the engine as an override folder only while the switch is on.

  python -I tools/make_needle.py
"""
import re  # noqa: F401  (loaded before tools/ is on the path: tools/re.py would shadow it)
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "data" / "needle"
SOUND = "PFNEEDLE"


def with_sound(item):
  """The item with 'play SOUND' behind the effects of its only ability, on the creature it is used on.

  Timing 3, one second, as the game's own charms: heard at once in the world (within 0.1 s), and after a use on the inventory
  screen when it closes. With timing 1 the engine drops the sound there: a sound with a place needs the world on screen."""
  d = bytearray(item)
  abilities, abilities_n, effects = struct.unpack_from("<IHI", d, 0x64)
  n, first = struct.unpack_from("<HH", d, abilities + 0x1e)
  assert abilities_n == 1 and effects + (first + n) * 0x30 == len(d), "not the game's own NEEDLE.ITM"
  struct.pack_into("<H", d, abilities + 0x1e, n + 1)
  # opcode, target (2 = who it is used on, as the healing), power, two parameters, timing 3, resistance, duration, chance 100..0
  d += struct.pack("<HBBiiBBIBB8s20x", 174, 2, 0, 0, 0, 3, 0, 1, 100, 0, SOUND.encode())
  return bytes(d)


def main():
  sys.path.insert(0, str(ROOT / "tools"))
  import ieres
  item = ieres.from_bif(*ieres.load_key()[("NEEDLE", "ITM")])  # the game's own, not a mod's in override
  OUT.mkdir(parents=True, exist_ok=True)
  (OUT / "NEEDLE.ITM").write_bytes(with_sound(item))
  (OUT / (SOUND + ".WAV")).write_bytes((ROOT / "sounds" / "needle_thread.ogg").read_bytes())
  print(f"{OUT}: NEEDLE.ITM ({len(item)} -> {len(item) + 0x30} bytes), {SOUND}.WAV")


if __name__ == "__main__":
  main()
