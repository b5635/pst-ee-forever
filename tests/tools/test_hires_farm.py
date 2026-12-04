# SPDX-License-Identifier: GPL-2.0-or-later
"""The HD animation recipe (tools/hires): one latent per frame, no shadow specks, seams cut to the piece (runs in the hires venv)."""
import os, subprocess
import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PY = r"D:\hires\venv\Scripts\python.exe"
pytestmark = pytest.mark.skipif(not os.path.exists(PY), reason="no hires venv on this machine")


def run(code):
  head = f"import sys; sys.path.insert(0, r'{ROOT}\\tools\\hires'); import numpy as np, sprites as P\n"
  return subprocess.run([PY, "-I", "-c", head + code], capture_output=True, text=True, check=True).stdout.split("\n")


def test_every_frame_has_its_own_latent():
  """As a video four frames share one and fast limbs smear (docs/HIRES_PLAN.md, section 2)."""
  out = run('''
class Fake:
  def upload(self, path): return path.rsplit(chr(92), 1)[-1]
  def forget(self, *a): pass
  def run(self, p):
    self.p = p
    return {"outputs": {"12": {"images": [{"filename": str(i)} for i in range(5)]}}}
  def download(self, im, dst): P.Image.new("RGB", (64, 64), (int(im["filename"]), 0, 0)).save(dst)
c = Fake()
up = P.infer_each(c, "test", [np.zeros((16, 16, 3), np.uint8)] * 5)
kinds = [n["class_type"] for n in c.p.values()]
print(up.shape, [int(f[0, 0, 0]) for f in up])
print(kinds.count("VAEEncode"), kinds.count("VAEDecode"), kinds.count("LatentConcat"), kinds.count("KSampler"), kinds.count("VAEEncodeTiled"))
print(sorted(n["inputs"]["index"] for n in c.p.values() if n["class_type"] == "LatentCut"), {n["inputs"]["dim"] for n in c.p.values() if "dim" in n["inputs"]})
''')
  assert out[:3] == ["(5, 64, 64, 3) [0, 1, 2, 3, 4]", "5 5 4 1 0", "[0, 1, 2, 3, 4] {'t'}"]


def test_shadow_specks_under_an_arm_go_and_dark_spots_on_the_body_stay():
  out = run('''
a = np.zeros((30, 30), np.uint8)
a[4:26, 4:26] = 9
a[8:18, 8:20] = 0      # open space inside a frame of body
a[12, 13:15] = 1       # a speck of shadow in it
a[22, 12:14] = 1       # a dark spot on the body
b = P.body(a)
print(bool(b[12, 13]), bool(b[22, 12]), bool(b[5, 5]), bool(b[10, 10]))
''')
  assert out[0] == "False True True False"


def test_pieces_of_one_portal_do_not_overlap():
  """AR1201's portal: the right edge of the left half and the left edge of the right half meet, with one texel over the seam."""
  out = run('''
import area_anims as A
l, r = A.load("A1201G1L").frames[0], A.load("A1201G1R").frames[0]
(_, xl, yl, _), (_, xr, yr, _) = A.placed()["A1201G1L"][0], A.placed()["A1201G1R"][0]
print(xl - l.cx + l.w == xr - r.cx, yl == yr)
w, h, _, _ = A.cell_of("A1201G1L")
img, _, _ = A.hd_frame("A1201G1L", 0, np.full((h * 4, w * 4, 3), 200, np.uint8))
both = (l.idx[:, -1] != 0) & (r.idx[:l.h, 0] != 0) if r.h >= l.h else None
row = next(y for y in range(4, l.h - 4) if both[y - 4:y + 5].all())
full = img[(A.MARGIN + row) * 4 + 2, :, 3]
end = (A.MARGIN + l.w) * 4
print(int(full[end - 1]), int(full[end]), int(full[end + 1]))
''')
  assert out[0] == "True True"
  assert out[1].split()[0] == "255" and out[1].split()[2] == "0"


def test_a_small_strong_colour_is_not_washed_out():
  """AR0604's cyan crystal came out 43 levels off: true_colours puts the original's back and leaves the fine detail alone."""
  out = run('''
x1 = np.full((40, 40, 3), (120, 90, 60), np.uint8)
x1[16:24, 16:24] = (0, 220, 230)
up = P.big(x1).astype(int)
up[64:96, 64:96] = (45, 200, 205)      # washed out
up[::2, ::2] += 12; up[1::2, 1::2] -= 12  # detail the upscale added
up = up.clip(0, 255).astype(np.uint8)
t = P.U.true_colours(up, x1)
box = lambda v: v.reshape(40, 4, 40, 4, 3).mean((1, 3))
print(int(abs(box(up)[20, 20] - x1[20, 20]).max()), int(abs(box(t)[20, 20] - x1[20, 20]).max()) <= 12, int(abs(box(t)[5, 5] - x1[5, 5]).max()))
print(int(t[8, 8, 0]) - int(t[9, 9, 0]))
''')
  assert out[:2] == ["45 True 0", "24"]


def test_a_server_that_does_not_answer_for_a_while_gets_a_job_only_once():
  """The 8 GB PC answers nothing while it loads a model: jobs sent again piled up in its queue and none was used."""
  out = run('''
import http.server, json, threading, time
U = P.U
U.KeepAlive = type("K", (), {"__init__": lambda s, u: None, "start": lambda s: None})
sent, polls = [], []
class H(http.server.BaseHTTPRequestHandler):
  def log_message(self, *a): pass
  def say(self, d):
    b = json.dumps(d).encode(); self.send_response(200); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
  def do_POST(self):
    sent.append(json.loads(self.rfile.read(int(self.headers["Content-Length"])))["prompt_id"]); self.say({"prompt_id": sent[-1]})
  def do_GET(self):
    polls.append(self.path)
    if len(polls) < 3: return self.connection.close()
    self.say({sent[0]: {"status": {"status_str": "success"}, "outputs": 7}})
s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
threading.Thread(target=s.serve_forever, daemon=True).start()
time.sleep = lambda t: None
print(U.Comfy(f"http://127.0.0.1:{s.server_port}").run({})["outputs"], len(sent))
''')
  assert out[0] == "7 1"
