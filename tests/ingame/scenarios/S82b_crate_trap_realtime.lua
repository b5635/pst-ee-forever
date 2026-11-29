-- scenario: save=000700083 env=PSTF_TBC_NOFIGHT=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S82b: the real-time run of S82 (the same file below, S.id S82b).
-- S82 (coverage plan G8): a trapped container opened on a party turn. AR0403 "Crate 1" (0403BOX: Opened([EA=2]) ->
-- ForceSpell([EA=2], 2003 spinning blades 1d4)). A Starved Dog thug fights the party; the protagonist opens the crate
-- on his turn by a real click on it (lib S.boxTurn click, PSTF_Input; a scripted UseContainer opens nothing, G8). S82b = real time. Checks: the trap goes off once, its spell lands as in real time,
-- the turn ends (combat.log END says whether the open spent the action), the fight goes on.
S.boxTurn{click = true, box = 'Crate 1', foe = function() return 0x30003 end, foeAt = {100, 40}, realtime = S.id == 'S82b', maxDelay = 120}
