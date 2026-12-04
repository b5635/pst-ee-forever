# SPDX-License-Identifier: GPL-2.0-or-later
"""Upscale an area's x1 master with SeedVR2 through a running ComfyUI (default http://127.0.0.1:8188).

  python -I tools/hires/upscale.py IN-x1.png OUT-x4.png [--grid COLS ROWS] [--model 7b|3b] [--scale 4]

Recipe (BG2 HD Visual Project, docs/DECISIONS.md, maps): SeedVR2 INT8, LAB colour correction, euler/simple,
one step, cfg 1, denoise 1, VAE fp16 tiled 512/128, lanczos pre-resize, fixed seed. Big maps are cut into a
grid on 64 px tile boundaries with 128 px (x1) of overlap per inner side; after inference the overlap is
cut off (no blend) and the pieces are put side by side. Each run writes OUT.json (settings, timings, GPU).
"""
import argparse, http.client, json, os, subprocess, sys, threading, time, urllib.error, urllib.parse, urllib.request, uuid

from PIL import Image

Image.MAX_IMAGE_PIXELS = None
SEED = 959948902156062
MARGIN = 128
RECIPE = "euler/simple 1 step cfg 1 denoise 1, LAB, VAE tiled 512/128, lanczos"
MODELS = {"7b": "seedvr2_7b_int8_convrot.safetensors", "3b": "seedvr2_3b_int8_convrot.safetensors"}


def true_colours(up, x1, sigma=2.0):
  """The upscale with the original's colours: what differs once both are blurred over a few x1 pixels is added back. The LAB correction
  matches a whole picture's colours, so a small strong one (a cyan crystal on a brown map) came out washed out. uint8 RGB arrays, x4 and x1."""
  import numpy as np
  from scipy import ndimage as ndi
  h, w = x1.shape[:2]
  k = up.shape[0] // h
  g = lambda v: ndi.gaussian_filter(v, (sigma, sigma, 0))
  d = g(x1.astype(np.float32)) - g(up.reshape(h, k, w, k, 3).mean((1, 3), dtype=np.float32))
  big = np.stack([np.asarray(Image.fromarray(d[..., c]).resize((w * k, h * k), Image.BILINEAR)) for c in range(3)], -1)
  return np.clip(np.round(up + big), 0, 255).astype(np.uint8)


def prompt(image_name, model, scale, prefix):
  return {
    "1": {"class_type": "LoadImage", "inputs": {"image": image_name}},
    "2": {"class_type": "JoinImageWithAlpha", "inputs": {"image": ["1", 0], "alpha": ["1", 1]}},
    "3": {"class_type": "ResizeImageMaskNode", "inputs": {"resize_type": "scale by multiplier",
          "resize_type.multiplier": scale, "scale_method": "lanczos", "input": ["2", 0]}},
    "4": {"class_type": "SeedVR2Preprocess", "inputs": {"resized_images": ["3", 0]}},
    "5": {"class_type": "VAELoader", "inputs": {"vae_name": "seedvr2_ema_vae_fp16.safetensors"}},
    "6": {"class_type": "UNETLoader", "inputs": {"unet_name": MODELS[model], "weight_dtype": "default"}},
    "7": {"class_type": "VAEEncodeTiled", "inputs": {"tile_size": 512, "overlap": 128, "temporal_size": 4096,
          "temporal_overlap": 8, "pixels": ["4", 0], "vae": ["5", 0]}},
    "8": {"class_type": "SeedVR2Conditioning", "inputs": {"model": ["6", 0], "vae_conditioning": ["7", 0]}},
    "9": {"class_type": "KSampler", "inputs": {"seed": SEED, "steps": 1, "cfg": 1, "sampler_name": "euler",
          "scheduler": "simple", "denoise": 1, "model": ["6", 0], "positive": ["8", 0], "negative": ["8", 1],
          "latent_image": ["7", 0]}},
    "10": {"class_type": "VAEDecodeTiled", "inputs": {"tile_size": 512, "overlap": 128, "temporal_size": 4096,
           "temporal_overlap": 8, "samples": ["9", 0], "vae": ["5", 0]}},
    "11": {"class_type": "SeedVR2PostProcessing", "inputs": {"color_correction_method": "lab",
           "images": ["10", 0], "original_resized_images": ["3", 0]}},
    "12": {"class_type": "SaveImage", "inputs": {"filename_prefix": prefix, "images": ["11", 0]}},
  }


HERE = os.path.dirname(os.path.abspath(__file__))
LOCAL_ROOT = r"D:\hires"
LOCAL_ARGS = "--listen 127.0.0.1 --port 8188 --disable-auto-launch --cuda-device 0"


