# SPDX-License-Identifier: GPL-2.0-or-later
"""The window of nexus_upload.py: what is out of date on Nexus Mods, and a button that uploads it. Start it with nexus_upload.bat.

  python -I tools/nexus_gui.py [--shot OUT.png]    --shot: a picture of the window once it has checked everything, then close (needs Pillow)
"""
import os, queue, sys, threading, tkinter as tk
from tkinter import messagebox, ttk

sys.path.append(os.path.dirname(os.path.abspath(__file__)))  # last: tools/re.py must not hide Python's re
import nexus_upload as nu  # noqa: E402

WORDS = {nu.NEW: "New version ready", nu.SAME: "Up to date", nu.NOT_READY: "Not ready", nu.OLD_ZIP: "Zip needs a rebuild"}
COLOURS = {nu.NEW: "#0b6b2e", nu.SAME: "#555555", nu.NOT_READY: "#a33c00", nu.OLD_ZIP: "#a33c00"}


class Window:
    def __init__(self, root, nx, items):
        self.root, self.nx, self.items, self.ticked, self.busy, self.todo = root, nx, items, set(), False, queue.Queue()
        self.shown = None
        root.title("Upload to Nexus Mods - PST Forever and Encounters")
        root.geometry("1120x860")
        root.minsize(820, 440)
        ttk.Style().configure("Treeview", rowheight=26)
        box = ttk.Frame(root, padding=12)
        box.pack(fill="both", expand=True)
        ttk.Label(box, text="Files with a new version are ticked, and Upload sends them one at a time, smallest first. "
                            "Click a file to change its version or description.").pack(anchor="w", pady=(0, 6))
        self.tree = ttk.Treeview(box, columns=("tick", "file", "there", "here", "state", "why"), show="headings", height=20)
        for c, t, w in (("tick", "", 44), ("file", "File", 230), ("there", "On Nexus", 170), ("here", "New one", 130), ("state", "Status", 150), ("why", "Why", 330)):
            self.tree.heading(c, text=t, anchor="w")
            self.tree.column(c, width=w, minwidth=w if c != "why" else 150, stretch=c == "why", anchor="center" if c == "tick" else "w")
        for s, c in COLOURS.items():
            self.tree.tag_configure(s, foreground=c)
        self.tree.pack(fill="both", expand=True)
        for i in items:
            self.tree.insert("", "end", iid=i.row.name)
        self.tree.bind("<ButtonRelease-1>", self.click)
        self.tree.bind("<space>", lambda e: self.flip(self.tree.focus()))
        self.tree.bind("<<TreeviewSelect>>", lambda e: self.show())
        form = ttk.Frame(box)
        form.pack(fill="x", pady=(10, 0))
        form.columnconfigure(1, weight=1)
        ttk.Label(form, text="Version").grid(row=0, column=0, sticky="w", padx=(0, 10))
        self.version = ttk.Entry(form, width=16)
        self.version.grid(row=0, column=1, sticky="w")
        ttk.Label(form, text="Description").grid(row=1, column=0, sticky="nw", padx=(0, 10), pady=(6, 0))
        self.note = tk.Text(form, height=3, wrap="word", font="TkDefaultFont")
        self.note.grid(row=1, column=1, sticky="ew", pady=(6, 0))
        self.archive = tk.BooleanVar(value=True)
        ttk.Checkbutton(form, text="Archive the version it replaces", variable=self.archive).grid(row=2, column=1, sticky="w", pady=(6, 0))
        far = ttk.Frame(box)
        far.pack(fill="x", pady=(10, 0))
        far.columnconfigure(1, weight=1)
        self.bar, self.all_bar = (ttk.Progressbar(far, length=260, maximum=1) for _ in range(2))
        self.words, self.all_words = ttk.Label(far, text=""), ttk.Label(far, text="")
        for y, (bar, words) in enumerate(((self.bar, self.words), (self.all_bar, self.all_words))):
            bar.grid(row=y, column=0, pady=2)
            words.grid(row=y, column=1, sticky="w", padx=10)
        self.all_bar.grid_remove()
        low = ttk.Frame(box)
        low.pack(fill="x", pady=(10, 0))
        self.go = ttk.Button(low, text="Upload", width=16, command=self.upload)
        self.go.pack(side="right")
        self.again = ttk.Button(low, text="Check again", command=self.check)
        self.again.pack(side="right", padx=8)
        self.ready = ttk.Button(low, text="Files are ready", width=20, command=self.prepare)
        self.ready.pack(side="right")
        self.halt = ttk.Button(low, text="Stop", command=self.stop)
        self.halt.pack(side="right", padx=8)
        root.protocol("WM_DELETE_WINDOW", self.close)
        self.fill()
        self.root.after(100, self.pump)
        self.check()

    # the worker thread never touches the window: it puts calls into the queue
    def pump(self):
        while not self.todo.empty():
            self.todo.get()()
        self.root.after(100, self.pump)

    def work(self, job):
        self.busy = True
        self.nx.stop.clear()
        self.buttons()

        def run():
            try:
                job()
            finally:
                self.todo.put(self.rest)

        threading.Thread(target=run, daemon=True).start()

    def rest(self):
        self.busy = False
        self.buttons()

    def buttons(self):
        n = len(self.ticked)
        self.go["text"] = f"Upload {n} file{'s' * (n != 1)}" if n else "Upload"
        self.go["state"] = "disabled" if self.busy or not self.ticked else "normal"
        n = len(nu.build_order(self.items))
        self.ready["text"] = f"Get {n} file{'s' * (n != 1)} ready" if n else "Files are ready"
        self.ready["state"] = "disabled" if self.busy or not n else "normal"
        self.again["state"] = "disabled" if self.busy else "normal"
        self.halt["state"] = "normal" if self.busy else "disabled"

    def say(self, share, words):
        self.todo.put(lambda: (self.bar.configure(value=share), self.words.configure(text=words)))

    def say_all(self, share, words):
        """The second bar: all ticked files together. No words = away with it."""
        self.todo.put(lambda: (self.all_bar.grid() if words else self.all_bar.grid_remove(), self.all_bar.configure(value=share),
                               self.all_words.configure(text=words)))

    def fill(self):
        for i in self.items:
            n, here = i.row.name, f"{i.version}  ({i.row.size() / 1e6:,.0f} MB)" if i.last and i.state == nu.NEW else ""
            there = f"{i.last['version']}  ({i.last['uploaded_at'][:10]})" if i.last else ""
            self.tree.item(n, tags=(i.state,), values=("☑" if n in self.ticked else "☐" if i.state in (nu.NEW, nu.SAME) else "", i.row.label,
                                                       there, here, WORDS[i.state] if i.why else "", i.why))
        self.buttons()

    def item(self, name):
        return next((i for i in self.items if i.row.name == name), None)

    def keep(self):
        """What was typed goes to the row it was typed for."""
        if self.shown and not self.busy:
            self.shown.version, self.shown.note = self.version.get().strip(), self.note.get("1.0", "end").strip()

    def show(self):
        self.keep()
        self.shown = self.item(self.tree.focus())
        self.version.delete(0, "end")
        self.note.delete("1.0", "end")
        if self.shown:
            self.version.insert(0, self.shown.version)
            self.note.insert("1.0", self.shown.note)
        self.fill()

    def click(self, e):
        if self.tree.identify_region(e.x, e.y) == "cell" and self.tree.identify_column(e.x) == "#1":
            self.flip(self.tree.identify_row(e.y))

    def flip(self, name):
        i = self.item(name)
        if i and not self.busy and i.state in (nu.NEW, nu.SAME):
            self.ticked ^= {name}
            self.fill()

    def check(self):
        self.shown = None
        self.version.delete(0, "end")
        self.note.delete("1.0", "end")
        self.say(0, "Checking Nexus Mods...")

        def job():
            nu.check_all(self.nx, self.items)

            def ready():
                self.ticked = {i.row.name for i in self.items if i.state == nu.NEW}
                n = len(self.ticked)
                self.words["text"] = "Everything is up to date" if not n and all(i.state == nu.SAME for i in self.items) else \
                    f"{n} new version{'s' * (n != 1)} ready" if n else "Nothing is ready to upload"
                self.fill()
                if n:
                    first = next(i.row.name for i in self.items if i.row.name in self.ticked)
                    self.tree.focus(first)
                    self.tree.selection_set(first)

            self.todo.put(ready)

        self.work(job)

    def prepare(self):
        """Rebuilds the zips with old art and downloads the new builds, then looks at everything again."""
        go = nu.build_order(self.items)

        def job():
            failed = []
            for n, i in enumerate(go, 1):
                head = f"{i.row.label} ({n} of {len(go)}): "
                self.say(0, head + "starting")
                try:
                    i.row.prepare(lambda share, words, head=head: self.say(share, head + words), self.nx.stop)
                except nu.Stopped:
                    self.todo.put(lambda i=i: self.root.after(200, self.check))
                    return
                except Exception as e:
                    failed.append(f"{i.row.label}: {e}")
            if failed:
                self.todo.put(lambda: messagebox.showerror("Upload to Nexus Mods", "Not ready:\n\n" + "\n\n".join(failed)))
            self.todo.put(lambda: self.root.after(200, self.check))

        self.work(job)

    def upload(self):
        self.keep()
        self.fill()
        go = nu.upload_order(i for i in self.items if i.row.name in self.ticked)
        lines = "\n".join(f"{i.row.label}: version {i.version}, {i.row.size() / 1e6:,.0f} MB" for i in go)
        old = "The versions they replace are archived." if self.archive.get() else "The versions they replace stay on the page."
        if not go or not messagebox.askokcancel("Upload to Nexus Mods", f"{lines}\n\nPlayers can download them as soon as each one is up. {old}"):
            return
        keep_old = not self.archive.get()
        total = sum(i.row.size() for i in go) or 1

        def job():
            failed = []
            for n, i in enumerate(go, 1):
                self.nx.sent = self.nx.speed = 0
                before = sum(j.row.size() for j in go[:n - 1])

                def say(share, words, i=i, n=n, before=before):
                    self.say(share, f"{i.row.label}: {100 * share:.0f}%, {words}")
                    out = before + self.nx.sent
                    left = ", " + nu.time_left(total - out, self.nx.speed) if self.nx.speed else ""
                    self.say_all(out / total, f"All files: {100 * out / total:.0f}%, file {n} of {len(go)}, {out / 1e6:,.0f} of {total / 1e6:,.0f} MB{left}")

                say(0, "starting")
                try:
                    i.upload(self.nx, say, keep_old)
                except nu.Stopped:
                    self.say_all(0, "")
                    self.say(0, f"Stopped. {i.row.label} was not uploaded.")
                    return
                except Exception as e:
                    failed.append(f"{i.row.label}: {e}")
                    continue
                i.check(self.nx)
                self.ticked.discard(i.row.name)
                self.todo.put(self.fill)
            self.say_all(0, "")
            self.say(1, f"Done: {len(go) - len(failed)} of {len(go)} uploaded")
            if failed:
                self.todo.put(lambda: messagebox.showerror("Upload to Nexus Mods", "Not uploaded:\n\n" + "\n\n".join(failed)))

        self.work(job)

    def stop(self):
        self.nx.stop.set()
        self.words["text"] = "Stopping after the parts on their way..."

    def close(self):
        if not self.busy or self.words["text"].startswith("Checking") or \
                messagebox.askokcancel("Upload to Nexus Mods", "Something is still running. Close anyway? The file it is on won't be finished."):
            self.nx.stop.set()
            self.root.destroy()


def main():
    root = tk.Tk()
    try:
        nx, items = nu.load()
    except Exception as e:
        root.withdraw()
        messagebox.showerror("Upload to Nexus Mods", str(e))
        return
    w = Window(root, nx, items)
    if "--shot" in sys.argv:
        from PIL import ImageGrab

        def shot():
            if w.busy or not w.todo.empty():
                return root.after(300, shot)
            root.attributes("-topmost", True)
            root.update()
            x, y = root.winfo_rootx(), root.winfo_rooty()
            root.after(400, lambda: (ImageGrab.grab((x, y, x + root.winfo_width(), y + root.winfo_height())).save(sys.argv[sys.argv.index("--shot") + 1]), root.destroy()))

        root.after(600, shot)
    root.mainloop()


if __name__ == "__main__":
    if sys.platform == "win32":
        import ctypes
        ctypes.windll.shcore.SetProcessDpiAwareness(1)
    main()
