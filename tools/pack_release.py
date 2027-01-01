# SPDX-License-Identifier: GPL-2.0-or-later
"""Makes the zips of a release and says where each one goes. Double-click pack_release.bat for the window, or:

  python -I tools/pack_release.py --version v0.1.8 [--only mod,lighting,..] [--no-build] [--out DIR]
  python -I tools/pack_release.py --check-install [--move-to DIR]     what in the game's pst_forever folder no zip brings

Zips land in build\\package\\<version>, with UPLOAD.txt. The layout is the game folder's, so players unzip next to Torment.exe.
The art and lighting files come from the installed game, the HD areas from D:\\hires\\work (what batch.py built and checked).
Files that are not zstd yet are repacked first (tools/packing.py), and every zip is read back before it counts as done.
"""
import argparse, glob, json, os, queue, re, shutil, subprocess, sys, threading, zipfile

TOOLS = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(TOOLS)
sys.path += [TOOLS, os.path.join(TOOLS, "hires")]
import package  # noqa: E402  (tools/hires)
import packing  # noqa: E402

WORK = r"D:\hires\work"
NEXUS = "https://www.nexusmods.com/planescapetormentenhancededition/mods/27"
HEAD = """{title} for PST Forever {version}
Planescape: Torment: Enhanced Edition (GOG 3.2.2.0, 64-bit)

{what}

You need PST Forever {version} or newer. Older versions can't read these files.

Install: put PST Forever in first, then unzip this into the game folder, the one with Torment.exe
(e.g. C:\\GOG Games\\Planescape Torment - Enhanced Edition). Let it overwrite older files.
Turn off: set {off} in pst_forever\\pst_forever.ini, or use pst_forever_config.exe.
Remove: delete {remove}. Your saves work with or without it.
"""
AI = "\nThe art is the game's own, upscaled with an AI model (SeedVR2).\n"


def files_in(folder, prefix, exts):
  """{name in the zip: path}"""
  out = {}
  for d, _, fs in os.walk(folder):
    for f in fs:
      if f.lower().endswith(exts):
        p = os.path.join(d, f)
        out[prefix + os.path.relpath(p, folder).replace("\\", "/")] = p
  return out


def lighting(game):
  a = os.path.join(game, "pst_forever", "assets")
  out = {}
  for d in sorted(glob.glob(os.path.join(a, "lighting", "*", "lights.txt"))):
    wed = os.path.basename(os.path.dirname(d))
    for f in ("lights.txt", "height.bin", "normal.bin", "ao.bin"):
      out[f"pst_forever/assets/lighting/{wed}/{f}"] = os.path.join(a, "lighting", wed, f)
  out.update(files_in(os.path.join(a, "sprites", "depth"), "pst_forever/assets/sprites/depth/", (".dep",)))
  lost = sorted(n for n in package.hero_art() if n[0] == "D" and f"pst_forever/assets/sprites/depth/{n}.DEP" not in out)
  if lost: raise RuntimeError(f"lighting: {len(lost)} sprites of the character maker's heroes have no depth file, so no shadow: {lost[:6]}")
  for f in ("vfxauto.tsv", "vfxemit.txt"):  # which spell effects glow (tools/vfxscan.py)
    out["pst_forever/assets/vfx/" + f] = os.path.join(a, "vfx", f)
  return out


def areas(game):
  out = {}
  for f in sorted(glob.glob(os.path.join(WORK, "*", "done.json"))):
    for x in json.load(open(f))["files"]:
      k = "pst_forever/assets/hires/" + x.upper()
      if k in out: raise SystemExit(f"{x} is in two areas")
      out[k] = os.path.join(os.path.dirname(f), "build", x)
  return out


def hires(game, *kinds):
  h = os.path.join(game, "pst_forever", "assets", "hires")
  out = {}
  for k in kinds: out.update(files_in(os.path.join(h, k), f"pst_forever/assets/hires/{k}/", (".hds", ".hdm")))
  return out


