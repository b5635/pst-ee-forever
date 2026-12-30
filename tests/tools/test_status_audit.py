# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/status_audit.py: names shown twice and icons that are missing, from log lines."""
import importlib.util
import os

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
spec = importlib.util.spec_from_file_location("status_audit", os.path.join(ROOT, "tools", "status_audit.py"))
sa = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sa)


ICON = "status_audit: icon 880088 SPWI408 r4 buff"


def one(*lines):
  casts = sa.parse(["status_audit: BEGIN SPWI408 self Shroud of Shadows", *lines, "status_audit: END SPWI408 cast"])
  assert len(casts) == 1
  return sa.judge(casts[0])


def test_a_name_shown_twice_over_one_creature():
  n = 'tbc: name over 880088 shown: "Shroud of Shadows"'
  assert one(n, ICON) == []
  assert one(n) == ["NOICON of its own on anyone"]  # Guardian Mantle beside a Globe
  assert one(n, n, ICON) == ['TWICE "Shroud of Shadows" x2 over 880088']
  assert not [p for p in one(n, 'tbc: name over 890089 shown: "Shroud of Shadows"') if "TWICE" in p]
  assert one(n, 'tbc: name over 880088 ends: "Shroud of Shadows"', ICON) == []


def test_a_timed_effect_needs_the_spells_icon():
  e = "status_audit: effect 880088 0:300"
  assert one(e) == ["NOICON on 880088 (effects 0:300)"]
  assert one(e, "status_audit: icon 880088 SPWI408 r4 buff") == []
  assert one("status_audit: effect 880088 0:40", ICON) == []  # less than a round
  assert one("status_audit: icon 880088 SPWI704 r4 buff", ICON) == ["OTHER icon SPWI704 on 880088"]


def test_a_spell_on_one_creature_over_others():
  n = 'tbc: name over %s shown: "Shroud of Shadows"'
  assert one(n % "880088", n % "890089", ICON) == ["BYSTANDERS got it too: 2 creatures"]
  assert one("status_audit: icon 890089 SPPR303 r2 buff", ICON) == []  # Prayer's aura is still up


def test_a_refused_cast_and_the_suites_lines():
  assert sa.judge(sa.parse(["status_audit: BEGIN A self a", "status_audit: END A nocast"])[0]) == ["NOCAST"]
  c = sa.parse(["tbc_spells_all: SPPR101 cast by 1 at 2,3, foe",
                "tbc_spells_all: SPPR101 ok used=1 cast=1 ticks=44 fx=+2 hp=0 st=- state=0 icon=r6:buff chp=0 cst=- who=8D008D name=Blessing"])
  assert c[0]["icons"] == [("8D008D", "SPPR101", "r6 buff")] and sa.judge(c[0]) == []
