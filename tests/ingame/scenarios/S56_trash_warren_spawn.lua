-- scenario: save=000700061 env=PSTF_TBC_AUTOPARTY=1 timeout=500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S56 (coverage plan G2): AR0108#4 Global(AR0108Trash_Warren_Spawn,1) -> TWThug1D..J at 1903,3025 / 1942,3022 with
-- Wait(2) between the pairs, then the variable = 2. Set mid-fight (the foe a spawned TWThug1D): all 7 appear about
-- 2 s of world time apart (the area's Waits are never held), the variable reaches 2.
S.varSpawn{count = 7, foeCre = 'TWThug1D', done = {'Trash_Warren_Spawn', 'AR0108', 2},
	set = function() PSTF_EvalAs(S.runner(), 'SetGlobal("Trash_Warren_Spawn","AR0108",1)') end}
