# SPDX-License-Identifier: GPL-2.0-or-later
"""The Icewind Dale damage-hit art (statusfx.damage_iwd): its files, VVC references and HD work list."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OVERRIDE = ROOT / "data" / "override"

VVC_BAMS = {
    "PFFIREH": "PFFIREH",
    "PFELECH": "PFELECH",
    "PFCOLDH": "PFCOLDH",
    "PFACIDH": "PFACIDH",
}
BAMS = ["PFFIREH", "PFFIREL", "PFELECH", "PFELECL", "PFCOLDH", "PFCOLDL", "PFACIDH"]
WAVS = ["PFFIRE", "PFELEC", "PFCOLD", "PFACID"]


def test_vvc_files_reference_their_prefixed_bam():
    for vvc, bam in VVC_BAMS.items():
        data = (OVERRIDE / (vvc + ".VVC")).read_bytes()
        assert data[:8] == b"VVC V1.0"
        assert data[8:16].rstrip(b"\0") == bam.encode()
        assert (OVERRIDE / (bam + ".BAM")).stat().st_size > 1000


def test_all_hit_and_linger_bams_and_sounds_are_present():
    for bam in BAMS:
        assert (OVERRIDE / (bam + ".BAM")).stat().st_size > 100
    for wav in WAVS:
        assert (OVERRIDE / (wav + ".WAV")).read_bytes()[:4] in (b"RIFF", b"OggS")


def test_effect_bams_list_has_all_hd_sources():
    rows = (ROOT / "tools" / "hires" / "effect_bams.txt").read_text(encoding="utf-8").splitlines()
    names = {r.split("\t")[0] for r in rows if r and not r.startswith("#") and "\t" in r}
    for bam in BAMS:
        assert bam in names
    assert "PFFIREH\t16\t8556\tDMGTYPES" in rows


def test_the_shipped_switch_defaults_to_icewind():
    ini = (ROOT / "data" / "pst_forever.ini").read_text(encoding="utf-8")
    assert "\ndamage_iwd=1\n" in ini
    assert "damage_style" not in ini
