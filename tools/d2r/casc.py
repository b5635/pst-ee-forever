# SPDX-License-Identifier: GPL-2.0-or-later
"""Reads the installed Diablo II: Resurrected without CascView (the format is what CascLib documents: idx files, BLTE, TVFS).
python -I tools/casc.py list REGEX | get REGEX OUTDIR      (get keeps the folders; the name list is cached in work/casc_names.txt)"""
import glob, os, re, struct, sys, zlib
G = 'E:/Diablo II Resurrected/'; D = G+'Data/'
idx = {}
def _index():
    newest = {}
    for f in sorted(glob.glob(D+'data/*.idx')): newest[os.path.basename(f)[:2]] = f
    for f in newest.values():
        b = open(f, 'rb').read(); n = struct.unpack_from('<I', b)[0]; size_b, off_b, key_b, seg = b[8+4:8+8]; o = (8+n+15) & ~15; ln = struct.unpack_from('<I', b, o)[0]; o += 8; e = size_b+off_b+key_b
        for p in range(o, o+ln-e+1, e):
            v = int.from_bytes(b[p+key_b:p+key_b+off_b], 'big'); idx.setdefault(b[p:p+9], (v >> seg, v & (1 << seg)-1, int.from_bytes(b[p+key_b+off_b:p+e], 'little')))
def blte(b):
    assert b[:4] == b'BLTE'; h = struct.unpack_from('>I', b, 4)[0]
    if not h: parts = [b[8:]]
    else:
        n = struct.unpack_from('>I', b, 8)[0] & 0xffffff; o = h; parts = []
        for i in range(n): c = struct.unpack_from('>I', b, 12+24*i)[0]; parts.append(b[o:o+c]); o += c
    out = []
    for p in parts:
        k = p[:1]
        if k == b'N': out.append(p[1:])
        elif k == b'Z': out.append(zlib.decompress(p[1:]))
        elif k == b'F': out.append(blte(p[1:]))
        else: raise ValueError(f'block type {k}')
    return b''.join(out)
def ekey(k):
    if not idx: _index()
    a, o, n = idx[k[:9]]
    with open(f'{D}data/data.{a:03d}', 'rb') as f: f.seek(o+30); return blte(f.read(n-30))
def config():
    l = open(G+'.build.info').read().split('\n'); k = dict(zip([x.split('!')[0] for x in l[0].split('|')], l[1].split('|')))['Build Key']
    return dict(x.split(' = ') for x in open(f'{D}config/{k[:2]}/{k[2:4]}/{k}').read().split('\n') if ' = ' in x)
def tvfs(b, subs, prefix, out):
    assert b[:4] == b'TVFS'; ks = b[6]; po, pn, vo, vn, co, cn = struct.unpack_from('>6I', b, 12); cw = 4 if cn > 0xffffff else 3 if cn > 0xffff else 2 if cn > 0xff else 1
    def leaf(v, path):
        p = vo+v; n = b[p]; p += 1; spans = []
        for _ in range(n):
            size = struct.unpack_from('>I', b, p+4)[0]; c = co+int.from_bytes(b[p+8:p+8+cw], 'big'); spans.append((b[c:c+ks], size)); p += 8+cw
        if n == 1 and spans[0][0][:9] in subs: tvfs(ekey(spans[0][0]), subs, path+':', out)
        else: out[path] = spans
    def walk(p, end, path):
        cur = path
        while p < end:
            name = ''; val = None; pre = post = False
            if b[p] == 0: pre = True; p += 1
            if p < end and b[p] != 0xff: n = b[p]; name = b[p+1:p+1+n].decode('latin1'); p += 1+n
            if p < end and b[p] == 0: post = True; p += 1
            if p < end:
                if b[p] == 0xff: val = struct.unpack_from('>I', b, p+1)[0]; p += 5
                else: post = True
            if pre and cur and cur[-1] not in '/:': cur += '/'
            cur += name
            if post and cur and cur[-1] not in '/:': cur += '/'
            if val is None: continue
            if val & 0x80000000: n = (val & 0x7fffffff)-4; walk(p, p+n, cur); p += n
            else: leaf(val, cur)
            cur = path
    walk(po, po+pn, prefix)
def names():
    c = config(); subs = {bytes.fromhex(v.split()[1])[:9] for k, v in c.items() if re.fullmatch(r'vfs-\d+', k)}; out = {}; root = bytes.fromhex(c['vfs-root'].split()[1]); tvfs(ekey(root), subs-{root[:9]}, '', out); return out
def read(spans): return b''.join(ekey(k) for k, _ in spans)
if __name__ == '__main__':
    n = names(); cmd, rx = sys.argv[1], re.compile(sys.argv[2], re.I); hit = [k for k in n if rx.search(k)]
    if cmd == 'list':
        for k in hit: print(sum(s for _, s in n[k]), k)
    else:
        for k in hit:
            o = os.path.join(sys.argv[3], k.replace(':', '/')); os.makedirs(os.path.dirname(o), exist_ok=True)
            try: d = read(n[k])
            except (KeyError, ValueError) as e: print('  not here', k, e); continue
            open(o, 'wb').write(d); print(len(d), o)
