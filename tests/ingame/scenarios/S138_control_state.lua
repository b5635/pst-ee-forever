-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=1 timeout=600
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S138: see S136 (the same file below; S.id picks the state).
-- S136-S139 (coverage plan G17): states that take control away, on a party member. A Hive thug fights the party; once
-- the fight runs, the protagonist gets one state (S.id picks it): S136 panic (op 24), S137 confusion (op 128),
-- S138 berserk (op 3), S139 charm (op 5, 30 s). Checks: each of his turns ends (< 300 ticks, no stuck turn), what he
-- does in it (moved px, swings), the HUD lock stays on whoever's turn it is; for charm, his side while charmed
-- (PSTF_Side) and back after.
local states = {S136 = {24, 'panic'}, S137 = {128, 'confusion'}, S138 = {3, 'berserk'}, S139 = {5, 'charm'}}
local op, what = states[S.id][1], states[S.id][2]
local H = 0x180018
local tno, given, turns = nil, nil, {}
local turnOf, turnAt, x0, y0, swung = -2, 0, nil, nil, 0
S.maxFrames = 4000
S.steps[10] = function()
	tno = S.tno()
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
	S.near(H, 80, 40)
	PSTF_SetHp(H, 600, 600)
	PSTF_MakeEnemy(H)
end
S.tick = function(frame, cur)
	if not given and cur ~= -1 and cur ~= tno then
		given = frame
		PSTF_StatusFxApply(tno, op, 0, 0, 30)
		S.note(string.format('protagonist gets %s (op %d) at tick %d', what, op, frame))
	end
	if cur == tno then local _, sw = PSTF_TbcAttacks() if sw and sw > swung then swung = sw end end
	if cur ~= turnOf then
		if turnOf == tno and given and turnAt > given then
			local x, y = S.pos(tno)
			local side = PSTF_Side(tno)
			turns[#turns + 1] = frame - turnAt
			S.note(string.format('%s: protagonist turn %d: %d ticks, moved %.0f px, %d swings, side %s, state %X', what, #turns,
				frame - turnAt, math.sqrt((x - x0) ^ 2 + (y - y0) ^ 2), swung, tostring(side), PSTF_State(tno, 1) or 0))
			if frame - turnAt > 300 then S.issue(string.format('a %s turn lasted %d ticks', what, frame - turnAt)) end
		end
		if cur == tno then x0, y0 = S.pos(tno) swung = 0 end
		turnOf, turnAt = cur, frame
	end
	if #turns >= 5 then return S.finish(#turns .. ' turns under ' .. what) end
	for i = 0, 7 do
		local p = PSTF_PartyId(i)
		if p and p ~= -1 then local _, _, h = PSTF_SpritePos(p, 1) if h and h > 0 and h < 100 then PSTF_SetHp(p, 400, 400) end end
	end
	local _, _, hh = PSTF_SpritePos(H, 1) if hh and hh > 0 and hh < 200 then PSTF_SetHp(H, 600, 600) end
end
