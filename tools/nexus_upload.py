# SPDX-License-Identifier: GPL-2.0-or-later
"""Uploads new versions of our files to Nexus Mods, and says which ones on the page are out of date.

  python -I tools/nexus_upload.py                    what is on the page and what is new here (uploads nothing)
  python -I tools/nexus_upload.py NAME .. --upload   uploads these, live for everybody right away
  python -I tools/nexus_upload.py [NAME ..] --prepare  rebuilds the zips that have old art, downloads new builds from GitHub
  nexus_upload.bat                                   the same in a window (nexus_gui.py)

A new version keeps the last one's name and category, and its description unless nexus_notes.json has a new one, and the last one is archived (--keep-old: it stays). --version V and
--note TEXT (255 characters) change that. The files are listed in nexus_files.py: this mod, its HD art and lighting, and Encounters.
Everything of this PC is in .env at the top of the repo, which git ignores (.env.sample has the names): NEXUS_API_KEY, NEXUS_ASSETS_REPO (the
asset repo's folder), NEXUS_FILE_<NAME> (File ID on the mod page) and NEXUS_PATH_<NAME> (the zip to upload). The key goes to
api.nexusmods.com only. API: https://api-docs.nexusmods.com
"""
import argparse, datetime, hashlib, json, os, re, shutil, subprocess, sys, threading, time, urllib.error, urllib.request, zipfile
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
ENV = os.path.join(ROOT, ".env")
DOWNLOADS = os.path.join(ROOT, "build", "nexus")
RECORD = os.path.join(HERE, "nexus_uploaded.json")
NOTES = os.path.join(HERE, "nexus_notes.json")  # {name: description of the next version}, gone from it once uploaded
API = "https://api.nexusmods.com/v3"
AGENT = {"User-Agent": "nexus-upload-script/1.0"}
TRIES, AT_ONCE = 5, 4
NEW, SAME, NOT_READY, OLD_ZIP = "new", "same", "not ready", "old zip"


class Stopped(Exception):
    pass


class NoRedirect(urllib.request.HTTPRedirectHandler):
    """The key is in a header, which urllib would send along to wherever a redirect points."""

    def redirect_request(self, *a):
        return None


OPEN = urllib.request.build_opener(NoRedirect)


def read_env(path=ENV):
    out = {}
    if os.path.exists(path):
        with open(path, encoding="utf-8-sig") as f:
            for line in f:
                m = re.match(r"\s*(\w+)\s*=\s*(.*?)\s*$", line)
                if m:
                    out[m[1]] = m[2].strip("\"'")
    return out


def read_notes():
    if not os.path.exists(NOTES):
        return {}
    with open(NOTES, encoding="utf-8") as f:
        return json.load(f)


def drop_note(name):
    notes = read_notes()
    if notes.pop(name, None) is not None:
        with open(NOTES, "w", encoding="utf-8", newline="\n") as f:
            f.write(json.dumps(notes, indent=1, sort_keys=True) + "\n")


def digits(v):
    """0.6 and v0.6.0 are the same version."""
    n = [int(x) for x in re.findall(r"\d+", v)]
    while n and not n[-1]:
        n.pop()
    return n


def day(t):
    return datetime.datetime.fromisoformat(t.replace("Z", "+00:00"))


# ---- where a file comes from: look(last) -> (NEW | SAME | OLD_ZIP | NOT_READY, why), version(last), fetch(say) -> path, done() ----
# fault(state) -> why the file here has to be made or fetched first, or None; prepare(say, stop) does that

