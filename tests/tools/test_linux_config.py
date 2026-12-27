# SPDX-License-Identifier: GPL-2.0-or-later
"""The options window for the Linux game (pst_forever_config, src/config_tool/linux): its command line, its picture
without a display, an update from a package, and real clicks and keys on a virtual display (Xvfb, xdotool).
In WSL /tmp/.X11-unix is read-only: run it under tools/linux/pytest_wsl.sh."""
import os
import shutil
import struct
import subprocess
import sys
import tarfile
import time

import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
EXE = os.environ.get("PSTF_LINUX_CONFIG") or os.path.join(ROOT, "build-linux", "pst_forever_config")
pytestmark = pytest.mark.skipif(not sys.platform.startswith("linux") or not os.path.exists(EXE),
                                reason="needs the Linux build with X11, Cairo and Pango (%s)" % EXE)
LUA = "SetPrivateProfileString('Game Options','Always Run','0')\n"


class Install:
    def __init__(self, tmp):
        self.game, self.home = tmp / "game", tmp / "home"
        docs = self.home / "Planescape Torment - Enhanced Edition"
        for d in (self.game / "pst_forever" / "assets" / "lighting" / "AR0202", docs):
            d.mkdir(parents=True)
        (self.game / "Torment").write_text("not the game")
        (self.game / "pst_forever" / "assets" / "lighting" / "AR0202" / "lights.txt").write_text("")
        self.lua = docs / "Baldur.lua"
        self.lua.write_text(LUA)
        self.ini = self.game / "pst_forever" / "pst_forever.ini"
        self.env = {k: v for k, v in os.environ.items() if k not in ("DISPLAY", "PSTF_FAKE_VERSION")}
        self.env.update(HOME=str(self.home), XDG_DATA_HOME=str(self.home), LC_ALL="C.UTF-8")

    def run(self, *args):
        return subprocess.run([EXE, "--game", str(self.game), *args], env=self.env, capture_output=True, text=True, timeout=60)

    def value(self, section, key):
        here = ""
        for line in self.ini.read_text(encoding="utf-8").splitlines():
            if line.startswith("["):
                here = line.strip("[] ")
            elif here == section and line.split("=")[0].strip() == key:
                return line.split("=", 1)[1].split(";")[0].strip()


@pytest.fixture
def inst(tmp_path):
    return Install(tmp_path)


def test_set_writes_the_ini(inst):
    assert inst.run("--upgrade").returncode == 0
    assert inst.value("tbc", "enabled") == "1"
    p = inst.run("--set", "tbc.enabled=0", "--set", "lighting.shadow_burning_strength=55")
    assert p.returncode == 0, p.stdout + p.stderr
    assert (inst.value("tbc", "enabled"), inst.value("lighting", "shadow_burning_strength")) == ("0", "55")


def test_finds_and_changes_baldur_lua(inst):
    assert str(inst.lua) in inst.run("--where-lua").stdout.replace("\\", "/")
    p = inst.run("--lua", "Game Options/Always Run=1")
    assert p.returncode == 0, p.stdout + p.stderr
    assert "'Always Run','1'" in inst.lua.read_text().replace('"', "'").replace(", ", ",")


def test_says_the_game_is_another_build(inst):
    p = inst.run("--check")
    assert p.returncode == 5 and "Torment" in p.stdout


def colours(bmp):
    b = bmp.read_bytes()
    at, = struct.unpack_from("<I", b, 10)
    w, h = struct.unpack_from("<ii", b, 18)
    return w, abs(h), len({b[i:i + 3] for i in range(at, len(b) - 4, 4 * 7)})


def first_switch(inst):
    """y of the first switch that is on (green) on the combat page: a warning at the top moves the page down."""
    shot = inst.home / "at.bmp"
    assert inst.run("--shot", str(shot), "--page", "combat", "--theme", "dark").returncode == 0
    b = shot.read_bytes()
    at, = struct.unpack_from("<I", b, 10)
    w, h = struct.unpack_from("<ii", b, 18)

    def green(y):
        row = h - 1 - y if h > 0 else y
        blue, g, red = b[at + (row * w + 1100) * 4:][:3]
        return g > 140 and g > red + 50 and g > blue + 10
    ys = [y for y in range(90, 690) if green(y)]
    return next(y for y in ys if y + 20 in ys) + 13


def test_picture_without_a_display(inst):
    seen = {}
    for theme in ("dark", "light"):
        p = inst.run("--shot", str(inst.home / "shot.bmp"), "--page", "combat", "--theme", theme)
        assert p.returncode == 0, p.stderr
        w, h, n = colours(inst.home / "shot.bmp")
        assert (w, h) == (1180, 760) and n > 60, "an empty picture: %d colours" % n
        seen[theme] = (inst.home / "shot.bmp").read_bytes()
    assert seen["dark"] != seen["light"]


def test_no_display_is_an_error_not_a_crash(inst):
    p = inst.run()
    assert p.returncode >= 0 and "no display" in p.stderr


