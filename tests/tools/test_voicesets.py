# SPDX-License-Identifier: GPL-2.0-or-later
"""BG2 voice sets (data/voicesets, tools/voicesets.py): the 9 original voices, no BDTP ones, no battle cry or critical hit
line, and nothing in a slot PST:EE uses for another kind of line."""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DIR = os.path.join(ROOT, "data", "voicesets")


def rows():
  with open(os.path.join(DIR, "voicesets.tsv"), encoding="utf-8") as f:
    return [r.rstrip("\n").split("\t") for r in f][1:]


def test_files_and_table_agree():
  r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "voicesets.py"), "check"],
                     capture_output=True, text=True, cwd=ROOT)
  assert r.returncode == 0, r.stdout + r.stderr
  assert "9 voice sets, 225 lines, 0 problems" in r.stdout


def test_left_out_lines():
  assert not [f for f in os.listdir(DIR) if f.upper().startswith("BDTP")]
  slots = {int(r[1]) for r in rows()}
  assert not slots & {9, 10, 11, 12, 13, 65}  # battle cries, critical hit
  assert not slots & {21, 22, 23, 24, 25, 70, 71, 72, 73, 74, 75}  # PST's area comments and hostile dialogue
  assert not [r for r in rows() if r[3] in ("A solid hit.", "Oh, did that hurt?", "Graaaaah!")]


def test_moved_lines():
  t = {(r[0], int(r[1])): (r[2], r[3]) for r in rows()}
  assert t[("MALE1", 35)] == ("MALE1S.WAV", "What do you want?")  # rare select 1, BG2 slot 63
  assert t[("MALE1", 82)] == ("MALE1Y.WAV", "Simple.")  # action 7, BG2 slot 38
  assert t[("MALE2", 76)] == ("MALE25.WAV", "They'll never see me coming.")  # hidden, BG2 slot 70


def test_the_character_maker_knows_them():
  with open(os.path.join(ROOT, "src", "modules", "chargen", "chargen_rules.h"), encoding="utf-8") as f:
    src = f.read()
  names = re.search(r"kVoices\[\] = \{(.*?)\}", src).group(1).replace('"', "").split(", ")
  slots = [int(v) for v in re.search(r"kVoiceSlots\[\] = \{(.*?)\}", src).group(1).split(", ")]
  assert sorted((n, s) for n in names for s in slots) == sorted((r[0], int(r[1])) for r in rows())