class Release:
    """A file of the newest GitHub release. It is downloaded for the upload and checked against GitHub's SHA-256."""
    seen = {}

    def __init__(self, name, label, repo, pattern):
        self.name, self.label, self.repo, self.pattern, self.asset, self.tag = name, label, repo, pattern, None, ""

    def settings(self, env):
        pass

    def look(self, last):
        if self.repo not in Release.seen:
            r = urllib.request.Request(f"https://api.github.com/repos/{self.repo}/releases/latest", headers=AGENT)
            with urllib.request.urlopen(r, timeout=30) as a:
                Release.seen[self.repo] = json.load(a)
        rel = Release.seen[self.repo]
        self.tag = rel["tag_name"]
        self.asset = next((a for a in rel["assets"] if re.fullmatch(self.pattern, a["name"])), None)
        if not self.asset:
            return NOT_READY, f"release {self.tag} doesn't have this file (yet)"
        # the date too: a page may count its own way (a first file called "1" is not newer than v0.5)
        if digits(self.tag) != digits(last["version"]) and day(rel["published_at"]) > day(last["uploaded_at"]):
            return NEW, f"release {self.tag} is newer"
        return SAME, f"{self.tag} is the newest release"

    def version(self, last):
        return self.tag.lstrip("v")

    def size(self):
        return self.asset["size"] if self.asset else 0

    def file(self):
        return os.path.join(DOWNLOADS, self.asset["name"])

    def fault(self, state):
        if state == NEW and not (os.path.exists(self.file()) and os.path.getsize(self.file()) == self.asset["size"]):
            return "not downloaded yet"

    def prepare(self, say, stop):
        self.fetch(say, stop)

    def fetch(self, say, stop=None):
        path = self.file()
        want = (self.asset.get("digest") or "").removeprefix("sha256:")
        if not want:
            raise RuntimeError("GitHub gives no checksum for " + self.asset["name"])
        if not (os.path.exists(path) and sha256(path) == want):
            say(0, "Downloading from GitHub")
            os.makedirs(DOWNLOADS, exist_ok=True)
            r = urllib.request.Request(self.asset["browser_download_url"], headers=AGENT)
            with urllib.request.urlopen(r, timeout=60) as a, open(path + ".part", "wb") as f:
                while b := a.read(1 << 20):
                    if stop and stop.is_set():
                        raise Stopped()
                    f.write(b)
                    say(f.tell() / self.asset["size"], "Downloading from GitHub")
            if sha256(path + ".part") != want:
                raise RuntimeError("the download doesn't match GitHub's checksum; try again")
            os.replace(path + ".part", path)
        return path

    def done(self):
        pass


