# SPDX-License-Identifier: GPL-2.0-or-later
"""D2R .texture (magic <DE() -> PNG, through a DDS header and PIL. texture.py OUT_DIR FILE .."""
import io, os, struct, sys
from PIL import Image
def load(path):
    d = open(path, 'rb').read(); assert d[:4] == b'<DE(', path
    fmt = struct.unpack_from('<H', d, 4)[0]; w, h = struct.unpack_from('<2I', d, 8); size, off = struct.unpack_from('<2I', d, 0x24)
    raw = d[0x28+off:0x28+off+size]
    if fmt in (31,): return Image.frombytes('RGBA', (w, h), raw)
    cc = {57: b'DXT1', 58: b'DXT1', 61: b'DXT5', 62: b'DXT5', 63: b'ATI1', 65: b'ATI2'}.get(fmt)
    if not cc: raise ValueError(f'{path}: format {fmt}, {w}x{h}, {size} bytes')
    dds = struct.pack('<4s7I44x2I4s5I5I', b'DDS ', 124, 0x1007, h, w, size, 0, 1, 32, 4, cc, 0, 0, 0, 0, 0, 0x1000, 0, 0, 0, 0)
    return Image.open(io.BytesIO(dds+raw)).convert('RGBA')
if __name__ == '__main__':
    os.makedirs(sys.argv[1], exist_ok=True)
    for p in sys.argv[2:]:
        try:
            im = load(p); n = os.path.basename(p).replace('.texture', '.png')
            if '_nrm' in n.lower():   # x in alpha, y in green -> a plain OpenGL normal map
                import numpy as np
                a = np.asarray(im).astype(float)/127.5-1; x, y = a[..., 3], -a[..., 1]
                im = Image.fromarray(((np.dstack([x, y, np.sqrt(np.clip(1-x*x-y*y, 0, 1))])+1)*127.5).astype('uint8'))
            im.save(os.path.join(sys.argv[1], n)); print(n, im.size)
        except Exception as e: print('FAILED', p, repr(e))
