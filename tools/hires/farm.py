# SPDX-License-Identifier: GPL-2.0-or-later
"""Upscales whole kinds of art on every PC at once and builds the game files as soon as their clips are done.

  D:\\hires\\venv\\Scripts\\python.exe -I tools/hires/farm.py [--kinds sprites,effects,anims] [--only REGEX] [--servers URL,URL,..]
        [--no-build] [--detach] [--status]

Area animations first, then the small effects, the creatures (the party first), the big effects. One process: two threads per ComfyUI server, so the next clip waits
in the server's queue while the last one is saved. Resumable: a finished clip is a file in D:\\hires\\work, and starting it again
goes on where it stopped. A server that goes away is waited for, its clip goes to the others. A clip that fails three times is left
out and listed at the end. After the last clip of a BAM it is built into the game folder; effects get their motion maps at the end.
--detach: runs on without this window and is started again if it dies (log D:\\hires\\work\\farm.log). --status: what is left.
--stop: ends them all after the clips in work; starting one again takes the stop away.
A kind is a module with names(only), jobs(name) -> [(clip, x1 pixels)], clip_file(name, clip), make(comfy, name, clip), build_job(name).
"""
import argparse, importlib, os, subprocess, sys, threading, time, traceback
from concurrent.futures import ProcessPoolExecutor

os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")  # else numpy reserves 1.5 GB per process
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import upscale as U  # noqa: E402

LOG = r"D:\hires\work\farm.log"
STOP = r"D:\hires\work\farm.stop"  # while it is there every farm ends after its current clips
KINDS = {"sprites": "sprites", "effects": "effects", "anims": "area_anims", "sample": "sample"}
SERVERS = {"http://127.0.0.1:8188": 1 << 40, "http://192.168.1.17:8188": 1 << 40, "http://192.168.1.168:8188": 900_000}  # x1 px a clip
TRIES = 3
SMALL = 700_000  # x1 px of an effect's biggest clip up to which it goes before the creatures


def say(m):
  line = f"{time.strftime('%m-%d %H:%M:%S')} {m}"
  print(line, flush=True)
  with open(LOG, "a", encoding="utf-8") as f: f.write(line + "\n")


def build(kind, name):
  """In a worker process."""
  return importlib.import_module(KINDS[kind]).build_job(name)


