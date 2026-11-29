-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=1,PSTF_DLG_TEST=1 timeout=500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S179 (coverage plan G22): a fault inside one GuardedCall handler (env PSTF_FAULT=site:index[:call], src/core/crashlog.h;
-- run once per handler: tools\scenario.ps1 -Id S179 -Env @{PSTF_FAULT='tick:3:600'}). A Hive thug fight runs; the
-- handler faults at its 600th call. Checks: the log says `faulted` and that feature is off, the game runs on (world
-- clock advances), and the fight either goes on (turns change) or has handed back to real time (no fight, nothing
-- held: creatures move). No CRASH block. When the faulted handler is tbc's own, pstfTestTick (this harness) stops
-- with it: a second driver on pstfDlgTest (env PSTF_DLG_TEST, every main-loop iteration) sees the stall and makes the
-- same checks by iterations: world clock, creatures moving, party HP changing (the fight goes on in real time).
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

-- Fallback driver: the tbc tick handler faulted, so pstfTestTick no longer runs.
local fbIter, fbFrame, fb = 0, -1, nil
local function snap()
	local t, hp = {}, 0
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then t[p] = {S.pos(p)} local _, _, h = PSTF_SpritePos(p, 1) hp = hp + (h or 0) end end
	t[H] = {S.pos(H)}
	return t, hp
end
function pstfDlgTest()
	if S.finished then pstfDlgTest = nil return end
	if S.frame ~= fbFrame then fbFrame, fbIter = S.frame, 0 return end
	fbIter = fbIter + 1
	if fbIter == 120 and S.frame > 30 then
		local pos, hp = snap()
		fb = {c = PSTF_Clocks(), pos = pos, hp = hp}
		S.note('pstfTestTick stopped at frame ' .. S.frame .. ' (the tbc tick handler is off): checking over 1500 main-loop iterations')
	elseif fb and fbIter == 1620 then
		local pos, hp = snap()
		local moved = 0
		for id, p in pairs(fb.pos) do local q = pos[id] if q and q[1] and p[1] and math.abs(q[1] - p[1]) + math.abs(q[2] - p[2]) > 6 then moved = moved + 1 end end
		local dc = PSTF_Clocks() - fb.c
		S.note(string.format('1500 iterations after the stall: world clock +%d, %d creatures moved, party hp %d -> %d', dc, moved, fb.hp, hp))
		-- iterations include the draw-only ones ([smooth] interpolation): ~1 world tick per 4-8 iterations
		if dc < 100 then S.issue('the world stopped after the tbc handler faulted') end
		if moved == 0 and hp == fb.hp then S.issue('nobody moves or is hurt after the tbc handler faulted (creatures left held)') end
		if PSTF_TbcCurrent() ~= -1 then S.issue('a fight is still running after the tbc handler faulted') end
		pstfDlgTest = nil
		return S.finish('fault checked (fallback driver)')
	end
end