def host_root(server):
  """The folder of a server's ComfyUI: this PC's own, or the helper's share."""
  host = urllib.parse.urlsplit(server).hostname
  return LOCAL_ROOT if host in ("127.0.0.1", "localhost") else rf"\\{host}\helper"


class KeepAlive(threading.Thread):
  """Asks comfy_host.ps1 on the server's PC for ComfyUI as long as this script runs (a new number in comfy.want): it starts
  it and restarts it after a crash. On this PC the watcher itself is started too; on a helper it runs since its
  install_comfy_host.cmd was double-clicked once."""

  def __init__(self, server):
    super().__init__(daemon=True)
    self.root = host_root(server)
    self.local = self.root == LOCAL_ROOT

  def ask(self):
    with open(os.path.join(self.root, "comfy.want"), "w") as f: f.write(f"{time.time():.0f} {os.getpid()}")
    if not self.local: return
    args = os.path.join(self.root, "comfy.args")
    if not os.path.exists(args):
      with open(args, "w") as f: f.write(LOCAL_ARGS)
    subprocess.Popen(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", os.path.join(HERE, "comfy_host.ps1"),
                      "-Root", self.root, "-ExitWhenIdle"], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                     stderr=subprocess.DEVNULL, creationflags=0x08000000 | 0x00000200)  # no window; a second one ends at once

  def run(self):
    n = 0
    while True:
      try:
        if n % 4 == 0 or not self.local: self.ask()
      except OSError: pass  # the PC is off or asleep: the next round asks again
      n += 1
      time.sleep(30)


def lost_server(ex):
  """The server went away (off, asleep, restarting), as opposed to a job it refused."""
  return isinstance(ex, (urllib.error.URLError, http.client.HTTPException, ConnectionError, TimeoutError)) and \
      not isinstance(ex, urllib.error.HTTPError)


def wait_for(comfy, log):
  said = False
  while True:
    try:
      return comfy.get("/system_stats")
    except Exception as ex:
      if not lost_server(ex): raise
      if not said: log(f"batch: {comfy.server} does not answer, waiting for it")
      said = True
      time.sleep(10)


_alive = {}


QUIET = 400  # s a server may not answer while it has a job of ours (comfy_host.ps1 restarts a hung one after 180)


class Comfy:
  def __init__(self, server):
    self.server = server.rstrip("/")
    if self.server not in _alive:
      _alive[self.server] = KeepAlive(self.server)
      _alive[self.server].start()
    self.client = uuid.uuid4().hex

  def get(self, path):
    with urllib.request.urlopen(self.server + path, timeout=60) as r:
      return json.loads(r.read())

  def upload(self, path):
    boundary = uuid.uuid4().hex
    data = open(path, "rb").read()
    name = os.path.basename(path)
    body = (f"--{boundary}\r\nContent-Disposition: form-data; name=\"overwrite\"\r\n\r\ntrue\r\n"
            f"--{boundary}\r\nContent-Disposition: form-data; name=\"image\"; filename=\"{name}\"\r\n"
            f"Content-Type: image/png\r\n\r\n").encode() + data + f"\r\n--{boundary}--\r\n".encode()
    req = urllib.request.Request(self.server + "/upload/image", data=body,
                                 headers={"Content-Type": f"multipart/form-data; boundary={boundary}"})
    with urllib.request.urlopen(req, timeout=300) as r:
      return json.loads(r.read())["name"]

  def run(self, p, timeout=7200):
    # Our own id: a ComfyUI that is busy loading a model can take longer than any timeout to answer, yet has the job. Sent again, the
    # old one would still be worked through, the queue grows and nothing gets done any more (2026-12-03, the 8 GB PC).
    pid = str(uuid.uuid4())
    req = urllib.request.Request(self.server + "/prompt", data=json.dumps({"prompt": p, "client_id": self.client, "prompt_id": pid}).encode(),
                                 headers={"Content-Type": "application/json"})
    try:
      with urllib.request.urlopen(req, timeout=60) as r: res = json.loads(r.read())
      if res.get("node_errors"): raise RuntimeError(json.dumps(res))
      pid = res.get("prompt_id", pid)
    except TimeoutError: pass
    end, gone, quiet = time.time() + timeout, 0, None
    while time.time() < end:
      try:
        h = self.get(f"/history/{pid}")
        q = self.get("/queue") if pid not in h else None
        quiet = None
      except OSError as e:  # no answer (urllib's errors too): the job is still there unless the server stays away
        quiet = quiet or time.time()
        if time.time() - quiet > QUIET: raise
        time.sleep(5)
        continue
      if pid in h:
        st = h[pid].get("status", {})
        if st.get("status_str") != "success": raise RuntimeError(json.dumps(st)[:2000])
        return h[pid]
      # a ComfyUI that was restarted knows nothing of the job (twice, so a job just leaving the queue is not taken for it)
      gone = 0 if any(j[1] == pid for k in ("queue_running", "queue_pending") for j in q[k]) else gone + 1
      if gone > 2: raise ConnectionResetError(f"{self.server} was restarted, job {pid} is lost")
      time.sleep(2)
    raise TimeoutError(pid)

  def forget(self, images, inputs):
    """Deletes a finished job's pictures from the server's folders (90,000 frames would fill its disk)."""
    root = os.path.join(host_root(self.server), "ComfyUI")
    for f in [os.path.join(root, i.get("type", "output"), i.get("subfolder", ""), i["filename"]) for i in images] + \
        [os.path.join(root, "input", n) for n in inputs]:
      try: os.remove(f)
      except OSError: pass

  def download(self, info, dest):
    q = urllib.parse.urlencode({"filename": info["filename"], "subfolder": info.get("subfolder", ""),
                                "type": info.get("type", "output")})
    with urllib.request.urlopen(f"{self.server}/view?{q}", timeout=600) as r, open(dest, "wb") as f:
      f.write(r.read())


