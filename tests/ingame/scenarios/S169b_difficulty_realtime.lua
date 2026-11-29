-- scenario: save=000000126 env=PSTF_TBC_NOFIGHT=1 timeout=500
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S169b: the real-time run of S169 (the same file below, S.id S169b).
-- S169 (coverage plan G20): Baldur.lua 'Difficulty Level' (and 'Suppress Extra Difficulty Damage'). A Hive thug hits
-- the Nameless One (party turns ended at once, party AI off) until 24 hits; every HP drop is one hit. S169b = the same
-- in real time (env NOFIGHT). Run both at each difficulty with tools\with_option.ps1 and compare the mean damage per
-- hit: turn-based must equal real time (the engine scales the damage; the round clock must not double or skip it).
--   tools\with_option.ps1 -Set 'Game Options/Difficulty Level=5' -Run { tools\scenario.ps1 -Id S169 }
local realtime = S.id == 'S169b'
local H = 0x180018
S.maxFrames = 6000
local hits, sum, last, t0 = 0, 0, nil, 0
S.steps[10] = function()
	PSTF_SetHp(S.tno(), 400, 400)
	-- AC 10: the thug needs ~10 on the d20, so 24 hits come in time (with his own AC it needed 17-21: 1-13 hits)
	PSTF_EvalAs(S.tno(), 'ChangeStat(Myself,ARMORCLASS,10,SET)', 1)
	for i = 1, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_EvalAs(p, 'JumpToPoint([200.200])', 1) end end
	S.near(H, 50, 30)
	PSTF_SetHp(H, 3000, 3000)
	PSTF_MakeEnemy(H)
	if realtime then PSTF_EvalAs(H, 'Attack(Player1)', 1) end
end
local lastCur, ts = -2, 0
S.tick = function(frame, cur)
	if frame < 20 then return end
	local _, _, h = PSTF_SpritePos(S.tno(), 1)
	if last and h < last then hits, sum = hits + 1, sum + (last - h) end
	if h < 150 then PSTF_SetHp(S.tno(), 400, 400) h = 400 end
	last = h
	if cur ~= lastCur then lastCur, ts = cur, frame end
	if cur ~= -1 and S.isParty(cur) and frame - ts == 3 then PSTF_EndTurn() end
	if realtime and frame % 200 == 0 then PSTF_EvalAs(H, 'Attack(Player1)', 1) end
	if hits >= 24 or frame >= 5800 then
		S.note(string.format('%s: %d hits, mean damage %.2f per hit (sum %d)', realtime and 'real time' or 'turn-based', hits, hits > 0 and sum / hits or 0, sum))
		if hits < 10 then S.issue('too few hits to compare: ' .. hits) end
		return S.finish('difficulty sample')
	end
end
