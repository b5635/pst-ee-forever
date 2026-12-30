# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/spell_follow.ps1 reads the game's one shared log after launch. Another workspace can overwrite it in the
gap unless the tool holds the game lock across both (the duration audit hit that in F-18)."""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TOOL = open(os.path.join(ROOT, "tools", "spell_follow.ps1"), encoding="utf8").read()


def test_spell_follow_holds_the_game_lock_across_the_log_read():
  assert "Enter-Game" in TOOL and "Exit-Game $gameLock" in TOOL
  assert TOOL.index("Enter-Game") < TOOL.index("$lines = Get-Content $log") < TOOL.index("Exit-Game $gameLock")


def test_spell_follow_uses_a_private_temporary_driver():
  # Two queued spell_follow runs would otherwise share one build\tmp_spell_follow.lua (F-21).
  assert "tmp_spell_follow_$PID.lua" in TOOL