class Zip:
    """A zip we build from packs of the asset repo. `halved`: packs that are in it at half size."""

    def __init__(self, name, label, packs, halved=(), path="", root="", record=RECORD):
        self.name, self.label, self.packs, self.halved, self.path, self.root, self.record = name, label, packs, halved, path, root, record

    def settings(self, env):
        self.path, self.root = env.get("NEXUS_PATH_" + self.name, ""), env.get("NEXUS_ASSETS_REPO", "")

    def manifest(self, pack):
        return os.path.join(self.root, "manifests", pack + ".json")

    def rows(self, pack):
        """{file: CRC} of a pack, without its readme (the all-in-one zips have their own)."""
        with open(self.manifest(pack), encoding="utf-8") as f:
            return {e["n"]: e["crc"] for e in json.load(f)["entries"] if not (e["n"].count("/") == 1 and e["n"].lower().endswith(".txt"))}

    def print_of(self):
        h = hashlib.sha256()
        for p in self.packs:
            h.update(json.dumps(sorted(self.rows(p).items())).encode())
        return h.hexdigest()

    def zip_fault(self):
        """Why the zip in dist is not today's art, or None."""
        if os.path.exists(self.path + ".tmp"):
            return f"the zip is being built (if not, delete {self.path}.tmp)"
        if not os.path.exists(self.path):
            return f"there is no {self.path}: build it"
        try:
            with zipfile.ZipFile(self.path) as z:
                have = {i.filename: i.CRC for i in z.infolist()}
        except zipfile.BadZipFile:
            return "the zip isn't finished"
        for p in self.packs:
            rows, twin = self.rows(p), self.path
            if p in self.halved:  # its files are not the manifest's: the names, the date, and the pack's own x2 zip
                if os.path.getmtime(self.path) < os.path.getmtime(self.manifest(p)):
                    return f"the zip is older than {p}: rebuild it"
                with open(self.manifest(p), encoding="utf-8") as f:
                    twin = os.path.join(os.path.dirname(self.path), json.load(f)["zip"].replace(".zip", "-x2.zip"))
                if os.path.basename(twin) != os.path.basename(self.path) and os.path.exists(twin):
                    try:
                        with zipfile.ZipFile(twin) as z:
                            rows = {i.filename: i.CRC for i in z.infolist() if i.filename in rows}
                    except zipfile.BadZipFile:
                        return f"{os.path.basename(twin)} isn't finished"
                else:
                    rows = {n: have.get(n) for n in rows}
            if any(have.get(n) is None or have[n] != c for n, c in rows.items()):
                return f"the zip has old files of {p}: rebuild it"
        return None

    def fault(self, state):
        if self.path and self.root and not os.path.exists(self.path + ".tmp"):
            return self.zip_fault()

    def prepare(self, say, stop):
        """Builds the zip with the asset repo's own tools in dist/.build; it takes the old one's place once it is whole."""
        dist, tools = os.path.dirname(self.path), os.path.join(self.root, "tools")
        work, twins, total = os.path.join(dist, ".build"), {}, 0
        for p in self.packs:
            with open(self.manifest(p), encoding="utf-8") as f:
                man = json.load(f)
            total += sum(e["s"] for e in man["entries"])
            if p in self.halved:
                twins[p] = os.path.join(dist, man["zip"].replace(".zip", "-x2.zip"))
        shutil.rmtree(work, ignore_errors=True)
        os.makedirs(work)
        try:
            free = shutil.disk_usage(work).free
            if free < total * 1.1:
                raise RuntimeError(f"building it takes up to {total * 1.1 / 1e9:.0f} GB, {free / 1e9:.0f} GB are free on that drive")
            start = f"import sys; sys.path.insert(0, {tools!r}); "
            if len(self.packs) > 1:
                size = "x2" if self.halved else "x4"
                for p, zipped in twins.items():  # the half-size files come out of the packs' own x2 zips
                    say(0, "Unpacking " + os.path.basename(zipped))
                    with zipfile.ZipFile(zipped) as z:
                        for n in z.infolist():
                            if stop.is_set():
                                raise Stopped()
                            z.extract(n, os.path.join(work, "x2", p))
                code = start + f"import aio_zip as t; t.X2_DIR = {os.path.join(work, 'x2')!r}; sys.argv = ['', {size!r}, '--out', {work!r}]; t.main()"
            elif self.halved:  # SPLIT_MB: Nexus takes it in one piece
                code = start + "import halfsize as t; t.SPLIT_MB = 10 ** 9; " \
                    f"sys.argv = ['', '--pack', {self.packs[0]!r}, '--out', {work!r}, '--jobs', '{max(1, (os.cpu_count() or 2) * 3 // 4)}']; t.main()"
            else:
                code = start + f"import build_zip as t; sys.argv = ['', '--pack', {self.packs[0]!r}, '--out', {work!r}]; t.main()"
            made = os.path.join(work, os.path.basename(self.path))
            run_tool(code, made, total, say, stop)
            say(1, "Checking the new zip")
            with zipfile.ZipFile(made) as z:
                bad = z.testzip()
            if bad:
                raise RuntimeError("the new zip is broken at " + bad)
            os.replace(made, self.path)
            fault = self.zip_fault()
            if fault:
                raise RuntimeError("built, but " + fault)
        finally:
            shutil.rmtree(work, ignore_errors=True)

    def look(self, last):
        for value, key in ((self.root, "NEXUS_ASSETS_REPO"), (self.path, "NEXUS_PATH_" + self.name)):
            if not value:
                return NOT_READY, f"no {key} in .env"
        uploaded = {}
        if os.path.exists(self.record):
            with open(self.record, encoding="utf-8") as f:
                uploaded = json.load(f)
        if self.name in uploaded:
            changed = uploaded[self.name] != self.print_of()
        else:  # never uploaded from here: did the art change after the last upload?
            changed = any(self.committed(p) > day(last["uploaded_at"]) for p in self.packs)
        fault = self.zip_fault()
        if not changed:
            return SAME, "nothing changed since the last upload"
        if fault:
            return OLD_ZIP if fault.endswith("build it") else NOT_READY, "the art changed, but " + fault
        return NEW, "the art changed since the last upload"

    def committed(self, pack):
        t = subprocess.run(["git", "-C", self.root, "log", "-1", "--format=%cI", "--", self.manifest(pack)], capture_output=True, text=True,
                           creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)).stdout.strip()
        return day(t) if t else datetime.datetime.now(datetime.timezone.utc)

    def version(self, last):
        m = re.fullmatch(r"(.*?)(\d+)", last["version"])
        return m[1] + str(int(m[2]) + 1) if m else ""

    def size(self):
        return os.path.getsize(self.path) if os.path.exists(self.path) else 0

    def fetch(self, say):
        fault = self.zip_fault()
        if fault:
            raise RuntimeError(fault)
        self.sent = self.print_of()
        return self.path

    def done(self):
        old = {}
        if os.path.exists(self.record):
            with open(self.record, encoding="utf-8") as f:
                old = json.load(f)
        old[self.name] = self.sent
        with open(self.record, "w", encoding="utf-8", newline="\n") as f:
            f.write(json.dumps(old, indent=1, sort_keys=True) + "\n")


