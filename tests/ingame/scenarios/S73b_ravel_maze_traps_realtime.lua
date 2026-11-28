-- scenario: save=000700162 env=PSTF_TBC_NOFIGHT=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S73b: the real-time run of S73 (the same file below, S.id S73b).
-- S73 (coverage plan G7): Ravel's maze traps inside a fight with her. AR0610 Trap1 (0610TRAP: Entered([EA=2]) ->
-- ForceSpell([EA=2], 2202 Black-Barbed Curse: 4d4 after 35 ticks)); Ravel (RAVEL, her own script 0610RAVL) is spawned
-- hostile beside the party; the protagonist walks into the trap on his turn. S73b = real time, same layout.
local realtime = S.id == 'S73b'
S.trapTurn{region = 'Trap1', foeCre = 'RAVEL', foeAt = {120, 40}, realtime = realtime, maxDelay = 120}
