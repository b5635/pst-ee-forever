-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=1 timeout=500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S80 (coverage plan G2/G7): a trap region's spawn, set off by the walker whose turn it is. 0400ABSH ("Ambush
-- Trigger"): Global(AR0400Know_Ambush,1) & HarmlessEntered([EA=2]) -> Damthug1-3 + Know_Ambush = 2. A Hive thug is
-- made hostile beside the party ~260 px from the region; on the protagonist's turn he walks into it. S.walkSpawn checks.
S.walkSpawn{region = 'Ambush Trigger', from = {-330, 160}, foeAt = {80, 60}, count = 3,
	pre = function() PSTF_EvalAs(S.tno(), 'SetGlobal("Know_Ambush","AR0400",1)') end,
	done = {'Know_Ambush', 'AR0400', 2},
	foe = function() return 0x180018 end}
