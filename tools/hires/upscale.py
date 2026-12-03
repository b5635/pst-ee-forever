# SPDX-License-Identifier: GPL-2.0-or-later
"""Upscale an area's x1 master with SeedVR2 through a running ComfyUI (default http://127.0.0.1:8188).

  python -I tools/hires/upscale.py IN-x1.png OUT-x4.png [--grid COLS ROWS] [--model 7b|3b] [--scale 4]

Recipe (BG2 HD Visual Project, docs/DECISIONS.md, maps): SeedVR2 INT8, LAB colour correction, euler/simple,
one step, cfg 1, denoise 1, VAE fp16 tiled 512/128, lanczos pre-resize, fixed seed. Big maps are cut into a
grid on 64 px tile boundaries with 128 px (x1) of overlap per inner side; after inference the overlap is
cut off (no blend) and the pieces are put side by side. Each run writes OUT.json (settings, timings, GPU).
"""
import argparse, json, os, sys, time, urllib.parse, urllib.request, uuid

from PIL import Image

Image.MAX_IMAGE_PIXELS = None
SEED = 959948902156062
MARGIN = 128
RECIPE = "euler/simple 1 step cfg 1 denoise 1, LAB, VAE tiled 512/128, lanczos"
MODELS = {"7b": "seedvr2_7b_int8_convrot.safetensors", "3b": "seedvr2_3b_int8_convrot.safetensors"}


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


class Comfy:
  def __init__(self, server):
    self.server = server.rstrip("/")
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
    req = urllib.request.Request(self.server + "/prompt", data=json.dumps({"prompt": p, "client_id": self.client}).encode(),
                                 headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=60) as r:
      res = json.loads(r.read())
    if res.get("node_errors"): raise RuntimeError(json.dumps(res))
    pid = res["prompt_id"]
    end = time.time() + timeout
    while time.time() < end:
      h = self.get(f"/history/{pid}")
      if pid in h:
        st = h[pid].get("status", {})
        if st.get("status_str") != "success": raise RuntimeError(json.dumps(st)[:2000])
        return h[pid]
      time.sleep(2)
    raise TimeoutError(pid)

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
  stats = comfy.get("/system_stats")
  out, pieces = upscale_image(Image.open(a.src).convert("RGB"), os.path.splitext(a.out)[0] + "-parts", comfy,
                              a.grid, a.model, a.scale, "part", lambda s: print(s, flush=True))
  out.save(a.out)
  json.dump({"src": a.src, "model": MODELS[a.model], "scale": a.scale, "grid": a.grid, "margin_x1": MARGIN,
             "seed": SEED, "recipe": RECIPE, "devices": stats.get("devices"), "pieces": pieces},
            open(os.path.splitext(a.out)[0] + ".json", "w"), indent=1)
  print(f"{a.out}: {out.size[0]}x{out.size[1]}")


if __name__ == "__main__":
  sys.exit(main())