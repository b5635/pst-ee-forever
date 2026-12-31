# SPDX-License-Identifier: GPL-2.0-or-later
"""Turn undead's one sound (ACT_06) is the BG2:EE recording, also installed as the engine's
override resource. CGameEffectTurnUndead::ApplyEffect, CGameSprite::CheckModal and the Turn
Undead button all ask for ACT_06; the game's own data has no such file (the only ACT*.WAV there
is ACT_03D.WAV). The engine reads Ogg Vorbis behind a .WAV name.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "sounds" / "turn_undead.ogg"
INSTALLED = ROOT / "data" / "override" / "ACT_06.WAV"


def test_the_override_is_the_recording():
    data = SOURCE.read_bytes()
    assert data[:4] == b"OggS" and b"\x01vorbis" in data
    assert INSTALLED.read_bytes() == data, "copy sounds/turn_undead.ogg to data/override/ACT_06.WAV"


def test_every_removal_list_names_the_sound():
    for rel, marker in (("README.md", "**To uninstall:**"),
                        ("docs/RELEASE_INSTALL.md", "**Uninstall:**"),
                        ("tools/package.ps1", "Remove: delete"),
                        ("tools/linux/package.sh", "Remove: delete")):
        text = (ROOT / rel).read_text(encoding="utf-8-sig")
        i = text.index(marker)
        end = text.index("from the game folder.", i)
        sentence = text[i:end + len("from the game folder.")]
        for name in ("ACT_06.WAV", "SHAIR.BAM"):
            assert name in sentence, f"{rel}: the removal list does not name {name}: {sentence!r}"


def test_the_maneuver_plays_it():
    code = (ROOT / "src" / "modules" / "tbc" / "turn_undead.inl").read_text(encoding="utf-8")
    assert 'QueueSound("ACT_06")' in code


def test_the_picture_on_a_turned_creature():
    """Opcode 141 with param2 0 shows SHAIR, which PST:EE does not have: it must be a BAM in data/override."""
    assert (ROOT / "data" / "override" / "SHAIR.BAM").read_bytes()[:4] in (b"BAM ", b"BAMC")
    code = (ROOT / "src" / "modules" / "tbc" / "turn_undead.inl").read_text(encoding="utf-8")
    assert "engine::TryToTurn(" in code  # the engine shows it
