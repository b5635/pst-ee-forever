# SPDX-License-Identifier: GPL-2.0-or-later
"""The swarm survey (tools/swarm_scan.py) uses swarm.h's limits and reads the CREs the rules were picked from."""
import os, re, subprocess, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import needs  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def test_limits_match_the_header():
  h = open(os.path.join(ROOT, "src", "modules", "tbc", "swarm.h"), encoding="utf8").read()
  t = open(os.path.join(ROOT, "tools", "swarm_scan.py"), encoding="utf8").read()
  want = [re.search(rf"{k} = (\d+);", h)[1] for k in ("kSwarmHpPercent", "kSwarmVerminHp", "kSwarmXpPerHp", "kSwarmXpFloor", "kSwarmXpCap")]
  assert re.search(r"XP_CAP = (\d+), (\d+), (\d+), (\d+), (\d+)", t).groups() == tuple(want)


@needs.game
def test_known_groups():
  out = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", "swarm_scan.py"), "groups"], capture_output=True, text=True).stdout
  rows = {}
  for l in out.splitlines():
    m = re.match(r"\s*(\S+) (\S+)\s+\d+ of\s+\d+\s+(.*?)\s+cls ", l)
    rows[(m[2], m[3])] = m[1]
  assert rows[("AR3005A", "Cranium Rat")] == "any"
  assert rows[("AR0108", "Cranium Rat")] == "any*"      # the rat with spells among them acts alone
  assert rows[("AR1700", "Lesser Vargouille")] == "37"  # its one innate is no spell book
  assert rows[("AR0901", "Curst Guard")] == "92"
  assert rows[("AR0901", "Gehreleth")] == "alone"
