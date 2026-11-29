-- scenario: save=000700188 env=PSTF_TBC_NOFIGHT=1 timeout=900
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S84b: the real-time run of S84 (the same file below, S.id S84b).
-- S84 (coverage plan G8, via G19's click path): AR0901 Container 3 (0901TRP2: Opened([EA=2]) -> ReallyForceSpell([EA=2],2501,9), a caster-level spell). A Looter/thug fights the party; on his turn
-- the protagonist clicks the armed container (lib S.boxTurn click: the container's own OnActionButton, then Escape
-- closes the panel). S84b = real time. Checks: the trap goes off once, its spell lands as in real time, the fight goes on.
S.boxTurn{click = true, box = 'Container 3', foe = function() return 0x80008 end, foeAt = {100, 40}, realtime = S.id == 'S84b', maxDelay = 150, walks = 14, reach = 80, turnWait = 200, maxFrames = 9000}
