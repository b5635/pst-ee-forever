# SPDX-License-Identifier: GPL-2.0-or-later
"""Container open/close sounds: every container type is a row of CONTAINR.2DA and all 12 BG2 sounds are
in data/override (tools/container_sounds.py check); the 2DA ends with CRLF and every removal list
(README, docs/RELEASE_INSTALL.md, the zip's own README.txt in tools/package.ps1) names CONTAINR.2DA.
[sound] container_sounds: the 2DA lives in data/containers (pst_forever\\assets\\containers, an override folder the DLL
adds only while the switch is on), never in data/override where the engine would always find it; on by default."""
import os
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OVERRIDE = os.path.join(ROOT, "data", "override")
TABLE = os.path.join(ROOT, "data", "containers", "CONTAINR.2DA")

# The CONTAINR.2DA rows in the engine's container-type order (0..12): (key, SOUND, BAM, CLOSE).
# BAM is * on every row: PST:EE has none of BG2's container-icon BAMs (CONTSACK, CONTCHST, ...), and *
# takes the engine's own fallback instead of a missing resource. SOUND/CLOSE come from tools/container_sounds.py.
EXPECTED_ROWS = [
    ("*", "*", "*", "*"),
    ("BAG", "PFCS01", "*", "PFCS02"),
    ("CHEST", "PFCS03", "*", "PFCS04"),
    ("DRAWER", "PFCS03", "*", "PFCS04"),
    ("PILE", "PFCS05", "*", "*"),
    ("TABLE", "PFCS06", "*", "*"),
    ("SHELF", "PFCS07", "*", "*"),
    ("ALTAR", "PFCS07", "*", "*"),
    ("NONVISIBLE", "PFCS05", "*", "*"),
    ("SPELLBOOK", "PFCS08", "*", "PFCS09"),
    ("BODY", "PFCS10", "*", "*"),
    ("BARREL", "PFCS11", "*", "PFCS12"),
    ("CRATE", "PFCS03", "*", "PFCS04"),
]


def test_every_type_mapped_and_every_sound_shipped():
  r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "container_sounds.py"), "check"],
                     capture_output=True, text=True, cwd=ROOT)
  assert r.returncode == 0, r.stdout + r.stderr
  assert ", 0 problems" in r.stdout


def test_sounds_are_ogg_the_engine_reads():
  # Ogg Vorbis, mono 22050 Hz in the WAV resource - the format PST:EE already plays for PFCH*/PFSND*.
  for i in range(1, 13):
    with open(os.path.join(OVERRIDE, f"PFCS{i:02d}.WAV"), "rb") as f:
      d = f.read()
    assert d[:4] == b"OggS", f"PFCS{i:02d}.WAV is not an Ogg container"
    v = d.find(b"vorb")
    assert v >= 0, f"PFCS{i:02d}.WAV has no Vorbis identification header"
    assert d[v + 10] == 1, f"PFCS{i:02d}.WAV is not mono"
    assert struct.unpack_from("<I", d, v + 11)[0] == 22050, f"PFCS{i:02d}.WAV is not 22050 Hz"


def test_the_2da_maps_every_container_type():
  lines = open(TABLE, encoding="latin1").read().replace("\r\n", "\n").split("\n")
  rows, on = [], False
  for ln in lines:
    t = ln.split()
    if not on:
      if t and "SOUND" in t and "CLOSE" in t:
        on = True
      continue
    if t:
      rows.append(tuple((t + ["", "", "", ""])[:4]))
  assert rows == EXPECTED_ROWS, f"CONTAINR.2DA rows are {rows}, expected {EXPECTED_ROWS}"


def test_2da_ends_with_a_newline():
  # The generator joins rows with CRLF and must append the last one too: every 2DA shipped here
  # ends with a newline (data/hitmat.2da does), a file without it reads wrong from other tools.
  with open(TABLE, "rb") as f:
    data = f.read()
  assert data.endswith(b"\r\n"), "CONTAINR.2DA has no final newline; run: python -I tools/container_sounds.py gen"


def test_every_removal_list_names_the_2da():
  # The removal instructions only say override\PF*.*, which does not match CONTAINR.2DA: a player
  # who removes the mod keeps a table pointing at sounds that are gone. README, the release
  # install page and the zip's own README.txt (written by tools/package.ps1) must all name it.
  for rel, marker in (("README.md", "**To uninstall:**"),
                      ("docs/RELEASE_INSTALL.md", "**Uninstall:**"),
                      ("tools/package.ps1", "Remove: delete")):
    text = open(os.path.join(ROOT, rel), encoding="utf-8").read()
    i = text.index(marker)
    end = text.index("from the game folder.", i)
    sentence = text[i:end + len("from the game folder.")]
    assert "CONTAINR.2DA" in sentence, f"{rel}: the removal list does not name CONTAINR.2DA: {sentence!r}"


def test_the_2da_is_not_in_override():
  # In override\ the engine reads it whatever [sound] container_sounds says (0.2.8 to 0.3.0): it must stay out.
  assert not os.path.exists(os.path.join(OVERRIDE, "CONTAINR.2DA")), \
      "data/override/CONTAINR.2DA would make the container sounds always on: it belongs in data/containers"


def test_switch_on_by_default():
  ini = open(os.path.join(ROOT, "data", "pst_forever.ini"), encoding="utf-8").read().replace("\r\n", "\n")
  section = ini[ini.index("[sound]\n"):]
  section = section[:section.index("\n[", 1)]
  assert "\ncontainer_sounds=1\n" in section, "[sound] container_sounds=1 (on by default) is missing"
  cat = open(os.path.join(ROOT, "src", "core", "options_catalog.cpp"), encoding="utf-8").read()
  assert '{"sound.container_sounds", "audio", "Container sounds",' in cat, "no options card for container_sounds"


def test_deploy_and_package_ship_the_folder_the_dll_adds():
  # The DLL hands install:/pst_forever/assets/containers to the engine; both scripts must put the 2DA there.
  dll = open(os.path.join(ROOT, "src", "modules", "sound", "container_sounds.cpp"), encoding="utf-8").read()
  assert '"install:/pst_forever/assets/containers"' in dll
  assert "pst_forever\\\\assets\\\\containers\\\\CONTAINR.2DA" in dll
  deploy = open(os.path.join(ROOT, "tools", "deploy.ps1"), encoding="utf-8").read()
  assert "Join-Path $data 'assets\\containers'" in deploy
  assert "Join-Path $root 'data\\containers\\*'" in deploy
  package = open(os.path.join(ROOT, "tools", "package.ps1"), encoding="utf-8").read()
  assert "Put 'data\\containers\\*' 'pst_forever\\assets\\containers'" in package
