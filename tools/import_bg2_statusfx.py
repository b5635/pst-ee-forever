# SPDX-License-Identifier: GPL-2.0-or-later
r"""Copy Baldur's Gate II: Enhanced Edition's status-effect VVCs, BAMs and sounds into the mod.

The "Baldur's Gate II status effects" option plays these as the engine's own visual effects, so the
lighting module's spell lights / bloom and the HD effects work on them:

  horror     PFG2HORR.VVC -> PFG2HORR.BAM (BG2 CDHORROR -> SPMINDAT, a ring over the head)
  confusion  PFG2CONF.VVC -> PFG2CONF.BAM (BG2 SPCONFUS, the ring of birds over the head)

The VVCs are copied from the BG2 files with their BAM and two sound references changed to PF names.  The
BAMs are rewritten as uncompressed BAM V1 with the same frames, cycles and palette.  Both the start and
looping sound layers are copied; the engine's VVC player owns playback.  The VVC's vertical offset is raised
from BG2's 32 to 64 so the ring sits on top of the head in PST's sprites (the old statusfx particles' head
point).

The script also writes:
  data/hires/effects/<BAM>.HDS  x4 HD frames, straight alpha, 8 x1-px margin (engine [hires] effects)
  data/vfxmod.tsv               per-frame light rows for the lighting module, same format as vfxauto.tsv

Everything is prefixed PF so it can never collide with a PST or third-party resource.

  python -I tools/import_bg2_statusfx.py [--game DIR] [--out DIR] [--no-hd]
"""
import argparse
import os
import struct
import zlib

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_GAME = r"E:\Baldur's Gate II - Enhanced Edition"

# destination VVC, source VVC, source BAM, destination BAM, start/loop sound sources and destinations,
# vertical VVC offset.  A VVC's sound1 starts the animation; sound2 is the looping layer.
STRIPS = [
    dict(name="horror", vvc_src="CDHORROR", vvc="PFG2HORR", bam_src="SPMINDAT", bam="PFG2HORR",
         snd1_src="EFF_M15", snd1="PFG2HORR", snd2_src="AFT_P13", snd2="PFG2HORL", z=64),
    dict(name="confusion", vvc_src="SPCONFUS", vvc="PFG2CONF", bam_src="SPCONFUS", bam="PFG2CONF",
         snd1_src="EFF_M16", snd1="PFG2CONF", snd2_src="AFT_M12", snd2="PFG2CONL", z=64),
]
HD_SCALE = 4
HDS_MARGIN = 8
T_BAM, T_WAV, T_VVC = 1000, 4, 1019
LUMA = np.array([0.299, 0.587, 0.114], np.float32)


def load_key(game):
    d = open(os.path.join(game, "chitin.key"), "rb").read()
    nbif, nres, obif, ores = struct.unpack_from("<4I", d, 8)
    bif_names = [struct.unpack_from("<IIHH", d, obif + i * 12)[1:3] for i in range(nbif)]
    bifs = []
    for name_off, name_len in bif_names:
        bifs.append(d[name_off:name_off + name_len].rstrip(b"\0").decode().replace("\\", "/"))
    res = {}
    for i in range(nres):
        o = ores + i * 14
        name = d[o:o + 8].rstrip(b"\0").decode("latin1").upper()
        t, loc = struct.unpack_from("<HI", d, o + 8)
        if t in (T_BAM, T_WAV, T_VVC):
            res[(name, t)] = (bifs[loc >> 20], loc & 0x3FFF)
    return res


class Game:
    def __init__(self, path):
        self.path = path
        self.res = load_key(path)
        self.cache = {}

    def read(self, name, t):
        name = name.upper()
        key = (name, t)
        if key not in self.res:
            raise SystemExit(f"{name}.{t} is not in {self.path}")
        bif, idx = self.res[key]
        if bif not in self.cache:
            b = open(os.path.join(self.path, bif), "rb").read()
            n, _, oe = struct.unpack_from("<3I", b, 8)
            ents = [struct.unpack_from("<IIIHH", b, oe + i * 16)[1:3] for i in range(n)]
            self.cache[bif] = (b, ents)
        b, ents = self.cache[bif]
        off, size = ents[idx]
        return b[off:off + size]


