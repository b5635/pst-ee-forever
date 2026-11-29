-- scenario: save=000700061 env= timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S83 (coverage plan G8, via G19's click path): AR0108 Container 4 (0108TRP2: Opened([EA=2]) -> ForceSpell([EA=2],2009)). A Looter/thug fights the party; on his turn
-- the protagonist clicks the armed container (lib S.boxTurn click: the container's own OnActionButton, then Escape
-- closes the panel). S83b = real time. Checks: the trap goes off once, its spell lands as in real time, the fight goes on.
S.boxTurn{click = true, box = 'Container 4', foe = function() return 0x30003 end, foeAt = {100, 40}, realtime = S.id == 'S83b', maxDelay = 150}