def run_tool(code, made, total, say, stop):
    """Runs Python code of the asset repo's tools. How far it is: its own "12/34 files", else how big the zip has got."""
    p = subprocess.Popen([sys.executable, "-I", "-u", "-c", code], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                         text=True, encoding="utf-8", errors="replace", start_new_session=True, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    lines = []
    reader = threading.Thread(target=lambda: [lines.append(x) for x in p.stdout], daemon=True)
    reader.start()
    while p.poll() is None:
        if stop.is_set():
            if os.name == "nt":  # its worker processes too
                subprocess.run(["taskkill", "/T", "/F", "/PID", str(p.pid)], capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)
            else:
                os.killpg(p.pid, 9)
            p.wait()
            raise Stopped()
        count = re.search(r"(\d+)/(\d+) files", lines[-1]) if lines else None
        size = next((os.path.getsize(f) for f in (made, made + ".tmp") if os.path.exists(f)), 0)
        if size:
            say(min(size / total, 1), f"Writing the zip, {size / 1e6:,.0f} MB")
        elif count:
            say(int(count[1]) / int(count[2]), f"Making the half-size files, {count[1]} of {count[2]}")
        else:
            say(0, "Building the zip")
        time.sleep(0.5)
    reader.join(5)
    if p.returncode:
        raise RuntimeError("the build failed: " + "".join(lines[-6:]).strip())


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while b := f.read(1 << 20):
            h.update(b)
    return h.hexdigest()


# ---- Nexus ----

class Nexus:
    def __init__(self, key, base=API):
        self.key, self.base, self.stop = key, base, threading.Event()
        self.sent = self.speed = 0  # bytes of the file on its way, bytes a second lately

    def call(self, method, path, body=None):
        r = urllib.request.Request(self.base + path, method=method, data=None if body is None else json.dumps(body).encode(),
                                   headers={"apikey": self.key, "Content-Type": "application/json", "Accept": "application/json", **AGENT})
        try:
            with OPEN.open(r, timeout=60) as a:
                return json.load(a)["data"]
        except urllib.error.HTTPError as e:
            raise RuntimeError(f"Nexus said {e.code} to {method} {path}: {e.read().decode(errors='replace')[:500]}") from None

    def last_version(self, file_id):
        return max(self.call("GET", f"/mod-files/{file_id}/versions")["versions"], key=lambda q: float(q["position"]))

    def send(self, path, say):
        """The file's bytes to Nexus' storage; the upload's ID once it is ready to become a version. say(share, words)."""
        size = os.path.getsize(path)
        up = self.call("POST", "/uploads/multipart", {"filename": os.path.basename(path), "size_bytes": size})
        part, urls = int(up["part_size_bytes"]), up["part_presigned_urls"]
        if (size + part - 1) // part != len(urls):
            raise RuntimeError(f"Nexus gave {len(urls)} parts of {part} bytes for {size} bytes")
        lock, marks, told = threading.Lock(), [(time.time(), 0)], [0]
        self.sent = self.speed = 0

        def count(n):
            """n more bytes are out (fewer, when a part starts over). The speed is that of the last 10 seconds."""
            if self.stop.is_set():
                raise Stopped()
            with lock:
                self.sent += n
                now = time.time()
                if now - told[0] < 0.25 and self.sent < size:
                    return
                told[0] = now
                marks.append((now, self.sent))
                while len(marks) > 2 and marks[1][0] < now - 10:
                    marks.pop(0)
                self.speed = max(marks[-1][1] - marks[0][1], 0) / max(now - marks[0][0], 0.001)
                say(self.sent / size, f"{self.sent / 1e6:,.0f} of {size / 1e6:,.0f} MB, {self.speed / 1e6:.1f} MB/s, {time_left(size - self.sent, self.speed)}")

        def one(i):
            if self.stop.is_set():
                raise Stopped()
            with open(path, "rb") as f:
                f.seek(i * part)
                data = f.read(part)
            tag = storage("PUT", urls[i], data, "application/octet-stream", count)[1]
            if not tag:
                raise RuntimeError(f"no ETag for part {i + 1}")
            return tag.strip('"')

        with ThreadPoolExecutor(AT_ONCE) as pool:
            jobs = [pool.submit(one, i) for i in range(len(urls))]
            try:
                tags = [j.result() for j in jobs]
            except BaseException:
                pool.shutdown(wait=False, cancel_futures=True)
                raise
        xml = "".join(f"<Part><PartNumber>{i}</PartNumber><ETag>{t}</ETag></Part>" for i, t in enumerate(tags, 1))
        answer = storage("POST", up["complete_presigned_url"], f"<CompleteMultipartUpload>{xml}</CompleteMultipartUpload>".encode(),
                         "application/xml")[0]
        if b"<Error>" in answer:  # S3 can answer 200 and still have failed
            raise RuntimeError("the storage could not join the parts: " + answer.decode(errors="replace")[:300])
        self.call("POST", f"/uploads/{up['id']}/finalise")
        for n in range(120):
            if self.stop.is_set():
                raise Stopped()
            if self.call("GET", f"/uploads/{up['id']}")["state"] == "available":
                return up["id"]
            say(1, "Nexus is checking the file")
            time.sleep(min(2 * 1.3 ** n, 15))
        raise RuntimeError("Nexus is still working on the file after half an hour; no new version was made")


def time_left(size, speed):
    if speed <= 0:
        return "waiting"
    m = round(size / speed / 60)
    return f"{m // 60} h {m % 60} min left" if m >= 60 else f"{m} min left" if m else "under a minute left"


def storage(method, url, data, kind, count=lambda n: None):
    """A presigned address: no key goes there. count(n): n more bytes are out. (body, ETag)"""
    for n in range(TRIES):
        out = [0]

        def pieces():
            for at in range(0, len(data), 1 << 18):
                piece = data[at:at + (1 << 18)]
                yield piece
                out[0] += len(piece)
                count(len(piece))

        try:
            r = urllib.request.Request(url, data=pieces(), method=method, headers={"Content-Type": kind, "Content-Length": str(len(data))})
            with OPEN.open(r, timeout=600) as a:
                return a.read(), a.headers.get("ETag")
        except OSError as e:  # HTTPError and URLError too
            count(-out[0])
            code = getattr(e, "code", 0)
            if n == TRIES - 1 or 400 <= code < 500 and code not in (408, 429):
                raise RuntimeError(f"storage: {method} failed: {code or ''} {e}") from None
            time.sleep(2 ** n)


def plain(html):
    return re.sub(r"<br\s*/?>", "\n", html or "")


def request(last, upload_id, version, note, keep_old=False):
    """The new version, as the last one was."""
    if not re.fullmatch(r"[a-zA-Z0-9.-]{1,50}", version or ""):
        raise RuntimeError(f"{version!r} is no version Nexus takes: letters, digits, dots and dashes")
    if len(note) > 255:
        raise RuntimeError(f"the description has {len(note)} characters, Nexus takes 255")
    category = last["category"] if last["category"] in ("main", "optional", "miscellaneous") else "optional"
    out = {"upload_id": upload_id, "name": last["name"], "version": version, "file_category": category, "archive_existing_file": not keep_old}
    if note:
        out["description"] = note
    return out


class Item:
    """One row: what is on Nexus and what we have. state, why and old (the file here is old or missing) are set by check()."""
    old = None

    def __init__(self, row, file_id):
        self.row, self.file_id, self.last, self.state, self.why, self.version, self.note = row, file_id, None, NOT_READY, "", "", ""

    def check(self, nx):
        self.last = self.old = None
        if not self.file_id:
            self.state, self.why = NOT_READY, f"no NEXUS_FILE_{self.row.name} in .env"
            return self
        try:
            last = nx.last_version(self.file_id)
            self.state, self.why = self.row.look(last)
            self.last, self.version, self.note = last, self.row.version(last), plain(last.get("description"))
            self.note = read_notes().get(self.row.name, self.note)
            self.old = self.row.fault(self.state)
        except Exception as e:  # one row's trouble is not the others'
            self.state, self.why = NOT_READY, str(e)
        return self

    def upload(self, nx, say, keep_old=False):
        request(self.last, "", self.version, self.note)  # refuse before hours of upload, not after
        path = self.row.fetch(say)
        body = request(self.last, nx.send(path, say), self.version, self.note, keep_old)
        if nx.stop.is_set():
            raise Stopped()
        nx.call("POST", f"/mod-files/{self.file_id}/versions", body)
        self.row.done()
        drop_note(self.row.name)


def load():
    """(Nexus, items) of this repo."""
    env = {**read_env(), **{k: v for k, v in os.environ.items() if k.startswith("NEXUS_")}}
    if not env.get("NEXUS_API_KEY"):
        raise RuntimeError(f"No NEXUS_API_KEY in {ENV}. Make a key on https://www.nexusmods.com/settings/api-keys (Personal API Key) and put it there.")
    sys.modules.setdefault("nexus_upload", sys.modules[__name__])  # run as a script: nexus_files must get this same module
    if HERE not in sys.path:
        sys.path.append(HERE)
    import nexus_files
    for r in nexus_files.ROWS:
        r.settings(env)
    return Nexus(env["NEXUS_API_KEY"]), [Item(r, env.get("NEXUS_FILE_" + r.name)) for r in nexus_files.ROWS]


def check_all(nx, items):
    Release.seen.clear()
    with ThreadPoolExecutor(6) as pool:
        return list(pool.map(lambda i: i.check(nx), items))


def build_order(items):
    """What has to be made here, the x2 zips before the all-in-one that takes its files from them."""
    items = sorted((i for i in items if isinstance(i.row, Zip) or i.old), key=lambda i: len(getattr(i.row, "packs", "")))
    old = {i.row.name for i in items if i.old}
    made = {p for i in items if i.old and isinstance(i.row, Zip) and i.row.halved for p in i.row.packs}
    return [i for i in items if i.row.name in old or i.row.halved and made & set(i.row.packs)]


def upload_order(items):
    return sorted(items, key=lambda i: i.row.size())


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="*", metavar="NAME")
    ap.add_argument("--upload", action="store_true")
    ap.add_argument("--prepare", action="store_true")
    ap.add_argument("--version")
    ap.add_argument("--note")
    ap.add_argument("--keep-old", action="store_true")
    a = ap.parse_args()
    try:
        nx, items = load()
    except RuntimeError as e:
        sys.exit(str(e))
    names = [f.upper() for f in a.files]
    unknown = set(names) - {i.row.name for i in items}
    if unknown or a.upload and not names:
        ap.error(f"{'unknown: ' + ' '.join(sorted(unknown)) if unknown else '--upload needs names'}; there are: " + " ".join(i.row.name for i in items))
    items = check_all(nx, [i for i in items if not names or i.row.name in names])
    if a.prepare:
        for i in build_order(items):
            print(f"{i.row.name}: {i.old or 'its x2 files are new'}", flush=True)
            seen = [""]

            def say(share, words):
                if words.split(",")[0] != seen[0]:
                    seen[0] = words.split(",")[0]
                    print("  " + seen[0], flush=True)

            i.row.prepare(say, nx.stop)
        items = check_all(nx, items)
    for i in items:
        there = f"{i.last['version']} of {i.last['uploaded_at'][:10]}" if i.last else "?"
        print(f"{i.row.name:18} on Nexus: {there:22} {i.state.upper():10} {i.why}")
    if not a.upload:
        return
    if any(i.state in (NOT_READY, OLD_ZIP) for i in items):
        sys.exit("nothing uploaded: not every file is ready")
    for i in upload_order(items):
        i.version, i.note = a.version or i.version, i.note if a.note is None else a.note
        print(f"{i.row.name}: uploading version {i.version}", flush=True)
        i.upload(nx, lambda share, words: print(f"  {100 * share:.0f}% {words}", flush=True), a.keep_old)
        print(f"{i.row.name}: version {i.version} is on Nexus", flush=True)


if __name__ == "__main__":
    main()
