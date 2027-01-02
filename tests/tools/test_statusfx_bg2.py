# SPDX-License-Identifier: GPL-2.0-or-later
"""The Baldur's Gate II status-effect VVCs, BAMs, HD tables, light rows, sounds and preview."""
import struct
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / "data"
# destination BAM, source VVC, frames in cycle 0, frames in the BAM, start/loop WAV
STRIPS = [
    ("PFG2HORR", 30, 30, "PFG2HORR", "PFG2HORL"),
    ("PFG2CONF", 20, 60, "PFG2CONF", "PFG2CONL"),
]
VVC_Z = 64
VVC_DISPLAY = 0x0008  # blended: the additive draw the lighting module captures
VVC_SEQUENCE = 0x000D  # looping, modify for height, draw animation
HDS_SCALE = 4
HDS_MARGIN = 8


def bam(name):
    data = (DATA / "override" / f"{name}.BAM").read_bytes()
    assert data[:8] == b"BAM V1  "
    nf, nc, cidx = struct.unpack_from("<HBB", data, 8)
    ofr, opal, olut = struct.unpack_from("<3I", data, 12)
    frames = []
    for i in range(nf):
        w, h, cx, cy, off = struct.unpack_from("<HHhhI", data, ofr + i * 12)
        assert off & 0x80000000  # written raw
        frames.append((w, h, cx, cy, off & 0x7FFFFFFF))
    cycles = [struct.unpack_from("<HH", data, ofr + nf * 12 + i * 4) for i in range(nc)]
    return data, nf, nc, cycles, frames, opal


def test_bams_are_uncompressed_and_keep_the_bg2_frames():
    for name, cycle0, nframes, _snd, _loop in STRIPS:
        data, nf, nc, cycles, frames, opal = bam(name)
        assert nf == nframes, name
        assert nc == 1 and cycles[0][0] == cycle0, name
        assert frames[0][0] > 0 and frames[0][1] > 0
        assert opal + 1024 <= len(data)
        for w, h, _cx, _cy, off in frames:
            assert off + w * h <= len(data), name
    assert not (DATA / "statusfx_bg2.bin").exists()
    assert not (DATA / "statusfx_bg2_hd.bin").exists()


def test_vvcs_name_the_pf_bam_and_both_sound_layers():
    for name, _cycle0, _nframes, start, loop in STRIPS:
        vvc = (DATA / "override" / f"{name}.VVC").read_bytes()
        assert len(vvc) == 492 and vvc[:8] == b"VVC V1.0"
        assert vvc[8:16].rstrip(b"\0").decode() == name
        assert vvc[0x78:0x80].rstrip(b"\0").decode() == start
        assert vvc[0x80:0x88].rstrip(b"\0").decode() == loop
        assert struct.unpack_from("<I", vvc, 0x4C)[0] == VVC_Z
        assert struct.unpack_from("<H", vvc, 0x18)[0] == VVC_DISPLAY
        assert struct.unpack_from("<I", vvc, 0x20)[0] == VVC_SEQUENCE
        assert struct.unpack_from("<I", vvc, 0x5C)[0] == 0xFFFFFFFF  # stays until we remove it


def test_hd_tables_match_the_bams():
    for name, _cycle0, nframes, _snd, _loop in STRIPS:
        bam_data, nf, _nc, cycles, frames, _opal = bam(name)
        hds = (DATA / "hires" / "effects" / f"{name}.HDS").read_bytes()
        assert hds[:4] == b"HDS1"
        version, scale, margin, hf, hc, ofr, ocy, olu, nl, crc = struct.unpack_from("<HBBHHIIIII", hds, 4)
        assert (version, scale, margin, hf, hc, nl) == (1, HDS_SCALE, HDS_MARGIN, nf, 1, cycles[0][0])
        assert crc == zlib.crc32(bam_data)
        assert ofr == 32 and ocy == ofr + hf * 16 and olu == ocy + hc * 4
        for i, (w, h, cx, cy, _off) in enumerate(frames):
            fw, fh, fcx, fcy, at, size = struct.unpack_from("<HHhhII", hds, ofr + i * 16)
            assert (fw, fh, fcx, fcy) == (w, h, cx, cy)
            assert size > 0 and at + size <= len(hds), (name, i)


def test_light_rows_cover_the_same_frames():
    rows = [line.split("\t") for line in (DATA / "vfxmod.tsv").read_text(encoding="ascii").splitlines()
            if line and not line.startswith("#")]
    assert len(rows) >= sum(cycle0 for _, cycle0, _nf, _, _ in STRIPS)
    seen = {}
    keys = set()
    for name, cycle, frame, r, g, b, strength, cx, cy, bright in rows:
        key = (name, int(cycle), int(frame))
        assert key not in keys
        keys.add(key)
        seen.setdefault(name, set()).add((int(cycle), int(frame)))
        assert all(0.0 <= float(v) <= 1.0 for v in (r, g, b))
        assert float(strength) > 0 and float(bright) > 0
    for name, cycle0, _nf, _snd, _loop in STRIPS:
        assert seen[name] == {(0, i) for i in range(cycle0)}


def test_sounds_and_preview_are_shipped():
    for name, _cycle0, _nframes, start, loop in STRIPS:
        for wav in (start, loop):
            assert (DATA / "override" / f"{wav}.WAV").read_bytes()[:4] in (b"OggS", b"RIFF")
    for name in ("PFG2FEAR", "PFG2POIS"):
        assert not (DATA / "override" / f"{name}.WAV").exists()  # dropped: no face, no poison cloud
    assert (DATA / "config_media" / "statusfx_bg2.mp4").stat().st_size > 100000
    assert (DATA / "config_media" / "statusfx_bg2_card.mp4").stat().st_size > 10000


def test_switch_ships_on():
    ini = (DATA / "pst_forever.ini").read_text(encoding="utf-8")
    assert "\nbg2=1\n" in ini
