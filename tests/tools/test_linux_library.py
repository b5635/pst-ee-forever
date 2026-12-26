# SPDX-License-Identifier: GPL-2.0-or-later
"""The built libpst_forever.so, loaded with LD_PRELOAD the way tools/linux/pst_forever.sh does it. Needs a Linux build
(cmake -S . -B build-linux && cmake --build build-linux); PSTF_LINUX_LIB names another one."""
import os
import re
import shutil
import subprocess
import sys

import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
LIB = os.environ.get("PSTF_LINUX_LIB") or os.path.join(ROOT, "build-linux", "libpst_forever.so")
pytestmark = pytest.mark.skipif(not sys.platform.startswith("linux") or not os.path.exists(LIB),
                                reason="needs the Linux build (%s)" % LIB)
# The newest versions the game itself asks for (readelf -V Torment): who can start the game can load the library.
GAME_GLIBC = (2, 38)


def readelf(*args):
    return subprocess.run(["readelf", "-W", *args, LIB], capture_output=True, text=True, check=True).stdout


def run(cmd, cwd, **env):
    e = dict(os.environ, **env)
    return subprocess.run(cmd, cwd=cwd, env=e, capture_output=True, text=True, timeout=60)


@pytest.fixture
def game(tmp_path):
    """A folder with a harmless program called Torment, the library and the start script."""
    shutil.copy(shutil.which("env"), tmp_path / "Torment")
    shutil.copy(LIB, tmp_path / "libpst_forever.so")
    script = open(os.path.join(ROOT, "tools", "linux", "pst_forever.sh"), encoding="utf-8", newline="").read()
    (tmp_path / "pst_forever.sh").write_text(script.replace("\r", ""))
    return tmp_path


def test_only_the_entry_is_exported():
    names = [f[7] for f in (line.split() for line in readelf("--dyn-syms").splitlines())
             if len(f) == 8 and f[4] in ("GLOBAL", "WEAK") and f[6] != "UND"]
    assert names == ["__libc_start_main"]


def test_needs_nothing_newer_than_the_game():
    versions = readelf("-V")
    glibc = {tuple(map(int, v.split("."))) for v in re.findall(r"GLIBC_([\d.]+)", versions)}
    assert glibc and max(glibc) <= GAME_GLIBC
    needed = set(re.findall(r"NEEDED.*\[(.+?)\]", readelf("-d")))
    assert needed <= {"libc.so.6", "libm.so.6", "ld-linux-x86-64.so.2"}


def test_other_programs_run_untouched(tmp_path):
    exe = shutil.copy(shutil.which("env"), tmp_path / "NotTorment")
    p = run([exe, "echo", "hi"], tmp_path, LD_PRELOAD=LIB)
    assert (p.returncode, p.stdout, p.stderr) == (0, "hi\n", "")
    assert not (tmp_path / "pst_forever").exists()
    p = run(["sh", "-c", "exit 7"], tmp_path, LD_PRELOAD=LIB)
    assert p.returncode == 7


def test_another_torment_starts_without_the_mod(game):
    p = run(["sh", str(game / "pst_forever.sh"), "echo", "played"], "/")
    assert (p.returncode, p.stdout, p.stderr) == (0, "played\n", "")
    log = (game / "pst_forever" / "logs" / "pst_forever.log").read_text()
    assert "pst_forever for Linux " in log
    assert re.search(r"version guard: Torment sha256 [0-9a-f]{64} is not the supported 3\.2\.2\.0 build; nothing installed", log)
    assert "installed at" not in log and not (game / "pst_forever" / "pst_forever.ini").exists()


def test_start_script_keeps_other_preloads_and_arguments(game):
    p = run(["sh", str(game / "pst_forever.sh"), "A=x y", "sh", "-c", 'echo "$A|$LD_PRELOAD"; pwd'], "/", LD_PRELOAD="")
    assert p.stdout == "x y|%s/libpst_forever.so\n%s\n" % (game, game)
    other = str(game / "other.so")
    shutil.copy(LIB, other)
    p = run(["sh", str(game / "pst_forever.sh"), "sh", "-c", 'echo "$LD_PRELOAD"'], "/", LD_PRELOAD=other)
    assert p.stdout == "%s/libpst_forever.so:%s\n" % (game, other)


def test_start_script_without_the_library(game):
    os.remove(game / "libpst_forever.so")
    p = run(["sh", str(game / "pst_forever.sh"), "echo", "plain"], "/")
    assert p.returncode == 0 and p.stdout == "plain\n" and "libpst_forever.so is missing" in p.stderr


def test_runs_wherever_the_game_runs():
    """The game asks for glibc 2.38; a library built on a newer system could ask for more and would not load."""
    p = run(["objdump", "-T", LIB], "/")
    assert p.returncode == 0, p.stderr
    need = {tuple(map(int, v.split("."))) for v in re.findall(r"GLIBC_(\d+(?:\.\d+)+)", p.stdout)}
    assert need and max(need) <= (2, 38), max(need)
    assert "GLIBCXX_" not in p.stdout  # libstdc++ is inside


def test_deploy_and_remove(tmp_path):
    (tmp_path / "Torment").write_text("")
    (tmp_path / "build").mkdir()
    shutil.copy(LIB, tmp_path / "build" / "libpst_forever.so")
    src = open(os.path.join(ROOT, "tools", "linux", "deploy.sh"), encoding="utf-8", newline="").read()
    sh = tmp_path / "root" / "tools" / "linux"
    sh.mkdir(parents=True)
    (sh / "deploy.sh").write_text(src.replace("\r", ""))
    shutil.copy(os.path.join(ROOT, "tools", "linux", "pst_forever.sh"), sh)
    p = run(["sh", str(sh / "deploy.sh"), str(tmp_path), str(tmp_path / "build")], "/")
    assert p.returncode == 0, p.stderr
    assert os.access(tmp_path / "pst_forever.sh", os.X_OK) and b"\r" not in (tmp_path / "pst_forever.sh").read_bytes()
    assert (tmp_path / "libpst_forever.so").read_bytes() == open(LIB, "rb").read()
    p = run(["sh", str(sh / "deploy.sh"), "--remove", str(tmp_path)], "/")
    assert p.returncode == 0 and sorted(os.listdir(tmp_path)) == ["Torment", "build", "override", "pst_forever", "root"]  # the mod's folder (ini, logs, art) stays
    assert os.listdir(tmp_path / "override") == []
    p = run(["sh", str(sh / "deploy.sh"), str(tmp_path / "root")], "/")
    assert p.returncode == 1 and "no Torment" in p.stderr
