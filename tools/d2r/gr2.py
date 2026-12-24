# SPDX-License-Identifier: GPL-2.0-or-later
"""Granny 2 (v7, 64-bit) files: sections unpacked, pointers and types resolved. gr2.py FILE = the type tree with values."""
import ctypes, os, struct, sys
_dll = ctypes.CDLL(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'bitknit.dll'))
def unpack(b, size):
    if not size: return b''
    out = ctypes.create_string_buffer(size); at = ctypes.c_int()
    r = _dll.bk_decode(b, len(b), out, size, ctypes.byref(at))
    if r: raise ValueError(f'bitknit error {r} at {at.value} of {size}')
    return out.raw
SIZE = {1:0, 2:8, 3:12, 4:12, 5:16, 7:20, 8:8, 9:68, 10:4, 11:1, 12:1, 13:1, 14:1, 15:2, 16:2, 17:2, 18:2, 19:4, 20:4, 21:2, 22:8}
FMT = {10:'f', 11:'b', 12:'B', 13:'b', 14:'B', 15:'h', 16:'H', 17:'h', 18:'H', 19:'i', 20:'I', 21:'e'}
class Gr2:
    def __init__(self, path):
        d = open(path, 'rb').read(); base = 0x20
        self.tag = struct.unpack_from('<I', d, base+36)[0]
        ver, size, crc, off, n = struct.unpack_from('<5I', d, base)
        self.root_type = struct.unpack_from('<2I', d, base+20); self.root = struct.unpack_from('<2I', d, base+28)
        self.sec, self.ptr = [], {}
        heads = [struct.unpack_from('<11I', d, base+off+44*i) for i in range(n)]
        for h in heads:
            raw = d[h[1]:h[1]+h[2]]; self.sec.append(unpack(raw + b'\0'*16, h[3]) if h[0] == 4 else raw)
        for i, h in enumerate(heads):
            if not h[8]: continue
            p = struct.unpack_from('<I', d, h[7])[0]; fix = unpack(d[h[7]+4:h[7]+4+p] + b'\0'*16, h[8]*12) if h[0] == 4 else d[h[7]:h[7]+12*h[8]]
            for a, s, o in struct.iter_unpack('<3I', fix): self.ptr[i, a] = (s, o)
        self.types = {}
    def s(self, p):
        if p is None: return None
        b = self.sec[p[0]]; return b[p[1]:b.index(b'\0', p[1])].decode('utf8', 'replace')
    def type(self, p):
        if p in self.types: return self.types[p]
        out = self.types[p] = []; s, o = p; off = 0
        while True:
            t = struct.unpack_from('<I', self.sec[s], o)[0]
            if not t: break
            name = self.s(self.ptr.get((s, o+4))); ref = self.ptr.get((s, o+12)); n = max(1, struct.unpack_from('<i', self.sec[s], o+20)[0])
            sz = sum(0 for _ in ()) if t != 1 else self.size(ref)
            sz = sz if t == 1 else SIZE[t]; al = 4 if t in (2,3,4,5,7,8,9,10,19,20,1) else 2 if t in (15,16,17,18,21) else 1
            out.append((name, t, ref, n, off)); off += sz*n; o += 44
        out.append((None, 0, None, 0, off)); return out
    def size(self, tp): return self.type(tp)[-1][4]
    def read(self, tp, p):
        r = {}
        for name, t, ref, n, off in self.type(tp)[:-1]:
            v = [self.val(t, ref, (p[0], p[1]+off+i*(self.size(ref) if t == 1 else SIZE[t]))) for i in range(n)]
            r[name] = v if n > 1 else v[0]
        return r
    def val(self, t, ref, p):
        s, o = p; b = self.sec[s]
        if t in FMT: return struct.unpack_from('<'+FMT[t], b, o)[0]
        if t == 8: return self.s(self.ptr.get(p))
        if t == 1: return self.read(ref, p)
        if t == 2: q = self.ptr.get(p); return Ref(self, ref, q, 1) if q else None
        if t in (3, 4): n = struct.unpack_from('<I', b, o)[0]; q = self.ptr.get((s, o+4)); return Ref(self, ref, q, n, t == 4)
        if t == 5: return Ref(self, self.ptr.get(p), self.ptr.get((s, o+8)), 1)
        if t == 7: return Ref(self, self.ptr.get(p), self.ptr.get((s, o+12)), struct.unpack_from('<I', b, o+8)[0])
        if t == 9: x = struct.unpack_from('<I16f', b, o); return {'flags':x[0], 'pos':x[1:4], 'rot':x[4:8], 'scale':x[8:17]}
        return b[o:o+SIZE[t]].hex()
class Ref:
    """A pointer to n records; get(i) reads one, all() reads them."""
    def __init__(self, g, t, p, n, of_ptr=False): self.g, self.t, self.p, self.n, self.of = g, t, p, n if p else 0, of_ptr
    def __len__(self): return self.n
    def get(self, i=0):
        s, o = self.p
        if self.of: q = self.g.ptr.get((s, o+8*i)); return self.g.read(self.t, q) if q else None
        return self.g.read(self.t, (s, o+i*self.g.size(self.t)))
    def __iter__(self): return (self.get(i) for i in range(self.n))
    def raw(self): s, o = self.p; return self.g.sec[s][o:o+self.n*self.g.size(self.t)]
def show(v, name='', d=0, deep=6, most=2):
    pad = '  '*d
    if isinstance(v, dict) and 'flags' not in v:
        print(f'{pad}{name}:'); [show(x, k, d+1, deep, most) for k, x in v.items()]
    elif isinstance(v, Ref):
        print(f'{pad}{name} -> {v.n} x {[(f[0], f[1]) for f in v.g.type(v.t)[:-1]][:12] if v.t else None}')
        if d < deep and v.n and v.t:
            for i in range(min(v.n, most)): show(v.get(i), f'[{i}]', d+1, deep, most)
    else: print(f'{pad}{name} = {str(v)[:160]}')
if __name__ == '__main__':
    g = Gr2(sys.argv[1]); print([len(s) for s in g.sec], len(g.ptr), 'pointers')
    show(g.read(g.root_type, g.root), 'root', deep=int(sys.argv[2]) if len(sys.argv) > 2 else 4)
