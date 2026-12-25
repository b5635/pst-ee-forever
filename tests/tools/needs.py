# SPDX-License-Identifier: GPL-2.0-or-later
"""What a tool test needs besides the repo, so a machine without it skips instead of failing (docs/TEST_GAPS.md row 4).

  import needs
  pytestmark = needs.game          # the whole file
  @needs.re_dumps                  # one test

A run with nothing here (CI, a cloud session) is green; on the dev PC everything runs as before. A missing Python
package is not a skip: install tests/tools/requirements.txt."""
import os

import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
GAME = r"C:\GOG Games\Planescape Torment - Enhanced Edition"  # = tools/ieres.py GAME
RE_DIR = os.path.join(ROOT, "resources", "re")

HAVE_GAME = os.path.exists(os.path.join(GAME, "chitin.key"))
# resources/re is git-ignored: the IDA dumps and their index exist only where tools/re_pipeline.sh ran
HAVE_RE = os.path.exists(os.path.join(RE_DIR, "lin", "dump", "verify.json")) and os.path.exists(
    os.path.join(RE_DIR, "win", "Torment.exe"))

game = pytest.mark.skipif(not HAVE_GAME, reason="needs the installed game (%s)" % GAME)
re_dumps = pytest.mark.skipif(not HAVE_RE, reason="needs the RE dumps in resources/re (tools/re_pipeline.sh)")


def skip_module_without_game():
    """For a test file that reads the game while it is imported."""
    if not HAVE_GAME:
        pytest.skip("needs the installed game (%s)" % GAME, allow_module_level=True)
