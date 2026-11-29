-- scenario: save=000000126 env=PSTF_TBC_AUTOPARTY=1 timeout=900
-- SPDX-License-Identifier: GPL-2.0-or-later
-- S180 (coverage plan G22): two groups of hostiles far apart, each near a party member. The protagonist stands with
-- one thug; Morte (party slot 1) is sent 1500 px away with another thug. Records whether the director makes one fight
-- or two (join radius 650 px, `[tbc] join_radius`) and checks nobody outside the fight is held: a creature not in
-- PSTF_FightId keeps moving (Morte's thug walks to him), and the fight ends.
S.maxFrames = 6000
local A, B = 0x180018, 0x220022
local morte, inFight, outMoved, b0, done
S.steps[10] = function()
	morte = PSTF_PartyId(1)
	local x, y = S.pos(S.tno())
	PSTF_EvalAs(morte, string.format('JumpToPoint([%d.%d])', x + 1500, y - 200), 1)
	S.near(A, 80, 30)
	PSTF_SetHp(A, 20, 20)
	for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then PSTF_SetHp(p, 400, 400) end end
end
S.steps[30] = function()
	local mx, my = S.pos(morte)
	PSTF_EvalAs(B, string.format('JumpToPoint([%d.%d])', mx + 220, my + 40), 1)
	PSTF_SetHp(B, 20, 20)
end
S.steps[40] = function() PSTF_MakeEnemy(A) PSTF_MakeEnemy(B) end
S.tick = function(frame, cur)
	if frame < 60 then return end
	if frame == 200 then
		local ids = {}
		for i = 1, 30 do local id = PSTF_FightId(i) if id == -1 then break end ids[id] = true end
		inFight = ids
		b0 = {S.pos(B)}
		S.note(string.format('fight members: thug A %s, thug B %s, Morte %s (%d combatants)', tostring(ids[A] == true), tostring(ids[B] == true), tostring(ids[morte] == true), S.fighters()))
	end
	if frame == 600 and inFight and not inFight[B] then
		local x, y = S.pos(B)
		outMoved = math.abs(x - b0[1]) + math.abs(y - b0[2])
		S.note('thug B outside the fight moved ' .. outMoved .. ' px in 400 ticks')
	end
	if frame > 600 and cur == -1 and not done then
		done = true
		S.note('fight over at tick ' .. frame)
		return S.finish('two groups')
	end
	if frame == 5800 then S.issue('the fight did not end') return S.finish('two groups') end
end