def bounds(length, n):
  if length % 64: raise SystemExit(f"{length} px is not a multiple of 64")
  tiles, rem = divmod(length // 64, n)
  out = [0]
  for i in range(n): out.append(out[-1] + (tiles + (1 if i < rem else 0)) * 64)
  return out


def upscale_image(src, work, comfy, grid=(1, 1), model="7b", scale=4, tag="piece", log=print):
  """src (RGB PIL image, sides multiples of 64) -> upscaled image; pieces cached as PNGs in work.
  A piece that is all black (outside the map) is not sent: its result is black."""
  w, h = src.size
  xs, ys = bounds(w, grid[0]), bounds(h, grid[1])
  os.makedirs(work, exist_ok=True)
  out = Image.new("RGB", (w * scale, h * scale))
  pieces, k = [], -1
  for r in range(grid[1]):
    for c in range(grid[0]):
      k += 1
      x0, x1, y0, y1 = xs[c], xs[c + 1], ys[r], ys[r + 1]
      box = (max(0, x0 - MARGIN), max(0, y0 - MARGIN), min(w, x1 + MARGIN), min(h, y1 + MARGIN))
      crop = src.crop(box)
      if max(hi for _lo, hi in crop.getextrema()) == 0:
        pieces.append({"index": k, "box_x1": box, "black": True})
        continue
      done = os.path.join(work, f"{tag}{k}-x{scale}.png")
      t0 = time.time()
      if not os.path.exists(done):
        piece = os.path.join(work, f"{tag}{k}-x1.png")
        crop.save(piece)
        name = comfy.upload(piece)
        hist = comfy.run(prompt(name, model, scale, f"pstf_hires/{tag}{k}"))
        imgs = [i for o in hist["outputs"].values() for i in o.get("images", [])]
        comfy.download(imgs[0], done + ".part")
        os.replace(done + ".part", done)
      secs = time.time() - t0
      up = Image.open(done).convert("RGB")
      want = ((box[2] - box[0]) * scale, (box[3] - box[1]) * scale)
      if up.size != want: raise RuntimeError(f"piece {k}: {up.size}, expected {want}")
      cx, cy = (x0 - box[0]) * scale, (y0 - box[1]) * scale
      out.paste(up.crop((cx, cy, cx + (x1 - x0) * scale, cy + (y1 - y0) * scale)), (x0 * scale, y0 * scale))
      pieces.append({"index": k, "box_x1": box, "seconds": round(secs, 1)})
      log(f"{tag}{k}: x1 box {box} in {secs:.0f} s")
  return out, pieces


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("src"); ap.add_argument("out")
  ap.add_argument("--grid", nargs=2, type=int, default=[1, 1], metavar=("COLS", "ROWS"))
  ap.add_argument("--model", default="7b", choices=MODELS)
  ap.add_argument("--scale", type=int, default=4)
  ap.add_argument("--server", default="http://127.0.0.1:8188")
  a = ap.parse_args()
  comfy = Comfy(a.server)
  stats = wait_for(comfy, lambda s: print(s, flush=True))
  out, pieces = upscale_image(Image.open(a.src).convert("RGB"), os.path.splitext(a.out)[0] + "-parts", comfy,
                              a.grid, a.model, a.scale, "part", lambda s: print(s, flush=True))
  out.save(a.out)
  json.dump({"src": a.src, "model": MODELS[a.model], "scale": a.scale, "grid": a.grid, "margin_x1": MARGIN,
             "seed": SEED, "recipe": RECIPE, "devices": stats.get("devices"), "pieces": pieces},
            open(os.path.splitext(a.out)[0] + ".json", "w"), indent=1)
  print(f"{a.out}: {out.size[0]}x{out.size[1]}")


if __name__ == "__main__":
  sys.exit(main())