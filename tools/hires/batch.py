# SPDX-License-Identifier: GPL-2.0-or-later
"""Make HD (x4) versions of every area: extract, SeedVR2 upscale, doors, build, verify, install.

  python -I tools/hires/batch.py [--only AR0205,AR0400] [--model 7b] [--work D:\\hires\\work] [--no-install]
  python -I tools/hires/batch.py --status | --recolour
  python -I tools/hires/batch.py --server http://HOST:8188 [--largest-first] [--piece 640]   (one more GPU, run beside the first)

Needs ComfyUI running with the SeedVR2 models (D:\\hires). Resumable: every upscaled piece is cached as a PNG
and an area whose build verified is skipped (work/AREA/done.json). Areas go smallest first, so a stop still
leaves whole areas. Installed = the build copied into <game>\\pst_forever\\assets\\hires ([hires] areas=1).
Log: work/batch.log (one line per area and per piece).
"""
import argparse, glob, json, math, os, re, shutil, sys, time, urllib.error
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_area, ie, ieres, upscale, verify_area  # noqa: E402

Image.MAX_IMAGE_PIXELS = None
PIECE_X1 = 1024  # core piece side (x1 px): AR0205's 896x768 cores ran ~105 s each with 7B on a 16 GB 4060 Ti
DOOR_MARGIN = 2  # cells of context around a door region


def door_regions(a):
  """Bounding boxes (cells) of the connected groups of cells that have a secondary (door) tile."""
  w, h = a["w"], a["h"]
  todo = {i for i, s in enumerate(a["sec"]) if s is not None}
  boxes = []
  while todo:
    stack = [todo.pop()]
    xs, ys = [], []
    while stack:
      i = stack.pop()
      x, y = i % w, i // w
      xs.append(x); ys.append(y)
      for dx in (-1, 0, 1):
        for dy in (-1, 0, 1):
          j = (y + dy) * w + (x + dx)
          if 0 <= x + dx < w and 0 <= y + dy < h and j in todo:
            todo.remove(j); stack.append(j)
    boxes.append((max(0, min(xs) - DOOR_MARGIN), max(0, min(ys) - DOOR_MARGIN),
                  min(w, max(xs) + 1 + DOOR_MARGIN), min(h, max(ys) + 1 + DOOR_MARGIN)))
  return boxes


def grid_for(px_w, px_h, piece=PIECE_X1):
  return [max(1, math.ceil(px_w / piece)), max(1, math.ceil(px_h / piece))]


def cache_dir(work, kind, piece):
  """Cached pieces are named by their index in the grid, so each piece size needs a folder of its own."""
  return os.path.join(work, kind if piece == PIECE_X1 else f"{kind}{piece}")


def claim(work, server):
  """Several batches (one per GPU server) share the work folder: the first to create work/AREA/claim.txt does
  the area. A batch takes back its own server's claims (a restart). False = another server has it."""
  path = os.path.join(work, "claim.txt")
  os.makedirs(work, exist_ok=True)
  try:
    fd = os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
  except FileExistsError:
    return open(path).read().strip() == server
  os.write(fd, server.encode()); os.close(fd)
  return True


lost_server, wait_for = upscale.lost_server, upscale.wait_for


def run_area(area, work_root, comfy, model, install_dir, log, piece=PIECE_X1):
  work = os.path.join(work_root, area)
  done_file = os.path.join(work, "done.json")
  if os.path.exists(done_file):
    rec = json.load(open(done_file))
    if install_dir and not rec.get("installed"):
      install(area, work, install_dir, rec, done_file, log)
    return "skip"
  if not claim(work, comfy.server):
    return "taken"
  try:
    return build_one(area, work, done_file, comfy, model, install_dir, log, piece)
  finally:
    os.remove(os.path.join(work, "claim.txt"))


def true_colours(up, x1):
  """upscale.true_colours for a big picture, in strips."""
  up, x1 = np.asarray(up).copy(), np.asarray(x1)
  pad, out = 16, np.empty_like(up)
  for y in range(0, x1.shape[0], 512):
    a, b = max(0, y - pad), min(x1.shape[0], y + 512 + pad)
    e = min(x1.shape[0], y + 512)
    out[y * 4:e * 4] = upscale.true_colours(up[a * 4:b * 4], x1[a:b])[(y - a) * 4:(e - a) * 4]
  return Image.fromarray(out)


def recolour(area, work_root, install_dir):
  """A finished area again with the original's colours (no upscale: from the cached pieces)."""
  work = os.path.join(work_root, area)
  done_file = os.path.join(work, "done.json")
  rec = json.load(open(done_file))
  if rec.get("colours"): return f"{area}: has them"
  size = Image.open(os.path.join(work, f"{area}-x1.png")).size
  sides = [int(d[5:] or PIECE_X1) for d in os.listdir(work) if re.fullmatch(r"parts[0-9]*", d)]
  piece = next(p for p in sides if grid_for(*size, p) == rec["grid"])
  return f"{area}: {build_one(area, work, done_file, None, '7b', install_dir, lambda s: None, piece)}"


