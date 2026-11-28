-- scenario: save=000700070 env=PSTF_TBC_AUTOPARTY=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S77 (coverage plan G7): a region that opens a dialogue, walked into by the protagonist on his turn. AR1500
-- "DN_Portal Dialog Trigger" (1500LIPS: HarmlessEntered([EA=2]) & Global(AR1500Alcove_Portal,1) -> Dialogue([EA=2])).
-- A Varg fights the party; Alcove_Portal is set 1 first. Checks: the dialogue opens (from a region object, mid-turn),
-- the driver steps it closed, and the fight goes on afterwards (more turns, no stuck turn).
local opened, closedAt, turnsAfter, last = nil, nil, 0, nil
S.clickReplies = true  -- its node has replies: the driver picks the last one (the way out)
S.walkSpawn{region = 'DN_Portal Dialog Trigger', from = {-200, 100}, foeAt = {60, 50}, count = 0, watch = 700, foeCre = 'Varg',
	pre = function() PSTF_EvalAs(S.tno(), 'SetGlobal("Alcove_Portal","AR1500",1)') end,
	tick = function(frame, cur, phase)
		if not opened and PSTF_InDialog() == 1 then opened = frame S.note(string.format('dialogue open at tick %d (turn of %s, phase %s)', frame, S.hx(cur), phase)) end
		if opened and not closedAt and PSTF_InDialog() == 0 then closedAt = frame S.note('dialogue closed at tick ' .. frame) end
		if closedAt and cur ~= last and cur ~= -1 then turnsAfter = turnsAfter + 1 end
		last = cur
	end,
	check = function()
		if not opened then S.issue('the region dialogue never opened') end
		if opened and not closedAt then S.issue('the dialogue never closed') end
		S.note(turnsAfter .. ' turns after the dialogue closed')
		if closedAt and turnsAfter < 1 and S.fighters() > 0 then S.issue('the fight did not go on after the dialogue') end
	end}
