# SPDX-License-Identifier: GPL-2.0-or-later
"""The BG2:EE / IWD:EE bodies of the Encounters mod's sprite gallery (page "main"), measured for the character maker.

  python -I tools/mp/bodies.py list [REGEX]         one line per body: height against the Nameless One, weapon layers, casting, state
  python -I tools/mp/bodies.py codes                item animation codes (ITM 0x22) by item type in PST, BG2 and IWD
  python -I tools/mp/bodies.py users                what the source games' own creatures of each body hold
  python -I tools/mp/bodies.py sheet OUT.png PRE..  pictures: standing, casting, and one attack per weapon layer

Reads the games and D:\\pst-encounters (its reader research/tools/ie.py) and the asset repo; writes nothing but OUT.
Engine rules (docs/MULTIPLAYER_PLAN.md "Bodies"): monster_icewind loads PREFIX + first letter of the item's code + action
(CGameAnimationTypeMonsterIcewind::EquipWeapon, lin 464730), monster loads PREFIX + G1/G2 + the whole code (lin 465810).
"""
import collections, csv, os, re, struct, sys, zlib

REPO, ASSETS = r"D:\pst-encounters", r"E:\pst-ee-forever-assets"
sys.path.insert(0, os.path.join(REPO, "research", "tools"))
from ie import Game  # noqa: E402

GAMES = {}
ACTIONS = {"A1", "A2", "A3", "A4", "CA", "DE", "GH", "GU", "SC", "SD", "SL", "SP", "TW", "WK"}
ITEM_TYPES = {0x05: "arrow", 0x0F: "bow", 0x10: "dagger", 0x11: "mace/club", 0x12: "sling", 0x13: "short sword", 0x14: "long sword",
              0x15: "hammer", 0x16: "morning star", 0x17: "flail", 0x19: "axe", 0x1A: "staff", 0x1B: "crossbow", 0x1C: "hand", 0x1D: "spear",
              0x1E: "halberd", 0x39: "2h sword", 0x45: "scimitar", 0x40: "club", 0x44: "?"}


def game(g):
    return GAMES.setdefault(g, None) or GAMES.__setitem__(g, Game(g)) or GAMES[g]


def bodies():
    with open(os.path.join(REPO, "docs", "sprite_gallery", "sprite_index.csv"), encoding="utf-8") as f:
        rows = [r for r in csv.DictReader(f) if r["page"] == "main" and r["bam_prefix"]]
    rows.sort(key=lambda r: r["game"] != "bg2ee")
    out = {}
    for r in rows:
        out.setdefault(r["bam_prefix"].upper(), r)
    return out


class Bam:
    def __init__(self, raw):
        if raw[:4] == b"BAMC":
            raw = zlib.decompress(raw[12:])
        assert raw[:8] == b"BAM V1  "
        n, nc, self.rle = struct.unpack_from("<HBB", raw, 8)
        of, op, ol = struct.unpack_from("<3I", raw, 12)
        self.raw, self.fr = raw, [struct.unpack_from("<HHhhI", raw, of + i * 12) for i in range(n)]
        cyc = [struct.unpack_from("<HH", raw, of + n * 12 + i * 4) for i in range(nc)]
        self.cycles = [[struct.unpack_from("<H", raw, ol + 2 * (s + k))[0] for k in range(c)] for c, s in cyc]
        self.pal = [(raw[op + i * 4 + 2], raw[op + i * 4 + 1], raw[op + i * 4]) for i in range(256)]

    def pixels(self, i):
        w, h, cx, cy, o = self.fr[i]
        raw, p, want, out = self.raw, o & 0x7FFFFFFF, w * h, bytearray()
        if o >> 31:
            return raw[p:p + want]
        while len(out) < want:
            b = raw[p]; p += 1
            if b == self.rle:
                out += bytes([b]) * (raw[p] + 1); p += 1
            else:
                out.append(b)
        return bytes(out[:want])


def names_of(g, pre):
    return {n for n, _ in game(g).names("BAM") if n.startswith(pre)}


def bam(g, n):
    raw = game(g).read(n, "BAM")
    try:
        return Bam(raw) if raw else None
    except AssertionError:
        return None


def real(g, n):
    b = bam(g, n)
    return bool(b) and any(max(f[0], f[1]) > 8 for f in b.fr)


def layers(g, pre):
    """{weapon code: [its actions]} with empty placeholders left out."""
    out = collections.defaultdict(list)
    for n in sorted(names_of(g, pre)):
        s = n[len(pre):]
        if len(s) == 3 and s[1:] in ACTIONS and real(g, n):
            out[s[0]].append(s[1:])
        elif len(s) == 4 and s[:2] in ("G1", "G2") and not s[2:].isdigit() and real(g, n):
            out[s[2:]].append(s[:2])
    return {c: v for c, v in out.items() if len(c) > 1 or "GH" in v}  # PREFIX + "SDE" is the east half of SD, no layer


