-- scenario: save=000000126 env=PSTF_FEEDBACK_LOG=1 timeout=700
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S148: see S143 (the same file below; S.id picks the state).
-- S143/S144/S148 (coverage plan G17): a party caster under a state that blocks what it does (party AI off). S.id picks
-- it: S143 silence (op 38), S148 feeblemind (op 76): the protagonist is ordered to cast Magic Missile
-- (SpellNoDec(thug, 2107)) every turn; S144 blind (op 74): he is ordered to Attack the thug every turn. Turns 1-2
-- plain, the state from turn 3 (60 s), turns 3-5 under it. One line per turn: ticks, action used, casts (feedback
-- count), swings, thug HP lost, state bits. Checks: every turn ends (< 320 ticks, no stuck turn); a cast refused by
-- the state still ends the turn as in real time (the engine's own failure: recorded, not judged).
local states = {S143 = {38, 'silence', 'cast'}, S148 = {76, 'feeblemind', 'cast'}, S144 = {74, 'blind', 'attack'}}
local op, what, act = states[S.id][1], states[S.id][2], states[S.id][3]
local H = 0x180018
S.maxFrames = 6000
local tno, turn, last, ts, c0, h0, used, swung = nil, 0, -2, 0, 0, 0, false, 0
S.steps[10] = function()
	tno = S.tno()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	if act == 'cast' then
		PSTF_EvalAs(tno, 'AddXPObject(Myself,3000000)', 1)
		PSTF_EvalAs(tno, 'ChangeStat(Myself,LEVEL,20,SET)', 0)
		PSTF_EvalAs(tno, 'ChangeStat(Myself,LEVEL2,20,SET)', 0)
		PSTF_EvalAs(tno, 'ChangeStat(Myself,LEVEL3,20,SET)', 0)
	end
	S.near(H, 120, 30)
	PSTF_SetHp(H, 3000, 3000)
end
S.steps[40] = function() PSTF_MakeEnemy(H) end
local function hpH() local _, _, h = PSTF_SpritePos(H, 1) return h or 0 end
S.tick = function(frame, cur)
	if frame < 60 or not tno then return end
	if cur ~= last then
		if last == tno and turn > 0 then
			local casts = (PSTF_Casts(tno) or 0) - c0
			S.note(string.format('%s: turn %d (%s): %d ticks, action used %s, casts %d, swings %d, thug hp lost %d, state %X',
				what, turn, turn >= 3 and what or 'plain', frame - ts, tostring(used), casts, swung, h0 - hpH(), PSTF_State(tno, 1) or 0))
			if frame - ts > 320 then S.issue(string.format('a %s turn lasted %d ticks', what, frame - ts)) end
			if turn >= 5 then return S.finish('5 turns, 3 under ' .. what) end
		end
		last, ts = cur, frame
		if cur == tno then
			turn = turn + 1
			if turn == 3 then PSTF_StatusFxApply(tno, op, 0, 0, 60) S.note(what .. ' on (op ' .. op .. ')') end
			c0, h0, used, swung = PSTF_Casts(tno) or 0, hpH(), false, 0
			if act == 'cast' then PSTF_EvalAs(tno, 'SpellNoDec(NearestEnemyOf(Myself),2107)', 1) end
		elseif cur ~= -1 and S.isParty(cur) then PSTF_EndTurn() end
	end
	if cur == tno then
		if act == 'attack' and frame - ts == 1 then PSTF_EvalAs(tno, 'Attack(NearestEnemyOf(Myself))', 1) end
		local _, _, _, u = PSTF_TbcCurrent()
		if u == 1 or u == true then used = true end
		local _, sw = PSTF_TbcAttacks() if sw and sw > swung then swung = sw end
		if frame - ts >= 240 then PSTF_EndTurn() end
	end
	if hpH() > 0 and hpH() < 500 then PSTF_SetHp(H, 3000, 3000) h0 = 3000 end
end
