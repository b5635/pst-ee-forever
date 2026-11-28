-- scenario: save=000700083 env=PSTF_TBC_AUTOPARTY=1 timeout=500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S81 (coverage plan G7): a hostile walks over an armed party trap in its own turn. 0403TRAP fires on
-- Entered([EA=2]) only, so a Starved Dog thug (EA 255) crossing trap1 sets nothing off (vanilla): trap1 stays armed.
-- The party stands ~300 px off, so the thug's walk is its own (MoveToPoint at its turn start).
S.walkSpawn{region = 'trap1', from = {-300, 140}, foeAt = {380, -20}, count = 0, watch = 400,
	foe = function() return 0x30003 end,
	walker = function(foe) return foe end,
	pre = function() local r = S.region('trap1') PSTF_SetTrap(r.id, 1, 0) end,
	check = function()
		local r = S.region('trap1')
		S.note(string.format('trap1 after the hostile walk: trapped %d', r.trapped))
		if r.trapped ~= 1 then S.issue('trap1 went off for a hostile walker') end
	end}
