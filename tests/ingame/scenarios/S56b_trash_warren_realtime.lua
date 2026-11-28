-- scenario: save=000700061 env=PSTF_TBC_NOFIGHT=1 timeout=300
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S56b real-time A/B for S56: the same foe, the variable at tick 445; spawn ticks and where the spawns go.
S.varSpawn{count = 7, foeCre = 'TWThug1D', done = {'Trash_Warren_Spawn', 'AR0108', 2}, realtime = true,
	set = function() PSTF_EvalAs(S.tno(), 'SetGlobal("Trash_Warren_Spawn","AR0108",1)') end}