def read_bam(data):
    """A decompressed BAM V1: frames, cycles, lookup, palette and transparent index."""
    if data[:4] == b"BAMC":
        data = zlib.decompress(data[12:])
    if data[:8] != b"BAM V1  ":
        raise SystemExit(f"not a BAM V1: {data[:8]!r}")
    nf, nc, cidx = struct.unpack_from("<HBB", data, 8)
    ofr, opal, olut = struct.unpack_from("<3I", data, 12)
    rawpal = data[opal:opal + 1024]
    if len(rawpal) != 1024:
        raise SystemExit("BAM palette is short")
    pal = np.frombuffer(data, np.uint8, 1024, opal).reshape(256, 4)[:, [2, 1, 0]].copy()
    cycles = [struct.unpack_from("<HH", data, ofr + nf * 12 + i * 4) for i in range(nc)]
    nl = max((c + f for c, f in cycles), default=0)
    lut = list(struct.unpack_from(f"<{nl}H", data, olut)) if nl else []
    frames = []
    for i in range(nf):
        w, h, cx, cy, off = struct.unpack_from("<HHhhI", data, ofr + i * 12)
        raw = off & 0x80000000
        off &= 0x7FFFFFFF
        if raw:
            idx = np.frombuffer(data, np.uint8, w * h, off).reshape(h, w).copy()
        else:
            px = np.empty(w * h, np.uint8)
            j, o = 0, off
            while j < w * h:
                b = data[o]
                o += 1
                if b == cidx:
                    k = min(data[o] + 1, w * h - j)
                    o += 1
                    px[j:j + k] = cidx
                    j += k
                else:
                    px[j] = b
                    j += 1
            idx = px.reshape(h, w)
        frames.append((w, h, cx, cy, idx))
    return dict(frames=frames, cycles=cycles, lut=lut, pal=pal, rawpal=rawpal, cidx=cidx)


def write_bam(path, bam):
    """Write every frame uncompressed as BAM V1, preserving the palette and animation tables."""
    frames, cycles, lut = bam["frames"], bam["cycles"], bam["lut"]
    nf, nc = len(frames), len(cycles)
    ofr = 0x18
    oc = ofr + nf * 12
    opal = oc + nc * 4
    olut = opal + 1024
    data_at = olut + len(lut) * 2
    blobs, entries = [], []
    at = data_at
    for w, h, cx, cy, idx in frames:
        blob = idx.tobytes()
        entries.append(struct.pack("<HHhhI", w, h, cx, cy, at | 0x80000000))
        blobs.append(blob)
        at += len(blob)
    head = struct.pack("<8sHBB3I", b"BAM V1  ", nf, nc, bam["cidx"], ofr, opal, olut)
    body = b"".join(entries)
    body += b"".join(struct.pack("<HH", *c) for c in cycles)
    body += bam["rawpal"]
    body += struct.pack(f"<{len(lut)}H", *lut) if lut else b""
    body += b"".join(blobs)
    data = head + body
    with open(path, "wb") as f:
        f.write(data)
    return data


def read_vvc(game, name):
    d = game.read(name, T_VVC)
    if d[:8] != b"VVC V1.0" or len(d) < 0x9C:
        raise SystemExit(f"{name}.VVC: unexpected header or length {len(d)}")
    return bytearray(d)


def put_ref(vvc, off, name):
    b = name.encode("ascii").upper()
    if len(b) > 8:
        raise SystemExit(f"resource name too long: {name}")
    vvc[off:off + 8] = b + b"\0" * (8 - len(b))


def make_vvc(game, st):
    vvc = read_vvc(game, st["vvc_src"])
    put_ref(vvc, 0x08, st["bam"])
    put_ref(vvc, 0x78, st["snd1"])
    put_ref(vvc, 0x80, st["snd2"])
    struct.pack_into("<I", vvc, 0x4C, st["z"])
    return bytes(vvc)


def write_wavs(game, outdir):
    for st in STRIPS:
        for src_key, dst_key in (("snd1_src", "snd1"), ("snd2_src", "snd2")):
            data = game.read(st[src_key], T_WAV)
            path = os.path.join(outdir, st[dst_key] + ".WAV")
            with open(path, "wb") as f:
                f.write(data)
            print(f"  {st[src_key]}.WAV -> {os.path.relpath(path, ROOT)} ({len(data)} bytes)")


