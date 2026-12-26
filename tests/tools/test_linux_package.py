# SPDX-License-Identifier: GPL-2.0-or-later
"""What goes into the Linux game's folder and release: the same files as on Windows (tools/linux/deploy.sh, package.sh)."""
import os
import re
import shutil
import subprocess
import sys
import tarfile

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


@pytest.mark.skipif(not sys.platform.startswith("linux") or not os.path.exists(os.path.join(BUILD, "pst_forever_config"))
                    or not os.path.exists(os.path.join(BUILD, "libpst_forever.so")) or not shutil.which("strip"),
                    reason="needs the Linux build (%s)" % BUILD)
def test_the_release(tmp_path):
    p = subprocess.run(["bash", os.path.join(ROOT, "tools", "linux", "package.sh"), "v9.8.7", BUILD, str(tmp_path)],
                       capture_output=True, text=True, timeout=300)
    assert p.returncode == 0, p.stderr
    file = tmp_path / "pst_forever-linux-v9.8.7.tar.gz"  # what the updater asks GitHub for
    assert os.listdir(tmp_path) == [file.name]
    with tarfile.open(file) as t:
        files = {m.name[2:]: m for m in t.getmembers() if m.isfile()}
    for f in ("libpst_forever.so", "pst_forever.sh", "pst_forever_config"):
        assert files[f].mode & 0o111, f
    assert {f.split("/")[0] for f in files} == {"libpst_forever.so", "pst_forever.sh", "pst_forever_config", "pst_forever", "override"}
    for f in ("pst_forever/COPYING", "pst_forever/licenses/zstd.txt", "pst_forever/lang/en_US/strings.tra",
              "pst_forever/assets/ui/options_ui.png", "pst_forever/mp/mp_ui.menu", "override/PFD20.BAM"):
        assert f in files, f
    # never in a release: BG2's voices, the heroes' art, the player's own settings
    assert not [f for f in files if "voicesets" in f or "assets/chargen/" in f or f.endswith(".ini")]
