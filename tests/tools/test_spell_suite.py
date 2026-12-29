# SPDX-License-Identifier: GPL-2.0-or-later
"""Static guards for the all-spells suite's caster positioning (F-27).

The suite used a hard-coded 20 ft jump threshold while SPPR103's range is 180 game units = 11.25 ft; at 19 ft
the caster never jumped, the cast fizzled twice and the suite measured no effect. The jump now uses the spell's
own range (capped at 20 ft) and a failed cast also cleans the target before the retry.
"""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SUITE = open(os.path.join(ROOT, "tests", "ingame", "tbc_spells_all.lua"), encoding="utf8").read()


def test_the_jump_uses_the_spells_own_range():
  assert "tonumber(nxt[7])" in SUITE
  assert "local limit = (tonumber(nxt[7]) or 0) / 16 - 2" in SUITE
  assert "if limit > 20 then limit = 20 end" in SUITE
  assert "if math.sqrt(((fx - cx) / 16) ^ 2 + ((fy - cy) / 12) ^ 2) > limit then" in SUITE


def test_a_retry_cleans_the_target_too():
  assert "if p.who and p.who ~= p.caster then PSTF_Unapply(p.who, s[1]) end" in SUITE
