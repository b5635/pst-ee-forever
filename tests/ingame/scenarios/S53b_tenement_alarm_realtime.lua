-- scenario: save=000700083 env=PSTF_TBC_NOFIGHT=1 timeout=300
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S53b real-time A/B for S53: the same thug provoked, the same alarm after ~400 ticks; logs every spawned creature's
-- EA, position and action every 150 ticks (do they turn hostile and come, and when).
local T1 = 0x30003
local before, spawned = nil, {}
S.maxFrames = 2300
S.steps[20] = function()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	S.near(T1, 120, -40)
end
S.steps[438] = function()
	before = S.ids()
	PSTF_EvalAs(S.tno(), 'SetGlobal("Tenement_Alarm","AR0403",1)')
	S.note('alarm = 1 at tick ' .. S.frame)
end
S.tick = function(frame)
	if before then
		for id in pairs(S.ids()) do
			if not before[id] and not spawned[id] then spawned[id] = frame S.note(string.format('new creature %s at tick %d', S.hx(id), frame)) end
		end
	end
	if frame % 150 == 0 then
		local tx, ty = S.pos(S.tno())
		for id in pairs(spawned) do
			local x, y, hp = PSTF_SpritePos(id, 1)
			local _, _, act, ea = PSTF_Side(id)
			S.note(string.format('t%d %s at %d,%d (%.0f px from TNO) hp %s action %s EA %s', frame, S.hx(id), x or -1, y or -1,
				x and math.sqrt((x - tx) ^ 2 + (y - ty) ^ 2) or -1, tostring(hp), tostring(act), tostring(ea)))
		end
	end
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 then local _, _, h = PSTF_SpritePos(p, 1) if h and h > 0 and h < 100 then PSTF_SetHp(p, 400, 400) end end
	end
end
