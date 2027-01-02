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


def test_the_hd_frames_ship_in_the_mod():
    hd = ROOT / "data" / "hires" / "effects"
    for bam in BAMS:
        path = hd / (bam + ".HDS")
        assert path.exists(), path
        assert path.stat().st_size > 1000


def test_every_hit_bam_has_per_frame_light_rows():
    rows = (ROOT / "data" / "vfxmod.tsv").read_text(encoding="ascii").splitlines()
    seen = {}
    for line in rows:
        if not line or line.startswith("#") or "\t" not in line:
            continue
        name, cycle, frame = line.split("\t")[:3]
        seen.setdefault(name, set()).add((int(cycle), int(frame)))
    expected = {"PFFIREH": 16, "PFFIREL": 8, "PFELECH": 12, "PFELECL": 24,
                "PFCOLDH": 16, "PFCOLDL": 20, "PFACIDH": 16}
    for bam, frames in expected.items():
        assert len(seen.get(bam, ())) == frames, bam
