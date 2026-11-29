-- scenario: save=000000126 env=PSTF_TBC_NOFIGHT=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S106b: the real-time run of S106 (the same file below, S.id S106b).
-- S106 (coverage plan G6): a party member walks into a travel region on his turn with a foe near. Hive "to0402"
-- (2308,1614); a Hive thug fights the party. S106b = the same in real time. Records whether the engine moves the party
-- (area change) or refuses; on an area change: the fight is over, nothing held (PSTF_TbcState idle, no combatants),
-- no fight starts in the new area by itself in the first 300 ticks unless hostiles are near there.
local area0, changedAt, after = nil, nil, nil
S.walkSpawn{click = true, act = function(w) S.clickObject(S.region('to0402')) end, region = 'to0402', from = {-200, 140}, foeAt = {80, 60}, count = 0, watch = 500, realtime = S.id == 'S106b',
	foe = function() return 0x180018 end,
	tick = function(frame, cur, phase)
		local a = PSTF_AreaRes()
		area0 = area0 or a
		if not changedAt and a ~= area0 and a ~= '' then
			changedAt = frame
			S.note(string.format('area %s -> %s at tick %d (phase %s, fight %s)', area0, a, frame, phase, S.hx(cur)))
		end
		if changedAt and frame - changedAt == 60 then
			after = PSTF_TbcState()
			S.note(string.format('60 ticks after travel: %s, %d combatants', after, S.fighters()))
			if after:sub(1, 4) ~= 'idle' and S.fighters() > 0 then
				local _, _, act = PSTF_Side(PSTF_FightId(1))
				S.note('a fight runs in the new area (hostiles there?)')
			end
			if after:sub(1, 4) == 'idle' then return S.finish('travelled, nothing held in ' .. a) end
			S.issue('a fight runs in the new area 60 ticks after travel: ' .. after)
			return S.finish('travelled')
		end
	end,
	check = function()
		if not changedAt then
			local x, y = S.pos(S.tno())
			S.note(string.format('%s: no travel (protagonist at %d,%d, area %s)', S.id == 'S106b' and 'real time' or 'turn-based', x, y, PSTF_AreaRes()))
		end
	end}