class Farm:
  def __init__(self, a):
    self.a, self.lock = a, threading.Lock()
    self.jobs = []  # [kind, name, clip, px]
    self.left = {}  # (kind, name) -> clips not done
    self.busy, self.fails, self.done_px, self.t0 = set(), {}, 0, time.time()
    self.mod, ready, small = {}, [], {}
    for k in a.kinds.split(","):
      m = self.mod[k] = importlib.import_module(KINDS[k])
      for n in m.names(a.only):
        every = m.jobs(n)
        todo = [(c, px) for c, px in every if not os.path.exists(m.clip_file(n, c))]
        self.left[k, n] = len(todo)
        small[n] = max((px for _, px in every), default=0) < SMALL or small.get(n, False)
        self.jobs += [(k, n, c, px) for c, px in todo]
        if not todo: ready.append((k, n))
    self.jobs.sort(key=lambda j: {"sample": 0, "anims": 0, "effects": 1 if small[j[1]] else 3}.get(j[0], 2))  # big cinematic effects last
    self.total_px = sum(j[3] for j in self.jobs)
    self.ready = ready  # art all there, perhaps not built

  def take(self, server):
    """The next clip for this server; None = nothing left; 0 = the rest is with other servers."""
    with self.lock:
      wait = False
      for j in self.jobs:
        if j in self.busy or self.fails.get(j, 0) >= TRIES: continue
        if j[3] > SERVERS.get(server, 1 << 40):
          continue
        self.busy.add(j)
        return j
      wait = bool(self.busy)
      return 0 if wait else None

  def finish(self, j, ok, pool):
    with self.lock:
      self.busy.discard(j)
      if not ok: return
      self.jobs.remove(j)
      self.done_px += j[3]
      key = j[:2]
      self.left[key] -= 1
      last = self.left[key] == 0
    if last: self.submit(key, pool)

  def submit(self, key, pool):
    if self.a.no_build: return
    def told(f):
      try: msg = f.result()[1]
      except Exception as e: msg = f"{key[1]}: BUILD FAILED {str(e)[-300:]}"
      if msg and msg != "missing": say(f"built {key[0]} {msg}")
    pool.submit(build, *key).add_done_callback(told)

  def work(self, server, pool):
    comfy = U.Comfy(server)
    while True:
      try:
        if os.path.exists(STOP): return
        U.wait_for(comfy, say)
        j = self.take(server)
        if j is None: return
        if j == 0:
          time.sleep(20)
          continue
        t0, ok = time.time(), False
        try:
          what = self.mod[j[0]].make(comfy, j[1], j[2])
          ok = True
        except Exception as e:
          lost = U.lost_server(e)
          with self.lock:
            if not lost: self.fails[j] = self.fails.get(j, 0) + 1
          say(f"{j[1]} clip {j[2]} on {server}: FAILED{' (server lost)' if lost else ''} {str(e)[-500:]}")
          time.sleep(5)
        finally: self.finish(j, ok, pool)
        if ok:
          rate = self.done_px / max(time.time() - self.t0, 1)
          eta = (self.total_px - self.done_px) / max(rate, 1) / 3600
          say(f"{100 * self.done_px / max(self.total_px, 1):.1f}% {j[0]} {j[1]} clip {j[2]}: {what} in {time.time() - t0:.0f} s on "
              f"{server.split('//')[1].split(':')[0]}, {len(self.jobs)} clips left, about {eta:.1f} h")
      except Exception:
        say("farm: " + traceback.format_exc()[-800:])
        time.sleep(30)

  def run(self):
    servers = self.a.servers.split(",")
    say(f"farm: {len(self.jobs)} clips to do, {self.total_px / 1e6:.0f} million x1 pixels, {len(self.ready)} BAMs have all theirs, {len(servers)} servers")
    with ProcessPoolExecutor(self.a.builders) as pool:
      for key in self.ready: self.submit(key, pool)
      ts = [threading.Thread(target=self.work, args=(s, pool)) for s in servers for _ in range(2)]
      for t in ts: t.start()
      for t in ts: t.join()
    if os.path.exists(STOP):
      say("farm: stopped")
      return 0
    for k in sorted({"effects", "anims", "sprites"} & set(self.mod)) if not self.a.no_build else ():
      # all files once more with the build code as it is now: this process has had its own since it started
      for cmd in ([["build", "--who", ""]] if k == "sprites" else [["build", "--force"], ["motion"]]):
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, KINDS[k] + ".py"), *cmd], capture_output=True, text=True)
        say(f"{k} {cmd[0]}: exit {r.returncode} {(r.stdout + r.stderr)[-300:]}")
    bad = sorted((j[1], j[2]) for j in self.jobs)
    say(f"farm: done, {len(bad)} clips not made {bad[:40]}")
    return 0


def main():
  ap = argparse.ArgumentParser()
  ap.add_argument("--kinds", default="sprites,effects,anims")
  ap.add_argument("--only", default="")
  ap.add_argument("--servers", default=",".join(SERVERS))
  ap.add_argument("--builders", type=int, default=3)
  ap.add_argument("--no-build", action="store_true")
  ap.add_argument("--detach", action="store_true")
  ap.add_argument("--keep", action="store_true", help="(--detach) start again until it ends well")
  ap.add_argument("--stop", action="store_true")
  ap.add_argument("--status", action="store_true")
  a = ap.parse_args()
  args = [x for x in sys.argv[1:] if x not in ("--detach", "--keep")]
  if a.stop:
    open(STOP, "w").close()
    print("every farm ends after its current clips")
    return 0
  if not a.status and not a.keep and os.path.exists(STOP): os.remove(STOP)
  if a.detach:
    subprocess.Popen([sys.executable, "-I", os.path.abspath(__file__), "--keep"] + args, cwd=HERE, stdin=subprocess.DEVNULL,
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=0x08000000 | 0x00000200 | 0x01000000)
    print(f"running, log {LOG}")
    return 0
  if a.keep:
    while subprocess.run([sys.executable, "-I", os.path.abspath(__file__)] + args, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                         stderr=open(LOG + ".err", "a"), creationflags=0x08000000).returncode:
      say("farm: died, starting again in a minute")
      time.sleep(60)
    return 0
  f = Farm(a)
  if a.status:
    for k in f.mod:
      n = [x for x in f.left if x[0] == k]
      print(f"{k}: {sum(not f.left[x] for x in n)}/{len(n)} BAMs upscaled, {sum(f.left[x] for x in n)} clips left, "
            f"{sum(j[3] for j in f.jobs if j[0] == k) / 1e6:.0f} million x1 pixels")
    return 0
  return f.run()


if __name__ == "__main__": sys.exit(main())