def creatures(game):
  out = hires(game, "sprites")
  have = {os.path.splitext(os.path.basename(k))[0].upper() for k in out}
  lost = sorted(n for n in package.hero_art() if n[0] == "D" and n not in have)
  if lost: raise RuntimeError(f"HD creatures: {len(lost)} sprites of the character maker's heroes are not built: {lost[:6]}")
  return out


def portraits(game):
  got = package.portrait_files(os.path.join(game, "pst_forever", "assets", "hires", "portraits"))
  return {"pst_forever/assets/hires/portraits/" + k: v for k, v in got.items()}


# key: title, file name part, least number of files, files, what it is, how to turn it off, what to delete
PACKS = {
  "lighting": ("Dynamic lighting", "lighting", 2280, lighting,
               "The lights, height and shadow maps of all 123 areas and the depth of every creature.\nLighting turns on by itself once these are in.",
               "enabled=0 under [lighting]", "pst_forever\\assets\\lighting and pst_forever\\assets\\sprites\\depth"),
  "areas": ("HD areas", "hd-areas", 2800, areas, "All 123 area backgrounds at four times the resolution, doors included.",
            "areas=0 under [hires]", "the .TIS and .PVRZ files in pst_forever\\assets\\hires"),
  "creatures": ("HD creatures", "hd-creatures", 1800, creatures,
                "Everyone you meet, from the Nameless One to the Lady of Pain, at four times the resolution.",
                "sprites=0 under [hires]", "pst_forever\\assets\\hires\\sprites"),
  "effects": ("HD spell effects and area animations", "hd-effects", 600, lambda g: hires(g, "effects", "anims"),
              "Spells, and the candles, portals and machines in the areas, at four times the resolution.",
              "effects=0 and animations=0 under [hires]", "pst_forever\\assets\\hires\\effects and pst_forever\\assets\\hires\\anims"),
  "portraits": ("HD portraits", "hd-portraits", 470, portraits,
                "The portraits on the character sheet, the paperdolls and the animated faces on the bottom bar.",
                "portraits=0 under [hires]", "pst_forever\\assets\\hires\\portraits"),
}
ALL = ["mod", *PACKS]


def top_version():
  for l in open(os.path.join(ROOT, "CHANGELOG.md"), encoding="utf-8"):
    m = re.match(r"^## (v\d+\.\d+\.\d+(?:\.\d+)?)\b", l)
    if m: return m.group(1)
  return "v0.0.0"


def run_ps(args, log):
  p = subprocess.Popen(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", *args], cwd=ROOT, text=True, encoding="utf-8",
                       errors="replace", stdout=subprocess.PIPE, stderr=subprocess.STDOUT, creationflags=0x08000000)
  for l in p.stdout: log("  " + l.rstrip())
  if p.wait(): raise RuntimeError(f"{os.path.basename(args[0])} failed (exit {p.returncode})")


def make_mod(version, out, build, log):
  if build:
    log("Building the mod and running its tests...")
    run_ps([os.path.join(TOOLS, "check.ps1")], log)
  tmp = os.path.join(out, "_stage")
  run_ps([os.path.join(TOOLS, "package.ps1"), "-Version", version, "-Out", tmp], log)
  dst = os.path.join(out, f"pst_forever-{version}.zip")
  os.replace(os.path.join(tmp, f"pst_forever-{version}.zip"), dst)
  shutil.rmtree(tmp)
  return dst


def make_pack(key, version, out, game, log):
  title, part, least, find, what, off, remove = PACKS[key]
  log(f"{title}: collecting files...")
  files = find(game)
  missing = [p for p in files.values() if not os.path.isfile(p)]
  if missing or len(files) < least: raise RuntimeError(f"{title}: {len(files)} files (want {least} or more), missing {missing[:3]}")
  old = [p for p in files.values() if packing.ours(p) and not packing.is_packed(p)]
  if old:
    log(f"  {len(old)} files are not zstd yet, repacking them (can take minutes)")
    for i, p in enumerate(old, 1):
      packing.repack_file(p)
      if i % 50 == 0: log(f"  {i}/{len(old)}")
  text = HEAD.format(title=title, version=version, what=what, off=off, remove=remove) + ("" if key == "lighting" else AI)
  dst = os.path.join(out, f"pst_forever-{part}-{version}.zip")
  log(f"  writing {os.path.basename(dst)} ({sum(map(os.path.getsize, files.values())) / 1e9:.2f} GB, {len(files)} files)")
  package.write_zip(dst, f"pst_forever/README_{part}.txt", text, "", files)
  return dst


