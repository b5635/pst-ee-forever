# SPDX-License-Identifier: GPL-2.0-or-later
"""Static guards for the all-spells suite's caster positioning (F-27).

The suite used a hard-coded 20 ft jump threshold while SPPR103's range is 180 game units = 11.25 ft; at 19 ft
the caster never jumped, the cast fizzled twice and the suite measured no effect. The jump now uses the spell's
own range (capped at 20 ft) and a failed cast also cleans the target before the retry.
"""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SUITE = open(os.path.join(ROOT, "tests", "ingame", "tbc_spells_all.lua"), encoding="utf8").read()
COMBAT = open(os.path.join(ROOT, "src", "engine", "combat.cpp"), encoding="utf8").read()


def test_the_jump_uses_the_spells_own_range():
  assert "tonumber(nxt[7])" in SUITE
  assert "local limit = (tonumber(nxt[7]) or 0) / 16 - 2" in SUITE
  assert "if limit > 20 then limit = 20 end" in SUITE
  assert "if math.sqrt(((fx - cx) / 16) ^ 2 + ((fy - cy) / 12) ^ 2) > limit then" in SUITE


def test_a_retry_cleans_the_target_too():
  assert "if p.who and p.who ~= p.caster then PSTF_Unapply(p.who, s[1]) end" in SUITE


def test_the_suite_waits_for_multi_fire_missiles_to_be_aimed():
  # F-30: MultiFireLeft checked an undefined readied-spell field after a scripted cast, so the
  # remaining missiles were never aimed; the suite must use the raw left count too.
  assert "local ml, mr = PSTF_MultiLeft(pending.caster)" in SUITE
  assert "if ((ml or 0) > 0 or (mr or 0) > 0) and PSTF_Cursor() == 20" in SUITE
  assert "local wl, wr = PSTF_MultiLeft(pending.caster)" in SUITE
  assert "local waitingAim = (wl or 0) > 0 or (wr or 0) > 0" in SUITE
  assert "if not pending.ended and not waitingAim and" in SUITE


def test_multi_fire_sets_the_spell_before_the_known_spell_check():
  assert "if (cp && IsMultiSpell(spell)) W<int32_t>(cp + sym::kOffSpriteMultiSpell, spell)" in COMBAT


def test_one_turn_at_a_time():
  # F-43: with shared turns on every other cast was ordered in a turn whose action was gone.
  assert "PSTF_SharedTurns(0) PSTF_Swarm(0) PSTF_AttackEndsTurn(0)" in SUITE
