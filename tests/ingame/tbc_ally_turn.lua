-- SPDX-License-Identifier: GPL-2.0-or-later
-- A neutral fighting on the party's side takes its own turn in the initiative order and is never part of a party's
-- shared turn (or a swarm), Hive save 000000126, party AI off so shared turns are on:
--   through   P1, neutral, P2, foe: P1 acts alone, then the neutral alone, then P2 alone, then the foe
--   before    neutral, P1, P2, foe: the neutral acts alone first; the two players still share their turn afterwards
--   tools\launch.ps1 -Save 000000126 -Lua tests\ingame\tbc_ally_turn.lua -Env @{PSTF_TEST_TICK='1'} -Until 'tbc_ally_turn: ok|TEST FAIL' -Close -Timeout 600
local H, N = 0x180018, 0x220022  -- the Hive thug and the neutral thug who fights him
local f, p1, p2, started = 0, -1, -1, false
local phase, rSet, recRound, seq, playersTogether = 'setup', 0, nil, {}, 0
local prevCur, skipCur = -1, nil
local function fail(msg) PSTF_Note('TEST FAIL: tbc_ally_turn: ' .. msg) pstfTestTick = nil end
local function note(msg) PSTF_Note('tbc_ally_turn: ' .. msg) end
local function set()
	local t = {}
	for i in string.gmatch(PSTF_Swarm(), '%-?%d+') do t[#t + 1] = tonumber(i) end
	return t
end
local function has(t, id) for _, v in ipairs(t) do if v == id then return true end end return false end
local function setupInitiatives(phase)
	for i = 0, 8 do
		local id = PSTF_PartyId(i)
		if id ~= -1 and id ~= p1 and id ~= p2 then PSTF_SetInitiative(id, 1000) end
	end
	if phase == 'through' then
		PSTF_SetInitiative(p1, -100) PSTF_SetInitiative(N, -75)
		PSTF_SetInitiative(p2, -50) PSTF_SetInitiative(H, -25)
	else
		PSTF_SetInitiative(N, -200)
		PSTF_SetInitiative(p1, -100) PSTF_SetInitiative(p2, -50) PSTF_SetInitiative(H, -25)
	end
end
local function expect(what)
	local want = phase == 'through' and {p1, N, p2, H} or {N, p1, p2, H}
	local seen, list = {}, ''
	for _, id in ipairs(seq) do
		if id == p1 or id == p2 or id == N or id == H then
			seen[#seen + 1] = id
			list = list .. string.format(' %X', id)
		end
	end
	if #seen ~= #want then return 'round sees ' .. #seen .. ' of the four turns (' .. list .. '), not ' .. #want end
	for i = 1, #want do
		if seen[i] ~= want[i] then return string.format('round turn %d is %X, not %X (%s)', i, seen[i], want[i], list) end
	end
	if phase == 'through' and playersTogether > 0 then return 'the two players shared a turn across the neutral' end
	if phase == 'before' and playersTogether == 0 then return 'the players no longer share their turn' end
	note(string.format('%s: %d turn(s) in order, players together %d tick(s)', phase, #seen, playersTogether))
end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		p1, p2 = PSTF_PartyId(0), PSTF_PartyId(1)
		if p1 == -1 or p2 == -1 then return fail('the save needs two party members') end
		local x, y = PSTF_SpritePos(p1, 1)
		for id, o in pairs({[H] = {260, 0}, [N] = {300, 50}}) do
			PSTF_EvalAs(id, string.format('JumpToPoint([%d.%d])', math.floor(x + o[1]), math.floor(y + o[2])), 1)
		end
		for l = 0, 7 do
			PSTF_EvalAs(H, 'ChangeAIScript("",' .. l .. ')', 0)
			PSTF_EvalAs(N, 'ChangeAIScript("",' .. l .. ')', 0)
		end
		return
	end
	if f == 4 then
		PSTF_SetHp(H, 1200, 1200) PSTF_SetHp(N, 1200, 1200)
		for i = 0, 8 do
			local p = PSTF_PartyId(i)
			if p ~= -1 then PSTF_SetHp(p, 600, 600) end
		end
		local _, _, _, ea = PSTF_Side(N, 1)
		PSTF_Note(string.format('tbc_ally_turn: neutral EA %d', ea))
		if ea <= 30 or ea >= 200 then return fail('the neutral thug is not neutral (EA ' .. ea .. ')') end
		PSTF_MakeEnemy(H)
		PSTF_EvalAs(N, 'Attack([ENEMY])')  -- nearest creature of EA ENEMY: the hostile thug
		return
	end
	if f < 4 then return end
	if f > 12000 then return fail('timeout in phase ' .. phase .. ', round ' .. tostring(recRound)) end
	if f % 300 == 0 then
		PSTF_SetHp(H, 1200, 1200) PSTF_SetHp(N, 1200, 1200)
		for i = 0, 8 do
			local p = PSTF_PartyId(i)
			if p ~= -1 then PSTF_SetHp(p, 600, 600) end
		end
	end
	local cur, round = PSTF_TbcCurrent()
	if cur == -1 then
		if started then return fail('the fight ended in phase ' .. phase) end
		return
	end
	started = true
	local ids = set()
	if has(ids, N) and #ids > 1 then
		return fail('neutral ' .. string.format('%X', N) .. ' acts together with the others ' .. PSTF_Swarm())
	end
	if phase == 'setup' then
		if PSTF_Side(N, 1) == 0 then return end  -- the neutral joins after the first scan sometimes
		phase = 'through'
		setupInitiatives(phase)
		rSet = round
		return
	end
	-- the neutral's own side must stay the party's while we test it
	local side, _, _, ea = PSTF_Side(N, 1)
	if side ~= 1 or ea <= 30 or ea >= 200 then
		return fail(string.format('the neutral is no longer a neutral ally (side %d, EA %d)', side, ea))
	end
	if round > rSet and not recRound then recRound, seq, skipCur = round, {}, prevCur end
	if recRound then
		if round > recRound then
			local bad = expect()
			if bad then return fail(bad) end
			if phase == 'through' then
				phase = 'before'
				seq, playersTogether = {}, 0
				setupInitiatives(phase)
				rSet, recRound, skipCur = round, nil, nil
				prevCur = cur
				return
			end
			note('ok')
			pstfTestTick = nil
			return
		end
		if round == recRound then
			if skipCur and cur == skipCur then
				prevCur = cur
				if f % 5 == 0 then PSTF_EndTurn() end
				return
			end
			skipCur = nil
			if #seq == 0 or seq[#seq] ~= cur then seq[#seq + 1] = cur end
			if has(ids, p1) and has(ids, p2) then playersTogether = playersTogether + 1 end
		end
	end
	prevCur = cur
	if f % 5 == 0 then PSTF_EndTurn() end
end