def upload_text(version, out):
  rows = []
  for k in ALL:
    f = f"pst_forever-{version}.zip" if k == "mod" else f"pst_forever-{PACKS[k][1]}-{version}.zip"
    p = os.path.join(out, f)
    if os.path.exists(p): rows.append((k, f, os.path.getsize(p), "Main file" if k == "mod" else "Optional file", "PST Forever" if k == "mod" else PACKS[k][0]))
  w = max((len(r[1]) for r in rows), default=0)
  unpacked = 0
  for _, f, *_x in rows:
    with zipfile.ZipFile(os.path.join(out, f)) as z: unpacked += sum(i.file_size for i in z.infolist())
  t = f"Upload for {version}\n\nNexus Mods ({NEXUS})\n"
  t += "".join(f"  {f:{w}s}  {n / 1e6:7.0f} MB  {kind}: {title}\n" for _, f, n, kind, title in rows)
  t += f"  Together {sum(r[2] for r in rows) / 1e9:.2f} GB to download, {unpacked / 1e9:.2f} GB installed.\n"
  t += "  Archive the older optional files there: this version replaces them.\n"
  t += f"\nGitHub\n  Nothing by hand. Pushing the tag {version} builds the mod zip and makes the release.\n"
  return t


def pack(keys, version, out, game, build, log):
  if not re.fullmatch(r"v\d+\.\d+\.\d+(?:\.\d+)?", version): raise RuntimeError(f"The version must look like v0.1.8 or v0.1.8.1, not '{version}'.")
  os.makedirs(out, exist_ok=True)
  for k in keys:
    p = make_mod(version, out, build, log) if k == "mod" else make_pack(k, version, out, game, log)
    log(f"Done: {os.path.basename(p)}, {os.path.getsize(p) / 1e6:.0f} MB")
  t = upload_text(version, out)
  with open(os.path.join(out, "UPLOAD.txt"), "w", encoding="utf-8") as f: f.write(t)
  log("\n" + t)


def leftovers(out, game):
  """Files in <game>\\pst_forever that none of the zips in `out` brings. The settings file is the player's own."""
  want = {"pst_forever/pst_forever.ini"}
  zips = glob.glob(os.path.join(out, "*.zip"))
  if len(zips) != len(ALL): raise SystemExit(f"{out}: {len(zips)} zips, want all {len(ALL)} (pack them first)")
  for z in zips: want |= {n.lower() for n in zipfile.ZipFile(z).namelist()}
  return {k: p for k, p in files_in(os.path.join(game, "pst_forever"), "pst_forever/", ("",)).items() if k.lower() not in want}


def check_install(out, game, move_to):
  extra, sizes = leftovers(out, game), {}
  for k, p in extra.items():
    d = k.rsplit("/", 1)[0]
    n, b = sizes.get(d, (0, 0))
    sizes[d] = n + 1, b + os.path.getsize(p)
  for d, (n, b) in sorted(sizes.items()): print(f"{d}: {n} files, {b / 1e6:.0f} MB, in no zip")
  if move_to:
    for k, p in extra.items():
      dst = os.path.join(move_to, *k.split("/"))
      if os.path.exists(dst): raise SystemExit(f"{dst} is there already")
      os.makedirs(os.path.dirname(dst), exist_ok=True)
      shutil.move(p, dst)
    print(f"moved {len(extra)} files to {move_to}")
  total = sum(os.path.getsize(p) for p in files_in(os.path.join(game, "pst_forever"), "", ("",)).values())
  print(f"install: {len(extra)} files in no zip; pst_forever folder now {total / 1e9:.2f} GB")


