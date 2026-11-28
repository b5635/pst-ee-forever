-- scenario: save=000700083 env=PSTF_TBC_AUTOPARTY=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S91b: see S91 (the same file below).
-- S91 (coverage plan G7): a walk whose straight line crosses a DETECTED trap. AR0403 trap1, armed and detected; the
-- protagonist walks from one side of it to the other on his turn. S91 = smart paths on, S91b = PSTF_SmartPath(0),
-- S91c = real time (same layout). Records whether the walker crossed the trap (it goes off: trapped -> 0) and where it
-- ended; an ISSUE only if our detour crosses a detected trap that the engine path avoided (S91 vs S91b/S91c).
local mode = S.id == 'S91b' and 'smart_paths off' or S.id == 'S91c' and 'real time' or 'smart_paths on'
local crossed
S.walkSpawn{region = 'trap1', from = {-300, 0}, through = {300, 0}, foeAt = {-60, 80}, count = 0, watch = 300,
	foe = function() return 0x30003 end, realtime = S.id == 'S91c',
	pre = function()
		local r = S.region('trap1')
		PSTF_SetTrap(r.id, 1, 1)
		if S.id == 'S91b' then PSTF_SmartPath(0) end
	end,
	tick = function(frame, cur, phase)
		local r = S.region('trap1')
		if not crossed and phase == 'walking' and r.trapped == 0 then crossed = frame S.note(mode .. ': the walker crossed the detected trap (it went off) at tick ' .. frame) end
	end,
	check = function()
		local x, y = S.pos(S.tno())
		S.note(string.format('%s: crossed %s, protagonist ends at %d,%d', mode, tostring(crossed ~= nil), x, y))
	end}