def test_installs_a_package(inst, tmp_path):
    src = tmp_path / "pkg"
    (src / "pst_forever" / "sounds").mkdir(parents=True)
    (src / "libpst_forever.so").write_text("new library")
    (src / "pst_forever" / "sounds" / "x.wav").write_text("new sound")
    (src / "chitin.key").write_text("not ours")
    (inst.game / "libpst_forever.so").write_text("old library")
    (inst.game / "chitin.key").write_text("the game's")
    with tarfile.open(tmp_path / "p.tar.gz", "w:gz") as t:
        for f in src.iterdir():
            t.add(f, f.name)
    p = inst.run("--install-zip", str(tmp_path / "p.tar.gz"))
    if p.returncode == 4 and "Close the game" in p.stdout:
        pytest.skip("a game runs on this machine")
    assert p.returncode == 0, p.stdout + p.stderr
    assert (inst.game / "libpst_forever.so").read_text() == "new library"
    assert (inst.game / "pst_forever" / "sounds" / "x.wav").read_text() == "new sound"
    assert (inst.game / "chitin.key").read_text() == "the game's"


SEVENZIP = shutil.which("7zz") or shutil.which("7z")


@pytest.mark.skipif(not SEVENZIP, reason="needs 7-Zip (7zz or 7z) to make the package")
def test_installs_a_7z_package(inst, tmp_path):
    """The release is a .7z (tools/linux/package.sh): GNU tar can't read it, the window's own decoder can, and the start
    script comes out executable."""
    src = tmp_path / "pkg"
    (src / "pst_forever" / "sounds").mkdir(parents=True)
    (src / "libpst_forever.so").write_text("new library")
    (src / "pst_forever.sh").write_text("#!/bin/sh\n")
    os.chmod(src / "pst_forever.sh", 0o755)
    (src / "pst_forever" / "sounds" / "x.wav").write_text("new sound")
    (inst.game / "libpst_forever.so").write_text("old library")
    subprocess.run([SEVENZIP, "a", "-t7z", "-m0=lzma2", "-bd", "-bso0", str(tmp_path / "p.7z"), "."], cwd=src, check=True)
    p = inst.run("--install-zip", str(tmp_path / "p.7z"))
    if p.returncode == 4 and "Close the game" in p.stdout:
        pytest.skip("a game runs on this machine")
    assert p.returncode == 0, p.stdout + p.stderr
    assert (inst.game / "libpst_forever.so").read_text() == "new library"
    assert (inst.game / "pst_forever" / "sounds" / "x.wav").read_text() == "new sound"
    assert os.stat(inst.game / "pst_forever.sh").st_mode & 0o777 == 0o755


@pytest.fixture
def display(inst):
    if not (shutil.which("Xvfb") and shutil.which("xdotool")):
        pytest.skip("needs Xvfb and xdotool")
    r, w = os.pipe()
    x = subprocess.Popen(["Xvfb", "-displayfd", str(w), "-screen", "0", "1400x900x24", "-nolisten", "tcp"], pass_fds=(w,),
                         stderr=subprocess.DEVNULL)
    os.close(w)
    with os.fdopen(r) as f:
        inst.env["DISPLAY"] = ":" + f.readline().strip()
    yield inst
    x.terminate()
    x.wait(10)


class Hand:
    def __init__(self, inst):
        self.env = inst.env
        self.app = subprocess.Popen([EXE, "--game", str(inst.game), "--page", "combat", "--theme", "dark"], env=inst.env)
        self.window = self.wait(lambda: self.windows() or None)[0]
        time.sleep(1)
        self.do("windowfocus", self.window)

    def do(self, *args):
        return subprocess.run(["xdotool", *map(str, args)], env=self.env, capture_output=True, text=True, timeout=20).stdout

    def windows(self):
        return self.do("search", "--onlyvisible", "--class", "pst_forever_config").split()

    def wait(self, what, seconds=15):
        end = time.time() + seconds
        while time.time() < end:
            got = what()
            if got:
                return got
            time.sleep(0.1)
        raise AssertionError("nothing happened in %d s" % seconds)

    def click(self, x, y):
        self.do("mousemove", "--window", self.window, x, y)
        time.sleep(0.15)
        self.do("click", 1)
        time.sleep(0.3)


def test_clicks_and_keys(display):
    display.run("--upgrade")
    display.run("--set", "tbc.enabled=1", "--set", "tbc.start_radius=450")
    top = first_switch(display)
    h = Hand(display)
    try:
        h.click(1062, top + 107)  # "A fight starts this close" (no preview clips here): type a value
        h.do("key", "ctrl+a")
        h.do("type", "600")
        h.do("key", "Return")
        time.sleep(0.3)
        h.click(1110, top)  # Turn-based combat off
        h.click(1003, 728)  # Save
        h.wait(lambda: display.value("tbc", "enabled") == "0")
        assert display.value("tbc", "start_radius") == "600"
        h.click(1110, top)  # on again, then close without saving: it asks
        h.click(1116, 728)
        ask = h.wait(lambda: [w for w in h.windows() if w != h.window])[0]
        h.do("windowfocus", ask)
        h.do("key", "Return")  # Yes
        assert h.app.wait(10) == 0
        assert display.value("tbc", "enabled") == "1"
    finally:
        if h.app.poll() is None:
            h.app.kill()
