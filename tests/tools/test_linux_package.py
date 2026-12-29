# SPDX-License-Identifier: GPL-2.0-or-later
"""What goes into the Linux game's folder and release: the same files as on Windows (tools/linux/deploy.sh, package.sh)."""
import os
import re
import shutil
import subprocess
import sys

import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def read(*path):
    with open(os.path.join(ROOT, *path), encoding="utf-8-sig") as f:
        return f.read()


def test_the_same_data_as_on_windows():
    """A data file added to deploy.ps1 or package.ps1 has to go to Linux too."""
    windows = set()
    for script in ("deploy.ps1", "package.ps1"):
        code = "\n".join(line.split("  # ")[0] for line in read("tools", script).splitlines() if not line.startswith("#"))
        windows |= {p.replace("\\", "/").rstrip("/*") for p in re.findall(r"'data\\([^']+)'", code)}
    linux = {p.replace('"', "").rstrip("/*") for p in re.findall(r'\$d"?/([^\s"]*"?[^\s]*)', read("tools", "linux", "deploy.sh"))}
    linux |= {p.rsplit("/", 1)[0] for p in linux if "*" in p}
    assert len(windows) > 20
    missing = {w for w in windows if re.sub(r"/\*\.\w+$", "", w) not in linux and w not in linux}
    assert missing == {"pst_forever.ini"}  # the library carries it and writes it at the first start


BUILD = os.environ.get("PSTF_LINUX_BUILD") or os.path.join(ROOT, "build-linux")


SEVENZIP = shutil.which("7zz") or shutil.which("7z")


def listing(archive):
    """name -> (Unix permissions, is a folder) of every entry, from 7-Zip's own technical listing."""
    out = subprocess.run([SEVENZIP, "l", "-slt", str(archive)], capture_output=True, text=True, check=True).stdout
    entries, name = {}, None
    for line in out.split("----------", 1)[1].splitlines():
        if line.startswith("Path = "):
            name = line[7:]
        elif line.startswith("Attributes = ") and name is not None:
            unix = line.split()[-1]  # e.g. -rwxr-xr-x
            mode = sum(1 << (8 - i) for i, c in enumerate(unix[1:10]) if c != "-") if len(unix) == 10 else 0
            entries[name] = (mode, unix.startswith("d"))
    return entries


@pytest.mark.skipif(not sys.platform.startswith("linux") or not os.path.exists(os.path.join(BUILD, "pst_forever_config"))
                    or not os.path.exists(os.path.join(BUILD, "libpst_forever.so")) or not shutil.which("strip") or not SEVENZIP,
                    reason="needs the Linux build (%s) and 7-Zip" % BUILD)
def test_the_release(tmp_path):
    out = tmp_path / "out"
    p = subprocess.run(["bash", os.path.join(ROOT, "tools", "linux", "package.sh"), "v9.8.7", BUILD, str(out)],
                       capture_output=True, text=True, timeout=300)
    assert p.returncode == 0, p.stderr
    file = out / "pst_forever-linux-v9.8.7.7z"  # what the updater asks GitHub for
    assert os.listdir(out) == [file.name]
    files = {n: m for n, (m, folder) in listing(file).items() if not folder}
    for f in ("libpst_forever.so", "pst_forever.sh", "pst_forever_config"):
        assert files[f] & 0o111, f
    assert {f.split("/")[0] for f in files} == {"libpst_forever.so", "pst_forever.sh", "pst_forever_config", "pst_forever", "override"}
    for f in ("pst_forever/COPYING", "pst_forever/licenses/zstd.txt", "pst_forever/licenses/lzma.txt",
              "pst_forever/lang/en_US/strings.tra", "pst_forever/assets/ui/options_ui.png", "pst_forever/mp/mp_ui.menu",
              "override/PFD20.BAM", "override/PFEJAR.ITM"):
        assert f in files, f
    # never in a release: BG2's voices, the heroes' art, the player's own settings
    assert not [f for f in files if "voicesets" in f or "assets/chargen/" in f or f.endswith(".ini")]

    # The updater's own decoder unpacks the real thing (its filters too: BCJ2 on the programs, Delta on the sounds).
    game = tmp_path / "game"
    (game / "pst_forever").mkdir(parents=True)
    (game / "Torment").write_text("not the game")
    env = {k: v for k, v in os.environ.items() if k not in ("DISPLAY", "PSTF_FAKE_VERSION")}
    env.update(HOME=str(tmp_path), XDG_DATA_HOME=str(tmp_path), LC_ALL="C.UTF-8")
    p = subprocess.run([os.path.join(BUILD, "pst_forever_config"), "--game", str(game), "--install-zip", str(file)],
                       env=env, capture_output=True, text=True, timeout=120)
    if p.returncode == 4 and "Close the game" in p.stdout:
        pytest.skip("a game runs on this machine")
    assert p.returncode == 0, p.stdout + p.stderr
    for f in ("pst_forever.sh", "pst_forever_config"):
        assert os.stat(game / f).st_mode & 0o777 == 0o755, f
    installed = {os.path.relpath(os.path.join(d, n), game) for d, _, ns in os.walk(game) for n in ns}
    missing = {f for f in files if f not in installed}
    assert not missing, sorted(missing)[:5]
