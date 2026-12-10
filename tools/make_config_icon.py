# SPDX-License-Identifier: GPL-2.0-or-later
"""Makes src/config_tool/app.ico, the icon of pst_forever_config.exe: the Torment symbol, taken from the game's own
Torment.exe (every size it has, via PrivateExtractIcons). The picture is the game's, so the .ico is what we embed
at build time and not something to hand around separately.
  python -I tools/make_config_icon.py [--exe PATH] [--preview OUT.png]"""
import ctypes, sys
from ctypes import wintypes
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
EXE = r"C:\GOG Games\Planescape Torment - Enhanced Edition\Torment.exe"
SIZES = [16, 24, 32, 48, 64, 128, 256]


def extract(exe, size):
    hicon = wintypes.HICON()
    n = ctypes.windll.user32.PrivateExtractIconsW(exe, 0, size, size, ctypes.byref(hicon), None, 1, 0)
    if n < 1 or not hicon:
        return None
    ii = wintypes.HICON(hicon.value)
    # draw it into a 32-bit DIB to keep the alpha
    class BIH(ctypes.Structure):
        _fields_ = [("sz", wintypes.DWORD), ("w", wintypes.LONG), ("h", wintypes.LONG), ("pl", wintypes.WORD), ("bc", wintypes.WORD),
                    ("comp", wintypes.DWORD), ("si", wintypes.DWORD), ("x", wintypes.LONG), ("y", wintypes.LONG),
                    ("cu", wintypes.DWORD), ("ci", wintypes.DWORD)]
    gdi, user = ctypes.windll.gdi32, ctypes.windll.user32
    bih = BIH(ctypes.sizeof(BIH), size, -size, 1, 32, 0, 0, 0, 0, 0, 0)
    dc = gdi.CreateCompatibleDC(None)
    bits = ctypes.c_void_p()
    bmp = gdi.CreateDIBSection(dc, ctypes.byref(bih), 0, ctypes.byref(bits), None, 0)
    old = gdi.SelectObject(dc, bmp)
    user.DrawIconEx(dc, 0, 0, ii, size, size, 0, None, 3)  # DI_NORMAL
    raw = ctypes.string_at(bits, size * size * 4)
    gdi.SelectObject(dc, old); gdi.DeleteObject(bmp); gdi.DeleteDC(dc); user.DestroyIcon(ii)
    return Image.frombuffer("RGBA", (size, size), raw, "raw", "BGRA", 0, 1)


def main():
    exe = sys.argv[sys.argv.index("--exe") + 1] if "--exe" in sys.argv else EXE
    imgs = [extract(exe, s) for s in SIZES]
    if not all(imgs):
        sys.exit(f"could not read the icon sizes from {exe}")
    out = ROOT / "src" / "config_tool" / "app.ico"
    imgs[-1].save(out, format="ICO", sizes=[(s, s) for s in SIZES], append_images=imgs[:-1])
    print("wrote", out)
    if "--preview" in sys.argv:
        p = Path(sys.argv[sys.argv.index("--preview") + 1])
        strip = Image.new("RGBA", (sum(SIZES) + 10 * len(SIZES), 270), (60, 60, 64, 255))
        x = 5
        for s, im in zip(SIZES, imgs):
            strip.paste(im, (x, 5), im); x += s + 10
        strip.save(p)


main()
