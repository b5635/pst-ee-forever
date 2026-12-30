# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/nexus_upload.py against a stand-in for Nexus on this PC: nothing leaves it."""
import json, os, re, sys, threading, time, zipfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "tools"))
import nexus_upload as nu  # noqa: E402

PART = 1000


@pytest.fixture
def nexus(monkeypatch):
    log = {"parts": {}, "posts": [], "keys": [], "fail": {2}, "join": b"<Ok/>"}

    class H(BaseHTTPRequestHandler):
        def log_message(self, *a): pass

        def answer(self, code, body, **headers):
            self.send_response(code)
            for k, v in headers.items(): self.send_header(k, v)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def go(self):
            data = self.rfile.read(int(self.headers.get("Content-Length") or 0))
            me = f"http://127.0.0.1:{self.server.server_port}"
            if self.path.startswith("/store"):
                log["keys"].append(self.headers.get("apikey"))
                if self.path == "/store/done":
                    log["xml"] = data.decode()
                    return self.answer(200, log["join"])
                n = int(self.path.rsplit("/", 1)[1])
                if n in log["fail"]:
                    log["fail"].discard(n)
                    return self.answer(503, b"busy")
                log["parts"][n] = data
                return self.answer(200, b"", ETag=f'"tag{n}"')
            assert self.headers["apikey"] == "secret"
            if self.command == "POST": log["posts"].append((self.path, json.loads(data or b"null")))
            if self.path == "/uploads/multipart":
                n = -(-json.loads(data)["size_bytes"] // PART)
                out = {"id": "u1", "part_size_bytes": PART, "part_presigned_urls": [f"{me}/store/{i}" for i in range(1, n + 1)],
                       "complete_presigned_url": me + "/store/done"}
            else: out = {"id": "u1", "state": "available"}
            self.answer(200, json.dumps({"data": out}).encode())

        do_GET = do_POST = do_PUT = go

    s = ThreadingHTTPServer(("127.0.0.1", 0), H)
    threading.Thread(target=s.serve_forever, daemon=True).start()
    monkeypatch.setattr(nu.time, "sleep", lambda _: None)
    yield nu.Nexus("secret", f"http://127.0.0.1:{s.server_port}"), log
    s.shutdown()


def test_every_byte_arrives_in_order_and_the_key_stays_home(nexus, tmp_path):
    nx, log = nexus
    data = os.urandom(PART * 6 + 123)
    (tmp_path / "a.zip").write_bytes(data)
    assert nx.send(str(tmp_path / "a.zip"), lambda *a: None) == "u1"
    assert b"".join(log["parts"][i] for i in range(1, 8)) == data  # part 2 failed once and was sent again
    assert [log["xml"].index(f"<PartNumber>{i}</PartNumber><ETag>tag{i}</ETag>") for i in range(1, 8)] == sorted(
        log["xml"].index(f"<PartNumber>{i}</PartNumber>") for i in range(1, 8))
    assert set(log["keys"]) == {None}  # the storage never sees the key
    assert log["posts"][-1][0] == "/uploads/u1/finalise"


def test_a_failed_join_is_not_published(nexus, tmp_path):
    nx, log = nexus
    log["join"] = b"<Error><Code>InvalidPart</Code></Error>"
    (tmp_path / "a.zip").write_bytes(b"x" * 10)
    with pytest.raises(RuntimeError, match="join"): nx.send(str(tmp_path / "a.zip"), lambda *a: None)
    assert [p for p, _ in log["posts"]] == ["/uploads/multipart"]


def test_stop_sends_nothing_more(nexus, tmp_path):
    nx, log = nexus
    (tmp_path / "a.zip").write_bytes(b"x" * PART * 3)
    nx.stop.set()
    with pytest.raises(nu.Stopped): nx.send(str(tmp_path / "a.zip"), lambda *a: None)
    assert not log["parts"] and len(log["posts"]) == 1


def test_new_version_is_like_the_last_one():
    last = {"name": "HD Creatures", "category": "optional"}
    assert nu.request(last, "u1", "4", "Requires 0.1.8+") == {
        "upload_id": "u1", "name": "HD Creatures", "version": "4", "file_category": "optional", "archive_existing_file": True,
        "description": "Requires 0.1.8+"}
    assert "description" not in nu.request(last, "u1", "4", "")
    assert nu.plain("a<br /><br />b") == "a\n\nb"
    for version, note in (("4", "x" * 256), ("", ""), ("1 2", "")):
        with pytest.raises(RuntimeError): nu.request(last, "u1", version, note)


@pytest.mark.parametrize("tag, there, published, state", [
    ("v0.6.3", "0.6.3", "2026-12-27", nu.SAME), ("v0.4.0", "0.4", "2026-12-29", nu.SAME), ("v0.6.4", "0.6.3", "2026-12-29", nu.NEW),
    ("v0.10.0", "0.9.1", "2026-12-29", nu.NEW), ("v0.4.0", "1", "2026-12-27", nu.SAME), ("v0.5.0", "1", "2026-12-29", nu.NEW)])
def test_releases(tag, there, published, state):
    row = nu.Release("WINDOWS", "x", "me/it", r"it-v[\d.]+\.zip")
    nu.Release.seen["me/it"] = {"tag_name": tag, "published_at": published + "T10:00:00Z", "assets": [{"name": f"it-{tag}.zip", "size": 1}]}
    last = {"version": there, "uploaded_at": "2026-12-28T10:00:00.000Z"}
    assert row.look(last)[0] == state and row.version(last) == tag[1:]
    nu.Release.seen["me/it"]["assets"] = []
    assert row.look(last)[0] == nu.NOT_READY


def write_zip(path, files):
    with zipfile.ZipFile(path, "w") as z:
        for n, t in files.items(): z.writestr(n, t)
    with zipfile.ZipFile(path) as z: return [{"n": i.filename, "crc": i.CRC} for i in z.infolist()]


def test_zips(tmp_path, monkeypatch):
    for d in ("dist", "manifests"): (tmp_path / d).mkdir()
    man, z = tmp_path / "manifests" / "art.json", tmp_path / "dist" / "art.zip"
    manifest = lambda rows: man.write_text(json.dumps({"zip": "art.zip", "entries": rows}))
    row = nu.Zip("ART", "Art", ["art"], path=str(z), root=str(tmp_path), record=str(tmp_path / "sent.json"))
    last = {"version": "3", "uploaded_at": "2026-12-26T10:00:00Z"}
    monkeypatch.setattr(row, "committed", lambda p: nu.day("2026-12-25T10:00:00Z"))
    manifest(write_zip(z, {"a/b/c": "1", "a/README.txt": "r"}))
    assert row.look(last)[0] == nu.SAME
    monkeypatch.setattr(row, "committed", lambda p: nu.day("2026-12-27T10:00:00Z"))
    assert row.look(last)[0] == nu.NEW and row.version(last) == "4"
    row.fetch(None)
    row.done()  # uploaded: from now on the art itself is compared, not the dates
    assert row.look(last)[0] == nu.SAME
    manifest(write_zip(tmp_path / "other.zip", {"a/b/c": "2", "a/README.txt": "r"}))
    assert row.look(last) == (nu.OLD_ZIP, "the art changed, but the zip has old files of art: rebuild it")
    with pytest.raises(RuntimeError, match="old files"): row.fetch(None)
    write_zip(z, {"a/b/c": "2"})
    assert row.look(last)[0] == nu.NEW
    z.write_bytes(b"half a zip")
    assert "isn't finished" in row.look(last)[1]
    z.unlink()
    assert row.look(last)[0] == nu.OLD_ZIP


def test_half_size_zips_go_by_date_and_by_the_x2_zip(tmp_path):
    for d in ("dist", "manifests"): (tmp_path / d).mkdir()
    man, both = tmp_path / "manifests" / "art.json", tmp_path / "dist" / "both-x2.zip"
    man.write_text(json.dumps({"zip": "art.zip", "entries": [{"n": "a/b/c", "crc": 5}]}))
    row = nu.Zip("BOTH", "Both", ["art"], ["art"], path=str(both), root=str(tmp_path))
    write_zip(both, {"a/b/c": "half"})
    os.utime(man, (1000, 1000))
    assert row.zip_fault() is None
    write_zip(tmp_path / "dist" / "art-x2.zip", {"a/b/c": "newer half"})
    assert "old files" in row.zip_fault()
    os.utime(both, (500, 500))
    assert "older" in row.zip_fault()


def test_env(tmp_path):
    (tmp_path / ".env").write_text('# x\nNEXUS_API_KEY="ab=c"\nNEXUS_FILE_A = 12\n')
    assert nu.read_env(str(tmp_path / ".env")) == {"NEXUS_API_KEY": "ab=c", "NEXUS_FILE_A": "12"}


def test_no_key_and_no_id_in_git():
    for f in ("nexus_upload.py", "nexus_gui.py", "nexus_files.py"):
        with open(os.path.join(nu.ROOT, "tools", f), encoding="utf-8") as t: text = t.read()
        assert not re.search(r"(?<!\d)8[4-9]\d{5}(?!\d)|160502\d+", text), f
    sample = nu.read_env(os.path.join(nu.ROOT, ".env.sample"))
    assert sample and not any(sample.values())


def test_paths_come_from_env():
    row = nu.Zip("ART", "Art", ["art"])
    row.settings({})
    assert row.look({}) == (nu.NOT_READY, "no NEXUS_ASSETS_REPO in .env")
    row.settings({"NEXUS_ASSETS_REPO": "R"})
    assert row.look({}) == (nu.NOT_READY, "no NEXUS_PATH_ART in .env")
    row.settings({"NEXUS_ASSETS_REPO": "R", "NEXUS_PATH_ART": "P"})
    assert (row.root, row.path) == ("R", "P")


def test_the_sample_names_every_file():
    import nexus_files
    want = {"NEXUS_API_KEY", "NEXUS_ASSETS_REPO"} | {"NEXUS_FILE_" + r.name for r in nexus_files.ROWS}
    want |= {"NEXUS_PATH_" + r.name for r in nexus_files.ROWS if isinstance(r, nu.Zip)}
    assert set(nu.read_env(os.path.join(nu.ROOT, ".env.sample"))) == want


def test_the_button_sends_the_ticked_files_one_at_a_time(monkeypatch):
    """Up to date files are left out, and one that fails does not stop the ones after it."""
    tk = pytest.importorskip("tkinter")
    import nexus_gui as gui
    try:
        root = tk.Tk()
    except tk.TclError:
        pytest.skip("no screen")
    sent, running, errors, made, bars = [], [], [], [], []

    class Row:
        def __init__(self, name): self.name = self.label = name
        halved = ()
        def size(self): return {"A": 3, "B": 2, "C": 1}[self.name] if self.name in "ABC" else 0

    class Item:
        def __init__(self, name, state): self.row, self.start, self.state, self.why, self.version, self.note, self.last = Row(name), state, state, "", "", "", None
        old = None
        def check(self, nx):
            self.state, self.why, self.version = nu.SAME if self.row.name in sent else self.start, "x", "2"
            self.last = {"version": "1", "uploaded_at": "2026-12-26"}
            return self
        def upload(self, nx, say, keep_old):
            assert not running
            running.append(1)
            nx.sent, nx.speed = self.row.size() / 2, 1
            say(0.5, "half")
            time.sleep(0.05)
            running.pop()
            if self.row.name == "B": raise RuntimeError("no luck")
            sent.append(self.row.name)

    monkeypatch.setattr(gui.messagebox, "askokcancel", lambda *a: True)
    monkeypatch.setattr(gui.messagebox, "showerror", lambda title, text: errors.append(text))
    w = gui.Window(root, nu.Nexus("k"), [Item("A", nu.NEW), Item("OLD", nu.SAME), Item("B", nu.NEW), Item("BAD", nu.NOT_READY), Item("C", nu.NEW)])

    def wait():
        end = time.time() + 10
        while (w.busy or not w.todo.empty()) and time.time() < end:
            root.update()
            time.sleep(0.01)
        root.update()

    try:
        wait()
        assert w.ticked == {"A", "B", "C"} and w.go["text"] == "Upload 3 files"
        real, real_all = w.say, w.say_all
        w.say = lambda s, t: (bars.append(t), real(s, t))
        w.say_all = lambda s, t: (bars.append(t), real_all(s, t))
        w.go.invoke()
        wait()
        assert sent == ["C", "A"] and w.ticked == {"B"} and len(errors) == 1 and "no luck" in errors[0]
        assert w.words["text"] == "Done: 2 of 3 uploaded"
        assert "B: 50%, half" in bars  # C (1 byte) is done, B (2) is half out, A (3) waits
        assert "All files: 33%, file 2 of 3, 0 of 0 MB, under a minute left" in bars
        assert w.all_words["text"] == ""
        # a click on the box ticks, a click on the name only shows the file
        for column, ticked in (("#1", set()), ("#2", set()), ("#1", {"B"})):
            x, y, wide, high = w.tree.bbox("B", column)
            w.click(type("E", (), {"x": x + wide // 2, "y": y + high // 2}))
            assert w.ticked == ticked, column
        # the button that makes what is missing
        assert w.ready["text"] == "Files are ready" and str(w.ready["state"]) == "disabled"
        w.items[3].old = "old"
        w.items[3].row.prepare = lambda say, stop: made.append("BAD") or setattr(w.items[3], "old", None)
        w.buttons()
        assert w.ready["text"] == "Get 1 file ready"
        w.ready.invoke()
        wait()
        assert made == ["BAD"]
    finally:
        root.destroy()


TOOL = '''import argparse, json, os, sys, time, zipfile
def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--pack"); ap.add_argument("--out"); ap.add_argument("--jobs"); a = ap.parse_args()
    if a.pack == "slow": time.sleep(60)
    if a.pack == "bad": sys.exit("missing file: x")
    out = os.path.join(a.out, a.pack + %r)
    with zipfile.ZipFile(out, "w") as z: z.writestr("a/b/c", %r)
    print("1/1 files")
'''
AIO = '''import os, sys, zipfile
def main():
    b = open(os.path.join(X2_DIR, "art", "a", "b", "c")).read()
    with zipfile.ZipFile(os.path.join(sys.argv[3], "all-x2.zip"), "w") as z: z.writestr("a/b/c", b)
'''


@pytest.fixture
def assets(tmp_path):
    for d in ("dist", "manifests", "tools"): (tmp_path / d).mkdir()
    for f, text in (("build_zip", TOOL % (".zip", "new")), ("halfsize", TOOL % ("-x2.zip", "half")), ("aio_zip", AIO)):
        (tmp_path / "tools" / (f + ".py")).write_text(text)
    crc = write_zip(tmp_path / "x.zip", {"a/b/c": "new"})[0]["crc"]
    for p in ("art", "slow", "bad"):
        (tmp_path / "manifests" / (p + ".json")).write_text(json.dumps({"zip": p + ".zip", "entries": [{"n": "a/b/c", "crc": crc, "s": 3}]}))
    return tmp_path


def item(assets, name, file, packs, halved=()):
    i = nu.Item(nu.Zip(name, name, packs, halved, path=str(assets / "dist" / file), root=str(assets)), "1")
    i.old = i.row.fault(nu.OLD_ZIP)
    return i


def test_old_zips_are_rebuilt(assets):
    write_zip(assets / "dist" / "art.zip", {"a/b/c": "old"})
    items = [item(assets, "ALL", "all-x2.zip", ["art", "art"], ["art"]), item(assets, "X4", "art.zip", ["art"]), item(assets, "X2", "art-x2.zip", ["art"], ["art"])]
    order = nu.build_order(items)
    assert [i.row.name for i in order] == ["X4", "X2", "ALL"]  # the all-in-one takes the x2 zip's files
    for i in order: i.row.prepare(lambda *a: None, threading.Event())
    read = lambda f: zipfile.ZipFile(assets / "dist" / f).read("a/b/c")
    assert (read("art.zip"), read("art-x2.zip"), read("all-x2.zip")) == (b"new", b"half", b"half")
    assert sorted(os.listdir(assets / "dist")) == ["all-x2.zip", "art-x2.zip", "art.zip"]
    for i in items: i.old = i.row.fault(nu.SAME)
    assert nu.build_order(items) == []
    items[2].old = "old"  # a new x2 zip makes the all-in-one old as well
    assert [i.row.name for i in nu.build_order(items)] == ["X2", "ALL"]


def test_a_failed_or_stopped_build_keeps_the_old_zip(assets):
    bad, slow = item(assets, "BAD", "bad.zip", ["bad"]), item(assets, "SLOW", "slow.zip", ["slow"])
    for i in (bad, slow): write_zip(i.row.path, {"a/b/c": "old"})
    with pytest.raises(RuntimeError, match="missing file: x"): bad.row.prepare(lambda *a: None, threading.Event())
    stop = threading.Event()
    threading.Timer(1, stop.set).start()
    start = time.time()
    with pytest.raises(nu.Stopped): slow.row.prepare(lambda *a: None, stop)
    assert time.time() - start < 20
    assert sorted(os.listdir(assets / "dist")) == ["bad.zip", "slow.zip"]
    assert zipfile.ZipFile(slow.row.path).read("a/b/c") == b"old"


def test_new_builds_are_downloaded(monkeypatch, tmp_path):
    monkeypatch.setattr(nu, "DOWNLOADS", str(tmp_path))
    row = nu.Release("W", "W", "me/it", "x")
    row.asset = {"name": "x.zip", "size": 3}
    assert row.fault(nu.SAME) is None and row.fault(nu.NEW)
    (tmp_path / "x.zip").write_bytes(b"abc")
    assert row.fault(nu.NEW) is None


def test_smallest_first(assets):
    items = [item(assets, n, n + ".zip", ["art"]) for n in ("big", "small")]
    write_zip(items[0].row.path, {"a": "x" * 99})
    write_zip(items[1].row.path, {"a": "x"})
    assert [i.row.name for i in nu.upload_order(items)] == ["small", "big"]


def test_a_waiting_description_is_used_once(monkeypatch, tmp_path):
    monkeypatch.setattr(nu, "NOTES", str(tmp_path / "notes.json"))
    (tmp_path / "notes.json").write_text('{"A": "Less flicker.", "B": "x"}')

    class Row:
        name = "A"
        look = lambda s, last: (nu.NEW, "")
        version = lambda s, last: "2"
        fault = lambda s, state: None

    class Net:
        last_version = lambda s, i: {"description": "old words", "uploaded_at": "", "version": "1"}

    assert nu.Item(Row(), "1").check(Net()).note == "Less flicker."
    nu.drop_note("A")
    assert nu.read_notes() == {"B": "x"}
    assert nu.Item(Row(), "1").check(Net()).note == "old words"


def test_waiting_descriptions_fit():
    import nexus_files
    notes = nu.read_notes()
    assert set(notes) <= {r.name for r in nexus_files.ROWS} and all(0 < len(t) <= 255 for t in notes.values())


def test_the_upload_says_how_far_it_is(nexus, tmp_path):
    nx, log = nexus
    size = PART * 2 + 5
    (tmp_path / "a.zip").write_bytes(b"x" * size)
    said = []
    nx.send(str(tmp_path / "a.zip"), lambda share, words: said.append((share, words)))
    shares = [s for s, w in said if "MB/s" in w]
    assert shares and shares[-1] == 1 and nx.sent == size and all(0 <= s <= 1 for s in shares)


def test_time_left():
    assert [nu.time_left(s, 1e6) for s in (1e6, 6e8, 9e9)] == ["under a minute left", "10 min left", "2 h 30 min left"]
    assert nu.time_left(5, 0) == "waiting"
