-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=1 timeout=500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S179 (coverage plan G22): a fault inside one GuardedCall handler (env PSTF_FAULT=site:index[:call], src/core/crashlog.h;
-- run once per handler: tools\scenario.ps1 -Id S179 -Env @{PSTF_FAULT='tick:3:600'}). A Hive thug fight runs; the
-- handler faults at its 600th call. Checks: the log says `faulted` and that feature is off, the game runs on (world
-- clock advances), and the fight either goes on (turns change) or has handed back to real time (no fight, nothing
-- held: creatures move). No CRASH block.
local H = 0x180018
S.maxFrames = 2600
S.turnCap = 700
S.steps[10] = function()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	S.near(H, 80, 40)
	PSTF_SetHp(H, 2000, 2000)
	PSTF_MakeEnemy(H)
end
local c0, turns, last, moved, pos0 = nil, 0, -2, 0, {}
S.tick = function(frame, cur)
	if frame == 1200 then
		c0 = PSTF_Clocks()
		S.note('after the fault window: ' .. PSTF_TbcState())
		for i = 1, 30 do local id = PSTF_FightId(i) if id == -1 then break end pos0[id] = {S.pos(id)} end
		pos0[H] = {S.pos(H)}
	end
	if c0 then
		if cur ~= last and cur ~= -1 then turns = turns + 1 end
		last = cur
		for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then local _, _, h = PSTF_SpritePos(p, 1) if h and h < 150 then PSTF_SetHp(p, 400, 400) end end end
	end
	if frame == 2400 then
		for id, p in pairs(pos0) do local x, y = S.pos(id) if x and math.abs(x - p[1]) + math.abs(y - p[2]) > 6 then moved = moved + 1 end end
		local dc = PSTF_Clocks() - c0
		local state = PSTF_TbcState()
		S.note(string.format('1200 ticks after: world clock +%d, %d turn changes, %d creatures moved, %s', dc, turns, moved, state))
		if dc < 600 then S.issue('the world stopped after the fault') end
		if state:sub(1, 4) ~= 'idle' and turns < 2 then S.issue('the fight is frozen after the fault') end
		if state:sub(1, 4) == 'idle' and moved == 0 then S.issue('no fight and nobody moves after the fault') end
		return S.finish('fault checked')
	end
end
