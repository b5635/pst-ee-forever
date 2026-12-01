# SPDX-License-Identifier: GPL-2.0-or-later
"""Pixel diff of two same-size BMP shots (PSTF_LightShot): how many pixels changed, where, darker or lighter.

python -I tools/shot_diff.py A.bmp B.bmp [--rect X0,Y0,X1,Y1] [--threshold N] [--out DIFF.png]
Sums of |B - A| over R, G, B per pixel above the threshold (default 6) count as changed. --out writes the
changes (red darker in B, green lighter) over a dimmed A, for a look (needs ffmpeg-free PNG: pure Python).
"""
import argparse
import struct
import sys
import zlib


def read_bmp(path):
    b = open(path, 'rb').read()
    off = struct.unpack_from('<I', b, 10)[0]
    w, h = struct.unpack_from('<ii', b, 18)
    bpp = struct.unpack_from('<H', b, 28)[0] // 8
    top_down = h < 0
    h = abs(h)
    row = (w * bpp + 3) & ~3

    def px(x, y):
        i = off + (y if top_down else h - 1 - y) * row + x * bpp
        return b[i + 2], b[i + 1], b[i]  # r, g, b
    return w, h, px


def write_png(path, w, h, rows):
    raw = b''.join(b'\x00' + bytes(r) for r in rows)

    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xFFFFFFFF)
    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
    png += chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b'')
    open(path, 'wb').write(png)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('a')
    ap.add_argument('b')
    ap.add_argument('--rect')
    ap.add_argument('--threshold', type=int, default=6)
    ap.add_argument('--out')
    o = ap.parse_args()
    wa, ha, pa = read_bmp(o.a)
    wb, hb, pb = read_bmp(o.b)
    if (wa, ha) != (wb, hb):
        sys.exit('sizes differ: %dx%d vs %dx%d' % (wa, ha, wb, hb))
    x0, y0, x1, y1 = 0, 0, wa, ha
    if o.rect:
        x0, y0, x1, y1 = (int(v) for v in o.rect.split(','))
    n = darker = 0
    total = 0
    bx0, by0, bx1, by1 = 1 << 30, 1 << 30, -1, -1
    rows = []
    for y in range(ha):
        row = []
        for x in range(wa):
            ca, cb = pa(x, y), pb(x, y)
            d = sum(cb) - sum(ca)
            hit = x0 <= x < x1 and y0 <= y < y1 and abs(d) > o.threshold
            if hit:
                n += 1
                total += d
                darker += d < 0
                bx0, by0, bx1, by1 = min(bx0, x), min(by0, y), max(bx1, x), max(by1, y)
            if o.out:
                g = sum(ca) // 6
                row += ([min(255, 80 + abs(d) * 2), g // 2, g // 2] if hit and d < 0 else
                        [g // 2, min(255, 80 + abs(d) * 2), g // 2] if hit else [g, g, g])
        if o.out:
            rows.append(row)
    print('changed %d px (darker %d), mean %+.1f, box %s' % (
        n, darker, total / n if n else 0.0, (bx0, by0, bx1, by1) if n else '-'))
    if o.out:
        write_png(o.out, wa, ha, rows)


if __name__ == '__main__':
    main()
