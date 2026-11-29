-- scenario: save=000000126 env= timeout=700
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S141 (coverage plan G17): haste and slow on a party member (party AI off). A Hive thug far off is hostile; on each
-- of the protagonist's turns he is ordered to walk 700 px right / left of his first spot (back and forth); the turn ends when his feet are spent (or
-- 300 ticks). Turns 1-2 plain, then op 16 haste (12 s: two rounds) for turns 3-4, then op 40 slow (60 s) for
-- turns 5-6. One line per turn: px walked, ticks, feet at the start, APR x2 (PSTF_TbcAttacks) and NUMBEROFATTACKS,
-- state bits. Checks: each turn ends; records whether feet / APR follow the engine's speed (decided in the plan).
local H = 0x180018
S.maxFrames = 6000
local tno, turn, last, ts, x0, y0, ft0, apr, ftNow, dest = nil, 0, -2, 0, nil, nil, nil, nil, nil, ''
local rows = {}
S.steps[10] = function()
	tno = S.tno()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	S.near(H, 260, 0)
	PSTF_SetHp(H, 3000, 3000)
	PSTF_MakeEnemy(H)
end
local function stateOf() return PSTF_State(tno, 1) or 0 end
local function closeTurn(frame)
	local x, y = S.pos(tno)
	local px = math.sqrt((x - x0) ^ 2 + (y - y0) ^ 2)
	local ftEnd = ftNow
	local na = PSTF_Stat(tno, 8)
	rows[#rows + 1] = {px = px, ticks = frame - ts}
	S.note(string.format('turn %d (%s): walked %.0f px in %d ticks to %s, feet %.1f -> %.1f, APRx2 %s, NUMBEROFATTACKS %s, state %X',
		turn, turn <= 2 and 'plain' or (turn <= 4 and 'hasted' or 'slowed'), px, frame - ts, dest, ft0 or -1, ftEnd or -1,
		tostring(apr), tostring(na), stateOf()))
	if frame - ts > 320 then S.issue('a turn lasted ' .. (frame - ts) .. ' ticks') end
end
S.tick = function(frame, cur)
	if frame < 40 or not tno then return end
	if cur ~= last then
		if last == tno and turn > 0 and x0 then closeTurn(frame) end
		last, ts = cur, frame
		if cur == tno then
			turn = turn + 1
			if turn == 3 then PSTF_StatusFxApply(tno, 16, 0, 0, 12) S.note('haste on') end
			if turn == 5 then
				PSTF_StatusFxApply(tno, 40, 0, 0, 60) S.note('slow on')
			end
			if turn > 6 then
				local p, h, s = rows[1].px + rows[2].px, rows[3].px + rows[4].px, rows[5].px + rows[6].px
				S.note(string.format('px per turn: plain %.0f, hasted %.0f, slowed %.0f', p / 2, h / 2, s / 2))
				return S.finish('haste and slow')
			end
			x0, y0 = S.pos(tno)
			-- back and forth from where he stood at the start, so no walk runs off the walkable ground
			if not S.home then S.home = {x0, y0} end
			local tx = S.home[1] + ((turn % 2 == 1) and 700 or -700)
			dest = string.format('%d,%d', tx, S.home[2])
			PSTF_EvalAs(tno, string.format('MoveToPoint([%d.%d])', tx, S.home[2]), 1)
		elseif cur ~= -1 and S.isParty(cur) then PSTF_EndTurn() end
	end
	if cur == tno then
		if frame - ts == 2 then
			local _, _, _, _, _, ft = PSTF_TbcCurrent()
			ft0 = ft
			local _, _, a = PSTF_TbcAttacks()
			apr = a
		end
		local _, _, _, _, _, ft = PSTF_TbcCurrent()
		ftNow = ft
		if frame - ts > 10 and ((ft and ft < 0.1) or frame - ts >= 300) then PSTF_EndTurn() end
	end
	local _, _, hh = PSTF_SpritePos(H, 1) if hh and hh > 0 and hh < 500 then PSTF_SetHp(H, 3000, 3000) end
end