def rgba_frame(frame, pal):
    """Straight RGBA with BG2's index 0 see-through."""
    w, h, _cx, _cy, idx = frame
    out = np.empty((h, w, 4), np.uint8)
    out[..., :3] = pal[idx]
    out[..., 3] = np.where(idx == 0, 0, 255)
    return out


def premultiply(rgba):
    a = rgba[..., 3:4].astype(np.float32) / 255.0
    out = np.empty_like(rgba)
    out[..., :3] = np.round(rgba[..., :3].astype(np.float32) * a).astype(np.uint8)
    out[..., 3] = rgba[..., 3]
    return out


def upscale4(premul):
    """x4 Lanczos of premultiplied RGBA; RGB is clamped to alpha so bright edges never bleed black."""
    h, w = premul.shape[:2]
    out = np.empty((h * HD_SCALE, w * HD_SCALE, 4), np.float32)
    for k in range(4):
        ch = Image.fromarray(premul[..., k]).resize((w * HD_SCALE, h * HD_SCALE), Image.Resampling.LANCZOS)
        out[..., k] = np.asarray(ch, np.float32)
    out = np.clip(np.round(out), 0, 255).astype(np.uint8)
    out[..., :3] = np.minimum(out[..., :3], out[..., 3:4])
    return out


def straight(hd):
    """Turn an upscaled premultiplied image back into straight alpha for the .HDS format."""
    a = hd[..., 3:4].astype(np.float32)
    rgb = np.where(a > 0, hd[..., :3].astype(np.float32) * 255.0 / np.maximum(a, 1.0), 0.0)
    out = np.empty_like(hd)
    out[..., :3] = np.clip(np.rint(rgb), 0, 255).astype(np.uint8)
    out[..., 3] = hd[..., 3]
    return out


def write_hds_file(path, raw_bam, bam, pal):
    """x4 HD frames for every BAM frame, straight alpha with HDS_MARGIN x1 pixels around each frame."""
    # Imported lazily: the HD builder needs the tool's numpy/PIL/zstandard packages, while the BAM and
    # VVC copy itself only needs numpy/PIL.
    import importlib.util
    from types import SimpleNamespace

    sp = importlib.util.spec_from_file_location(
        "pstf_hires_sprites", os.path.join(ROOT, "tools", "hires", "sprites.py"))
    H = importlib.util.module_from_spec(sp)
    sp.loader.exec_module(H)

    frames = [SimpleNamespace(w=w, h=h, cx=cx, cy=cy) for w, h, cx, cy, _idx in bam["frames"]]
    bam_obj = SimpleNamespace(frames=frames, cycles=bam["cycles"], lookup=bam["lut"])
    margin = HDS_MARGIN * HD_SCALE
    out_frames = []
    for w, h, _cx, _cy, idx in bam["frames"]:
        rgba = straight(upscale4(premultiply(rgba_frame((w, h, _cx, _cy, idx), pal))))
        img = np.zeros((h * HD_SCALE + 2 * margin, w * HD_SCALE + 2 * margin, 4), np.uint8)
        img[margin:margin + h * HD_SCALE, margin:margin + w * HD_SCALE] = rgba
        low = H.low_pass(img)
        out_frames.append((img, low, None))
    H.write_hds(path, bam_obj, raw_bam, out_frames, False, HDS_MARGIN, HD_SCALE)
    print(f"{os.path.relpath(path, ROOT)}: {len(out_frames)} frames, {os.path.getsize(path)} bytes")