def window():
  import tkinter as tk
  from tkinter import ttk, messagebox
  root = tk.Tk()
  root.title("PST Forever: pack a release")
  q, busy = queue.Queue(), []
  frame = ttk.Frame(root, padding=12)
  frame.pack(fill="both", expand=True)
  top = ttk.Frame(frame)
  top.pack(fill="x")
  ttk.Label(top, text="Version").pack(side="left")
  version = tk.StringVar(value=top_version())
  ttk.Entry(top, textvariable=version, width=10).pack(side="left", padx=6)
  build = tk.BooleanVar(value=True)
  ttk.Checkbutton(top, text="Build and test the mod first", variable=build).pack(side="left", padx=12)
  box = ttk.LabelFrame(frame, text="Zips to make", padding=8)
  box.pack(fill="x", pady=10)
  on = {}
  for i, k in enumerate(ALL):
    on[k] = tk.BooleanVar(value=True)
    ttk.Checkbutton(box, text="The mod" if k == "mod" else PACKS[k][0], variable=on[k]).grid(row=i // 2, column=i % 2, sticky="w", padx=8, pady=2)
  row = ttk.Frame(frame)
  row.pack(fill="x")
  text = tk.Text(frame, width=110, height=26, font=("Consolas", 9), state="disabled")

  def out(): return os.path.join(ROOT, "build", "package", version.get().strip())

  def work(keys, v, o, b):
    try:
      pack(keys, v, o, packing.GAME, b, q.put)
      q.put(None)
    except BaseException as e:  # SystemExit too: the window must hear of it
      q.put(f"\nFAILED: {e}")
      q.put(None)

  def start():
    keys = [k for k in ALL if on[k].get()]
    if not keys: return messagebox.showinfo("Pack", "Tick at least one zip.")
    go["state"] = "disabled"
    busy.append(1)
    bar.start(12)
    threading.Thread(target=work, args=(keys, version.get().strip(), out(), build.get()), daemon=True).start()

  def show():
    os.makedirs(out(), exist_ok=True)
    os.startfile(out())

  def poll():
    while not q.empty():
      m = q.get()
      if m is None:
        busy.clear()
        bar.stop()
        go["state"] = "normal"
        continue
      text["state"] = "normal"
      text.insert("end", m + "\n")
      text.see("end")
      text["state"] = "disabled"
    root.after(100, poll)

  def close():
    if not busy or messagebox.askyesno("Pack", "Still packing. Stop and close?"): root.destroy()

  go = ttk.Button(row, text="Make the zips", command=start)
  go.pack(side="left")
  ttk.Button(row, text="Open the folder", command=show).pack(side="left", padx=8)
  bar = ttk.Progressbar(row, mode="indeterminate")
  bar.pack(side="left", fill="x", expand=True)
  text.pack(fill="both", expand=True, pady=(10, 0))
  root.protocol("WM_DELETE_WINDOW", close)
  poll()
  return root


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("--version")
  ap.add_argument("--only", default=",".join(ALL))
  ap.add_argument("--no-build", action="store_true")
  ap.add_argument("--out")
  ap.add_argument("--game", default=packing.GAME)
  ap.add_argument("--check-install", action="store_true")
  ap.add_argument("--move-to")
  a = ap.parse_args()
  if not a.version and not a.check_install:
    window().mainloop()
    return 0
  v = a.version or top_version()
  out = a.out or os.path.join(ROOT, "build", "package", v)
  if a.check_install: check_install(out, a.game, a.move_to)
  else:
    keys = a.only.split(",")
    if set(keys) - set(ALL): raise SystemExit(f"--only takes {','.join(ALL)}")
    pack(keys, v, out, a.game, not a.no_build, lambda m: print(m, flush=True))
  return 0


if __name__ == "__main__":
  sys.exit(main())
