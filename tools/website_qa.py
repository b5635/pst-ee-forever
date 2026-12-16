# SPDX-License-Identifier: GPL-2.0-or-later
# Website QA driver: loads a page in headless Edge over CDP, captures full-page
# screenshots at desktop/tablet/mobile widths and collects console errors + failed requests.
#   python -I tools/website_qa.py [--url http://127.0.0.1:8123/features.html] [--tag NAME]
# Needs a server on docs/: python -m http.server 8123 --bind 127.0.0.1 -d docs
import argparse
import asyncio
import base64
import json
import os
import subprocess
import tempfile
import time
import urllib.request

import websockets

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "build", "rec", "website")
EDGE = r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe"
PORT = 9333


def http(path, method="GET"):
    req = urllib.request.Request(f"http://127.0.0.1:{PORT}{path}", method=method)
    with urllib.request.urlopen(req) as r:
        return json.loads(r.read().decode())


class CDP:
    def __init__(self, ws):
        self.ws = ws
        self.next_id = 0
        self.pending = {}
        self.problems = []

    async def start(self):
        self.task = asyncio.ensure_future(self._loop())

    async def _loop(self):
        try:
            async for raw in self.ws:
                m = json.loads(raw)
                if "id" in m:
                    fut = self.pending.pop(m["id"], None)
                    if fut and not fut.done():
                        fut.set_result(m)
                else:
                    self._event(m)
        except Exception:
            pass

    def _event(self, m):
        if m.get("method") == "Runtime.consoleAPICalled":
            p = m["params"]
            if p["type"] in ("error", "warning"):
                txt = " ".join(str(a.get("value", a.get("description", "")))
                               for a in p.get("args", []))
                self.problems.append(f"console.{p['type']}: {txt[:200]}")
        if m.get("method") == "Log.entryAdded":
            e = m["params"]["entry"]
            if e["level"] in ("error", "warning"):
                self.problems.append(f"log.{e['level']}: {e['text'][:200]}")
        if m.get("method") == "Network.loadingFailed":
            self.problems.append(f"network failed: {m['params'].get('errorText')}")

    async def call(self, method, **params):
        self.next_id += 1
        mid = self.next_id
        fut = asyncio.get_event_loop().create_future()
        self.pending[mid] = fut
        await self.ws.send(json.dumps({"id": mid, "method": method, "params": params}))
        return await fut


TAG = "main"
async def shot(cdp, name, width, height, dsf, mobile, url):
    for m, kw in (("Page.enable", {}), ("Runtime.enable", {}), ("Log.enable", {}),
                  ("Network.enable", {}),
                  ("Emulation.setDeviceMetricsOverride",
                   dict(width=width, height=height, deviceScaleFactor=dsf, mobile=mobile))):
        await cdp.call(m, **kw)
    await cdp.call("Network.setCacheDisabled", cacheDisabled=True)
    await cdp.call("Page.navigate", url=url)
    await asyncio.sleep(4)
    # full-page capture never scrolls, so lazy images would stay empty: walk the page first
    height = await cdp.call("Runtime.evaluate",
                            expression="document.body.scrollHeight", returnByValue=True)
    total = height.get("result", {}).get("value", 20000)
    y = 0
    while y < total:
        await cdp.call("Runtime.evaluate", expression=f"window.scrollTo(0,{y})", )
        await asyncio.sleep(0.18)
        y += 700
        total = (await cdp.call("Runtime.evaluate",
                                expression="document.body.scrollHeight")).get("result", {}).get("value", total)
    await cdp.call("Runtime.evaluate", expression="window.scrollTo(0,0)")
    await asyncio.sleep(1.5)
    m = await cdp.call("Page.captureScreenshot", captureBeyondViewport=True)
    if "result" not in m:
        print(f"shot {name} failed: {m}")
        return
    path = os.path.join(OUT, f"_qa_{TAG}_{name}.png")
    with open(path, "wb") as f:
        f.write(base64.b64decode(m["result"]["data"]))
    print(f"shot {name}: {os.path.getsize(path) / 1e3:.0f} KB")


async def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--url", default="http://127.0.0.1:8123/")
    ap.add_argument("--tag", default="main")
    args = ap.parse_args()
    global TAG
    TAG = args.tag

    profile = tempfile.mkdtemp(prefix="pstf_qa_")
    proc = subprocess.Popen([
        EDGE, "--headless=new", "--no-sandbox", "--disable-gpu",
        f"--remote-debugging-port={PORT}", f"--user-data-dir={profile}",
        "--hide-scrollbars", "about:blank",
    ], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for _ in range(60):
        if proc.poll() is not None:
            print(f"edge closed by itself: is port {PORT} taken by an older run?")
            return 1
        try:
            http("/json/version")
            break
        except Exception:
            time.sleep(0.5)
    else:
        print("edge did not start")
        return 1

    try:
        target = http("/json/new?" + args.url, method="PUT")
        async with websockets.connect(target["webSocketDebuggerUrl"],
                                      max_size=64 * 1024 * 1024) as ws:
            cdp = CDP(ws)
            await cdp.start()
            await shot(cdp, "desktop", 1440, 900, 1, False, args.url)
            await shot(cdp, "tablet", 768, 1024, 1, True, args.url)
            await shot(cdp, "mobile", 390, 844, 2, True, args.url)
            await asyncio.sleep(1)
    finally:
        # the whole tree: a child left behind keeps the port, and the next run then talks to
        # that old browser and its cached stylesheet
        subprocess.run(["taskkill", "/T", "/F", "/PID", str(proc.pid)], capture_output=True)

    print("--- problems ---")
    seen = set()
    for p in cdp.problems:
        if p not in seen:
            seen.add(p)
            print(p)
    if not cdp.problems:
        print("(none)")
    return 0


if __name__ == "__main__":
    raise SystemExit(asyncio.run(main()))
