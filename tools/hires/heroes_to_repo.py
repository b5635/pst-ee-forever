# SPDX-License-Identifier: GPL-2.0-or-later
"""Puts the HD files of the character maker's heroes into the asset repo's own packs: the sprites into packs/hd-creatures, the
portraits, paperdolls and faces into packs/hd-portraits, their depth files (shadows, lighting) into packs/lighting, so they come in the zips players already have (docs/HERO_ART.md, "HD").

  python -I tools/hires/heroes_to_repo.py [--repo E:\\pst-ee-forever-assets] [--dry-run]

Only the heroes' files are touched. sync_assets.ps1 takes a whole pack from the game folder instead, which is wrong when that has the
half-size (x2) creatures or the Encounters mod's in it. Stops when a file is missing or a sprite is not x4.
"""
import argparse, json, os, sys, time, zipfile, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path += [HERE, os.path.join(HERE, "..")]
import package as P  # noqa: E402
import packing  # noqa: E402

INSIDE = "pst_forever/assets/hires/"
DEPTH = "pst_forever/assets/sprites/depth/"


def hero_files(game):
  """{pack: {name in the zip: file}}"""
  base = os.path.join(game, *INSIDE.strip("/").split("/"))
  sprites = {n + ".HDS": os.path.join(base, "sprites", n + ".HDS") for n in P.hero_art() if n[0] == "D"}
  pictures = {f: os.path.join(base, "portraits", f) for f in (n + (".BAM" if n[:3] == "WMP" else ".MOS") for n in P.hero_pictures())}
  depth = {f[:-4] + ".DEP": os.path.join(game, *DEPTH.strip("/").split("/"), f[:-4] + ".DEP") for f in sprites}
  lost = sorted(f for f, p in {**sprites, **pictures, **depth}.items() if not os.path.exists(p))
  if lost: raise SystemExit(f"{len(lost)} files are not built yet: {lost[:6]}")
  pages = set().union(*(P.pages_of(open(p, "rb").read()) for p in pictures.values()))
  pictures.update({f: os.path.join(base, "portraits", f) for f in pages})
  lost = sorted(f for f in pages if not os.path.exists(pictures[f]))
  if lost: raise SystemExit(f"{len(lost)} pages are missing: {lost[:6]}")
  small = []
  for f, p in sprites.items():
    with open(p, "rb") as s: head = s.read(8)
    if head[:4] != b"HDS1" or head[6] != 4: small.append(f)
  if small: raise SystemExit(f"{len(small)} sprites are not x4: {sorted(small)[:6]}")
  return {"hd-creatures": {INSIDE + "sprites/" + f: p for f, p in sprites.items()},
          "hd-portraits": {INSIDE + "portraits/" + f: p for f, p in pictures.items()},
          "lighting": {DEPTH + f: p for f, p in depth.items()}}


def add(repo, pack, files, dry=False):
  """Copies the new and changed files and gives them rows in the pack's manifest. -> how many"""
  path = os.path.join(repo, "manifests", pack + ".json")
  man = json.load(open(path, encoding="utf-8"))
  rows, n = {e["n"]: e for e in man["entries"]}, 0
  for name, src in sorted(files.items()):
    b, to = open(src, "rb").read(), os.path.join(repo, "packs", pack, *name.split("/"))
    crc, old = zlib.crc32(b), rows.get(name)
    if old and old["crc"] == crc and old["s"] == len(b) and os.path.exists(to): continue
    n += 1
    if dry: continue
    os.makedirs(os.path.dirname(to), exist_ok=True)
    with open(to, "wb") as f: f.write(b)
    if open(to, "rb").read() != b: raise SystemExit(f"{to} was not written right")
    t = list(time.localtime(os.path.getmtime(src))[:6])
    way = zipfile.ZIP_STORED if name.upper().endswith(P.PACKED) else zipfile.ZIP_DEFLATED
    rows[name] = {"n": name, "c": way, "t": t[:5] + [t[5] // 2 * 2], "x": 0o666 << 16, "s": len(b), "crc": crc}
  if n and not dry:
    man["count"] = len(rows)
    head = "".join(f"  {json.dumps(k)}: {json.dumps(v)},\n" for k, v in man.items() if k != "entries")
    body = ",\n".join("    " + json.dumps(e, separators=(",", ":")) for e in rows.values())
    with open(path, "w", encoding="utf-8", newline="\n") as f: f.write("{\n" + head + '  "entries": [\n' + body + "\n  ]\n}\n")
  return n


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("--repo", default=r"E:\pst-ee-forever-assets")
  ap.add_argument("--dry-run", action="store_true")
  a = ap.parse_args()
  for pack, files in hero_files(packing.GAME).items():
    n = add(a.repo, pack, files, a.dry_run)
    print(f"{pack}: {len(files)} hero files ({sum(map(os.path.getsize, files.values())) / 1e6:.0f} MB), {n} {'to write' if a.dry_run else 'written'}")


if __name__ == "__main__": main()