def light_rows(name, bam):
    """The lighting module's per-frame light rows (the same calculation as tools/vfxscan.py)."""
    pal = bam["pal"]
    rows = []
    for c, (count, first) in enumerate(bam["cycles"]):
        for f in range(count):
            fi = bam["lut"][first + f]
            if fi >= len(bam["frames"]):
                continue
            w, h, _cx, _cy, idx = bam["frames"][fi]
            if w <= 0 or h <= 0:
                rows.append((name, c, f, 1.0, 1.0, 1.0, 0.0, 0.0, 0.0, 0))
                continue
            rgb = pal[idx].astype(np.float32) / 255.0
            lum = rgb @ LUMA
            lum[idx == 0] = 0.0
            total = float(lum.sum())
            strength = total / float(w * h)
            if total <= 1e-6:
                rows.append((name, c, f, 1.0, 1.0, 1.0, 0.0, w / 2.0, h / 2.0, 0))
                continue
            mx, mn = rgb.max(axis=2), rgb.min(axis=2)
            sat = np.where(mx > 1e-4, (mx - mn) / np.maximum(mx, 1e-4), 0.0)
            wc = lum * (0.2 + sat)
            col = (rgb * wc[..., None]).reshape(-1, 3).sum(0) / max(float(wc.sum()), 1e-6)
            col = col / max(float(col.max()), 1e-6)
            peak = float(lum.max())
            m = lum >= 0.5 * peak
            w2 = np.where(m, lum * lum, 0.0)
            ys, xs = np.mgrid[0:h, 0:w]
            s = float(w2.sum())
            cx = float((w2 * (xs + 0.5)).sum() / s) if s > 0 else w / 2.0
            cy = float((w2 * (ys + 0.5)).sum() / s) if s > 0 else h / 2.0
            rows.append((name, c, f, float(col[0]), float(col[1]), float(col[2]), strength, cx, cy,
                         int(m.sum())))
    return rows


def write_vfxmod(path, tables):
    """Rewrite this tool's rows, keeping rows of other tools (the Icewind hit effects)."""
    names = {name for name, _ in tables}
    rows = []
    if os.path.exists(path):
        with open(path, encoding="ascii") as f:
            for line in f.read().splitlines():
                if not line or line.startswith("#") or "\t" not in line:
                    continue
                if line.split("\t", 1)[0] not in names:
                    rows.append(line)
    for name, bam in tables:
        for r in light_rows(name, bam):
            rows.append(f"{r[0]}\t{r[1]}\t{r[2]}\t{r[3]:.3f}\t{r[4]:.3f}\t{r[5]:.3f}\t{r[6]:.4f}\t"
                        f"{r[7]:.1f}\t{r[8]:.1f}\t{r[9]}")
    rows.sort(key=lambda line: (line.split("\t")[0], int(line.split("\t")[1]), int(line.split("\t")[2])))
    with open(path, "w", encoding="ascii", newline="\n") as f:
        f.write("# SPDX-License-Identifier: GPL-2.0-or-later\n"
                "# Written by tools/import_bg2_statusfx.py and tools/import_iwd_damage_hits.py. "
                "BAM cycle frame r g b strength cx cy bright\n")
        f.write("\n".join(rows) + ("\n" if rows else ""))
    print(f"{os.path.relpath(path, ROOT)}: {len(rows)} light rows")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", default=DEFAULT_GAME)
    ap.add_argument("--out", default=os.path.join(ROOT, "data"))
    ap.add_argument("--no-hd", action="store_true")
    a = ap.parse_args()
    game = Game(a.game)
    override = os.path.join(a.out, "override")
    hd_dir = os.path.join(a.out, "hires", "effects")
    os.makedirs(override, exist_ok=True)
    os.makedirs(hd_dir, exist_ok=True)

    tables = []
    for st in STRIPS:
        bam = read_bam(game.read(st["bam_src"], T_BAM))
        st["frames"] = bam["frames"]
        raw = write_bam(os.path.join(override, st["bam"] + ".BAM"), bam)
        with open(os.path.join(override, st["vvc"] + ".VVC"), "wb") as f:
            f.write(make_vvc(game, st))
        tables.append((st["bam"], bam))
        print(f"{st['name']:9s} {st['vvc_src']:8s} -> {st['vvc']}.VVC / {st['bam']}.BAM: "
              f"{len(bam['frames'])} frames, z {st['z']}")
        if not a.no_hd:
            write_hds_file(os.path.join(hd_dir, st["bam"] + ".HDS"), raw, bam, bam["pal"])

    write_wavs(game, override)
    write_vfxmod(os.path.join(a.out, "vfxmod.tsv"), tables)


if __name__ == "__main__":
    main()