def build_one(area, work, done_file, comfy, model, install_dir, log, piece):
  t0 = time.time()
  img, a, _t = ie.render(area)
  x1 = img.convert("RGB")
  x1.save(os.path.join(work, f"{area}-x1.png"))
  grid = grid_for(*x1.size, piece)
  log(f"{area}: {x1.width}x{x1.height}, grid {grid[0]}x{grid[1]}, {sum(s is not None for s in a['sec'])} door cells")
  master, pieces = upscale.upscale_image(x1, cache_dir(work, "parts", piece), comfy, grid, model, 4, "p",
                                         lambda s: log(f"{area} {s}"))
  master = true_colours(master, x1)
  master_png = os.path.join(work, f"{area}-master-x4.png")
  master.save(master_png + ".tmp.png")
  os.replace(master_png + ".tmp.png", master_png)

  doors = []
  if any(s is not None for s in a["sec"]):
    sec = ie.render(area, secondary=True)[0].convert("RGB")
    for n, (cx0, cy0, cx1, cy1) in enumerate(door_regions(a)):
      crop = sec.crop((cx0 * 64, cy0 * 64, cx1 * 64, cy1 * 64))
      up, _ = upscale.upscale_image(crop, cache_dir(work, "doors", piece), comfy, grid_for(*crop.size, piece), model, 4,
                                    f"d{n}_", lambda s: log(f"{area} door {s}"))
      doors.append((true_colours(up, crop), cx0, cy0))

  build_dir = os.path.join(work, "build")
  build_area.build(area, master, build_dir, doors)
  if verify_area.main(area, master_png, build_dir) != 0:
    log(f"{area}: VERIFY FAILED, not installed")
    return "fail"
  rec = {"area": area, "model": upscale.MODELS[model], "recipe": upscale.RECIPE, "grid": grid,
         "pieces": pieces, "doors": len(doors), "seconds": round(time.time() - t0),
         "files": sorted(os.listdir(build_dir)), "installed": False, "colours": True}
  json.dump(rec, open(done_file, "w"), indent=1)
  log(f"{area}: built in {rec['seconds']} s ({len(rec['files'])} files)")
  if install_dir:
    install(area, work, install_dir, rec, done_file, log)
  return "ok"


def install(area, work, install_dir, rec, done_file, log):
  os.makedirs(install_dir, exist_ok=True)
  for f in rec["files"]:
    shutil.copy2(os.path.join(work, "build", f), os.path.join(install_dir, f))
  rec["installed"] = True
  json.dump(rec, open(done_file, "w"), indent=1)
  log(f"{area}: installed into {install_dir}")


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("--only", default="")
  ap.add_argument("--model", default="7b", choices=upscale.MODELS)
  ap.add_argument("--work", default=r"D:\hires\work")
  ap.add_argument("--server", default="http://127.0.0.1:8188")
  ap.add_argument("--no-install", action="store_true")
  ap.add_argument("--piece", type=int, default=PIECE_X1,
                  help="core piece side in x1 px, up to 256 more is sent (8 GB card: 640)")
  ap.add_argument("--status", action="store_true")
  ap.add_argument("--recolour", action="store_true", help="finished areas made before 2026-12-03: give them the original's colours (CPU only)")
  ap.add_argument("--largest-first", action="store_true", help="for a second GPU: start from the other end")
  a = ap.parse_args()

  ieres._key = ieres._key or ieres.load_key()
  areas = []
  for name in sorted(n for (n, e) in ieres._key if e == "WED"):
    ar = ie.area(name)
    areas.append((ar["w"] * ar["h"], name))
  areas.sort(reverse=a.largest_first)
  if a.only: areas = [x for x in areas if x[1] in a.only.upper().split(",")]
  if a.status:
    done = [n for _c, n in areas if os.path.exists(os.path.join(a.work, n, "done.json"))]
    cells = sum(c for c, n in areas)
    cells_done = sum(c for c, n in areas if n in done)
    print(f"{len(done)}/{len(areas)} areas done, {100 * cells_done / max(1, cells):.0f}% of the map area")
    return 0

  install_dir = None if a.no_install else os.path.join(ieres.GAME, "pst_forever", "assets", "hires")
  if a.recolour:
    with ProcessPoolExecutor(2) as ex:
      for f in [ex.submit(recolour, n, a.work, install_dir) for _, n in areas if os.path.exists(os.path.join(a.work, n, "done.json"))]:
        try: print(time.strftime("%H:%M:%S"), f.result(), flush=True)
        except Exception as e: print("FAILED", str(e)[-300:], flush=True)
    return 0
  logf = open(os.path.join(a.work, "batch.log"), "a", encoding="utf-8")

  def log(s):
    line = time.strftime("%Y-%m-%d %H:%M:%S ") + tag + s
    print(line, flush=True)
    logf.write(line + "\n"); logf.flush()

  comfy = upscale.Comfy(a.server)
  tag = "" if a.server == ap.get_default("server") else f"[{a.server.split('//')[-1]}] "
  log(f"batch: {len(areas)} areas, model {a.model}, GPU {wait_for(comfy, log)['devices'][0]['name']}")
  fails = []
  for i, (_c, name) in enumerate(areas):
    for attempt in range(5):
      try:
        r = run_area(name, a.work, comfy, a.model, install_dir, log, a.piece)
        break
      except Exception as ex:  # keep going: one bad area must not stop the night
        log(f"{name}: ERROR {type(ex).__name__}: {ex}")
        r = "fail"
        if not lost_server(ex): break
        wait_for(comfy, log)  # the claim is free meanwhile: another GPU may take the area
    if r == "fail": fails.append(name)
    if r == "taken": continue
    log(f"batch: {i + 1}/{len(areas)} {name} {r}")
  log(f"batch: finished, {len(fails)} failed {fails}")
  return 1 if fails else 0


if __name__ == "__main__":
  sys.exit(main())