def height(g, n, cycle=0):
    """Median height above the feet line of the solid pixels (shadow entries 0/1 left out), in px."""
    b = bam(g, n)
    if not b:
        return 0
    hs = []
    for i in (b.cycles[cycle] if cycle < len(b.cycles) and b.cycles[cycle] else [])[:6]:
        if i >= len(b.fr):
            continue
        w, h, cx, cy, _ = b.fr[i]
        px = b.pixels(i)
        ys = [y for y in range(h) if sum(v > 1 for v in px[y * w:(y + 1) * w]) >= 2]
        if ys:
            hs.append(cy - ys[0])
    return sorted(hs)[len(hs) // 2] if hs else 0


def body_height(g, pre):
    for a in ("SD", "SC"):
        h = height(g, pre + a)
        if h:
            return h
    hs = []  # monster: the tallest of the pieces' (G1, G11..), over the first cycles with a picture
    for n in names_of(g, pre):
        if n[len(pre):] in ("G1", "G11"):
            b = bam(g, n)
            one = [h for h in (height(g, n, c) for c in range(len(b.cycles) if b else 0)) if h > 10]
            hs += [sorted(one)[len(one) // 2]] if one else []
    return max(hs) if hs else 0


def state(pre):
    for d, w in (("packs\\pst-encounters-hd-creatures\\pst_forever\\assets\\hires\\sprites", "ported"), ("stash\\pst-encounters-hd-sprites", "HD only")):
        if any(f.startswith(pre) for f in os.listdir(os.path.join(ASSETS, d))):
            return w
    return "-"


def ini(g, aid):
    t = game(g).text("%04X" % int(aid, 16), "INI") if aid.startswith("0x") else ""
    return dict(m.groups() for m in re.finditer(r"(?m)^(\w+)=([^\r\n]*)", t or ""))


def cmd_list(rx="."):
    tno = height("pstee_clean", "DSTDNOFB")
    print(f"Nameless One: {tno} px")
    print("prefix\tgame\tid\tname\theight\tclass\tweapon layers (attacks)\tcast\tellipse\tspace\tstate")
    for pre, r in sorted(bodies().items(), key=lambda x: x[1]["card"]):
        if not re.search(rx, pre + " " + r["card"], re.I):
            continue
        g, k = r["game"], ini(r["game"], r["animation_id"])
        lay = layers(g, pre)
        txt = " ".join(f"{c}({'/'.join(a for a in v if a[0] == 'A' or a[0] == 'G')}{'+cast' if 'CA' in v else ''})" for c, v in sorted(lay.items())) or "-"
        cast = "yes" if real(g, pre + "CA") or (r["ini_class"] != "monster_icewind" and real(g, pre + "G25")) else "no"
        print(f"{pre}\t{g[:3]}\t{r['animation_id']}\t{r['card']}\t{body_height(g, pre) / max(1, tno):.2f}\t{r['ini_class'][8:] or 'monster'}"
              f"\t{txt}\t{cast}\t{k.get('ellipse')}\t{k.get('personal_space')}\t{state(pre)}")


def items(g):
    for n, _ in game(g).names("ITM"):
        d = game(g).read(n, "ITM")
        if d and len(d) > 0x72 and d[:3] == b"ITM":
            yield n, struct.unpack_from("<H", d, 0x1C)[0], d[0x22:0x24].replace(b"\0", b"").decode("latin1").strip()


def cmd_codes():
    for g in ("pstee_clean", "bg2ee", "iwdee"):
        c = collections.defaultdict(collections.Counter)
        for n, t, code in items(g):
            if t in ITEM_TYPES:
                c[ITEM_TYPES[t]][code or "(none)"] += 1
        print(g, *(f"\n  {k:12} " + " ".join(f"{a}:{b}" for a, b in v.most_common(8)) for k, v in sorted(c.items())))


def cmd_users():
    ids = collections.defaultdict(list)
    for pre, r in bodies().items():
        if r["animation_id"].startswith("0x"):
            ids[int(r["animation_id"], 16)].append(pre)
    for g in ("bg2ee", "iwdee"):
        code = {n: (t, c) for n, t, c in items(g)}
        got, cres = collections.defaultdict(collections.Counter), collections.Counter()
        for n, _ in game(g).names("CRE"):
            d = game(g).read(n, "CRE")
            if not d or d[:8] != b"CRE V1.0":
                continue
            aid = struct.unpack_from("<I", d, 0x28)[0]
            if aid not in ids:
                continue
            so, io, ni = struct.unpack_from("<3I", d, 0x2B8)
            cres[aid] += 1
            for s in list(range(9, 13)):  # weapon slots 1-4
                i = struct.unpack_from("<H", d, so + s * 2)[0]
                if i < ni:
                    it = d[io + i * 20:io + i * 20 + 8].split(b"\0")[0].decode("latin1").upper()
                    t, c = code.get(it, (0, ""))
                    got[aid][f"{ITEM_TYPES.get(t, 'other')}[{c}]"] += 1
        for aid, v in sorted(got.items()):
            print(g[:3], hex(aid), "/".join(ids[aid]), f"{cres[aid]} creatures:", ", ".join(f"{a} {b}" for a, b in v.most_common(9)))


def cmd_sheet(out, *pres):
    from PIL import Image, ImageDraw
    B, rows = bodies(), []

    def draw(parts, scale=2):
        parts = [(b, i) for b, i in parts if b and i is not None and i < len(b.fr)]
        if not parts:
            return None
        x0 = max(b.fr[i][2] for b, i in parts); y0 = max(b.fr[i][3] for b, i in parts)
        x1 = max(b.fr[i][0] - b.fr[i][2] for b, i in parts); y1 = max(b.fr[i][1] - b.fr[i][3] for b, i in parts)
        im = Image.new("RGB", (x0 + x1, y0 + y1), (118, 104, 88))
        for b, i in parts:
            w, h, cx, cy, _ = b.fr[i]
            px = b.pixels(i)
            for k, v in enumerate(px):
                if v > 1 and 0 <= x0 - cx + k % w < im.width and 0 <= y0 - cy + k // w < im.height:
                    im.putpixel((x0 - cx + k % w, y0 - cy + k // w), b.pal[v])
        return im.resize((im.width * scale, im.height * scale), 0)

    def at(b, cyc, f):
        c = b.cycles[cyc] if b and cyc < len(b.cycles) else []
        return c[int(f * (len(c) - 1))] if c else None
    for pre in pres:
        r = B[pre.upper()]; g = r["game"]; pre = pre.upper()
        cells = []
        if r["ini_class"] == "monster_icewind":
            sd = bam(g, pre + "SD") or bam(g, pre + "SC")
            cells.append(("stand", draw([(sd, at(sd, 1, 0))])))
            ca = bam(g, pre + "CA")
            if real(g, pre + "CA"):
                cells.append(("cast", draw([(ca, at(ca, 1, .6))])))
            for c, acts in sorted(layers(g, pre).items()):
                for a in [a for a in ("SC", "A1", "A2", "A3", "A4") if a in acts]:
                    b, o = bam(g, pre + a), bam(g, pre + c + a)
                    if b and o:
                        cells.append((f"{c} {a}", draw([(b, at(b, 1, .45)), (o, at(o, 1, .45))])))
        else:
            b1, b2 = bam(g, pre + "G1"), bam(g, pre + "G2")
            cells.append(("G1", draw([(b1, at(b1, 10, 0) if b1 and len(b1.cycles) > 10 else at(b1, 0, 0))])))
            for c in sorted(layers(g, pre)):
                for G, b in (("G1", b1), ("G2", b2)):
                    o = bam(g, pre + G + c)
                    if o:
                        for cyc in (1, 10, 19):
                            if at(o, cyc, .45) is not None and o.fr[at(o, cyc, .45)][0] > 4:
                                cells.append((f"{c} {G}.{cyc}", draw([(b, at(b, cyc, .45)), (o, at(o, cyc, .45))])))
        rows.append((f"{pre} {r['card']}", [c for c in cells if c[1]]))
    W = max(sum(im.width + 8 for _, im in c) for _, c in rows) + 8
    H = sum(max(im.height for _, im in c) + 34 for _, c in rows)
    sheet, y = Image.new("RGB", (max(W, 300), H), (30, 26, 24)), 0
    d = ImageDraw.Draw(sheet)
    for name, cells in rows:
        d.text((6, y + 2), name, fill=(255, 220, 160)); x, h = 8, max(im.height for _, im in cells)
        for t, im in cells:
            d.text((x, y + 15), t, fill=(200, 200, 200)); sheet.paste(im, (x, y + 28)); x += im.width + 8
        y += h + 34
    if sheet.width > 2400:
        sheet = sheet.resize((2400, sheet.height * 2400 // sheet.width))
    sheet.save(out); print(out, sheet.size)


if __name__ == "__main__":
    a = sys.argv[1:]
    if not a or a[0] not in ("list", "codes", "users", "sheet"):
        sys.exit(__doc__)
    globals()["cmd_" + a[0]](*a[1:])
