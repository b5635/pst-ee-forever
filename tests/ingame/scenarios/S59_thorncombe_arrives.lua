-- scenario: save=000700136 env=PSTF_TBC_AUTOPARTY=1 timeout=500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S59 (coverage plan G2): a neutral plot NPC created mid-fight inside the join radius. AR0601: Global(Thorncombe,4)
-- & Global(AR0601Lady_Arrived,0) -> CreateCreature("Thrncmb",[3119.1837]). The party fights a Varg ~250 px from that
-- point. Lady Thorncombe appears once, is not pulled into the fight (neutral, fighting no one) and is never held:
-- her own script runs in real time (she may walk), and the fight ends without her.
local function jump()
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 then PSTF_EvalAs(p, string.format('JumpToPoint([%d.%d])', 3340 + 40 * i, 1930 + 20 * i), 1) end
	end
end
S.steps[8] = jump
S.varSpawn{count = 1, foeCre = 'Varg', foeAt = {60, 50}, watch = 1200, done = {'Lady_Arrived', 'AR0601', 1},
	set = function()
		PSTF_EvalAs(S.runner(), 'SetGlobal("Lady_Arrived","AR0601",0)')
		PSTF_EvalAs(S.runner(), 'SetGlobal("Thorncombe","GLOBAL",4)')
	end,
	check = function(sp)
		for id in pairs(sp) do
			local side, _, act, ea = PSTF_Side(id)
			if side ~= 0 then S.issue(string.format('the neutral arrival %s was pulled into the fight (side %s, EA %s)', S.hx(id), tostring(side), tostring(ea))) end
		end
	end}
