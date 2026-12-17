-- SPDX-License-Identifier: GPL-2.0-or-later
-- Cranium rats walk over each other and nobody else does ([tbc] rat_pass; tbc_module.cpp PassesRats, CutAtFeet, StepOff).
-- 12 rats behind one another (200 HP, so the pack stays a pack) in the Rat Warrens (save 000700077) against 3 of the party, party AI on, 5 rounds.
-- Fails when: no way went over another rat; a rat stood on another at the end of a turn; a rat and one of the party (or two of
-- the party) ever stood in each other; a rat's turn ended in reach of a foe without an attack.
-- Prefix `pstfRatOff = true`: the toggle check, it must fail with "no way went over".  `pstfRatSwarm = 1`: in swarms.
--   tools\itest.ps1 -Save 000700077 -Lua tests\ingame\tbc_ratpass.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_ratpass: ok|TEST FAIL' -Timeout 600
local f, done, bad, acted, turnsN, cut = 0, false, {}, {}, 0, 0
local ROUNDS = 5
local JUMP = {{1350,2430},{1400,2480},{1390,2380}}
local RATS = {{1250,2420},{1270,2460},{1240,2450},{1220,2480},{1200,2470},{1130,2400},{1170,2360},{1210,2330},
	{1130,2470},{1170,2430},{1210,2400},{1240,2370}}
local prev = {}
local ticks = {}  -- of the turn; one that stood up from a knock-down has no action and ends at once
local function note(t) PSTF_Note('tbc_ratpass: ' .. t) end
local function party() local t = {} for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then t[#t + 1] = p end end return t end
local function cells(a, b)
	local x, y = PSTF_SpritePos(a, 1)
	local u, v = PSTF_SpritePos(b, 1)
	if not x or not u then return 99 end
	return math.max(math.abs(math.floor(x / 16) - math.floor(u / 16)), math.abs(math.floor(y / 12) - math.floor(v / 12)))
end
local function rats()
	local t = {}
	for i = 0, 40 do
		local id = PSTF_FightId(i)
		if id and id ~= -1 then
			local _, _, _, _, r = PSTF_RatPass(-1, id)
			if r == 1 then t[#t + 1] = id end
		end
	end
	return t
end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		PSTF_Swarm(pstfRatSwarm or 0, 4)
		for i, p in ipairs(party()) do
			if JUMP[i] then PSTF_EvalAs(p, string.format('JumpToPoint([%d.%d])', JUMP[i][1], JUMP[i][2]), 1) end
		end
	end
	if f == 30 then
		for _, o in ipairs(RATS) do PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("RAT",[%d.%d],0)', o[1], o[2])) end
	end
	if f % 10 == 0 then for _, p in ipairs(party()) do PSTF_SetHp(p, 300, 300) end end
	if f > 16000 then pstfTestTick = nil return PSTF_Note('TEST FAIL: tbc_ratpass: timeout') end
	local cur, round = PSTF_TbcCurrent()
	if cur == -1 and turnsN == 0 then return end
	if pstfRatOff then PSTF_RatPass(0) end
	local act = {}
	for i in string.gmatch(PSTF_Swarm(), '%-?%d+') do act[tonumber(i)] = true end
	local R = rats()
	if f % 5 == 0 then for _, r in ipairs(R) do PSTF_SetHp(r, 200, 200) end end
	-- a rat's turn is over
	for id in pairs(prev) do
		if not act[id] then
			turnsN = turnsN + 1
			local over, near, x, y = nil, 99, PSTF_SpritePos(id, 1)
			for _, r in ipairs(R) do if r ~= id and not act[r] and cells(id, r) < 2 then over = r end end
			for _, p in ipairs(party()) do near = math.min(near, cells(id, p)) end
			if x then note(string.format('%X ends at %d,%d, %d cells from the party%s%s', id, x, y, near, acted[id] and ', attacked' or '',
				over and string.format(', ON %X', over) or '')) end
			if over and x then bad[#bad + 1] = string.format('%X stands on %X', id, over) end
			if x and near <= 2 and not acted[id] and (ticks[id] or 0) > 10 then bad[#bad + 1] = string.format('%X stood beside a foe and did not attack', id) end
			acted[id], ticks[id] = nil, nil
		end
	end
	prev = {}
	local mine = {}
	for _, p in ipairs(party()) do mine[p] = true end
	for id in pairs(act) do if not mine[id] then
		prev[id] = true
		ticks[id] = (ticks[id] or 0) + 1
		local a = PSTF_Action(id, 1)
		if a == 3 or a == 105 or a == 134 then
			acted[id] = true
		end
		for _, p in ipairs(party()) do if cells(id, p) < 2 then bad[#bad + 1] = string.format('%X stands in party member %X', id, p) end end
	end end
	if #bad > 0 and not done then done = true for _, b in ipairs(bad) do note('BAD ' .. b) end end
	if round >= ROUNDS + 1 or cur == -1 then
		pstfTestTick = nil
		local on, over, offs, stacked = PSTF_RatPass()
		local _, spots, early = PSTF_AttackSpots()
		local n = 0
		for _, r in ipairs(R) do for _, p in ipairs(party()) do if cells(r, p) <= 3 then n = n + 1 break end end end
		note(string.format('%d rat turns; rat_pass %d: %d ways over others, %d had to get off one, %d turns ended on one; %d spots chosen, %d stopped early in reach; %d of %d rats at the party',
			turnsN, on, over, offs, stacked, spots, early, n, #R))
		if over == 0 then return PSTF_Note('TEST FAIL: tbc_ratpass: no way went over another rat') end
		if stacked > 0 then return PSTF_Note('TEST FAIL: tbc_ratpass: ' .. stacked .. ' turns ended on another rat') end
		if #bad > 0 then return PSTF_Note('TEST FAIL: tbc_ratpass: ' .. #bad .. ' bad: ' .. bad[1]) end
		note('ok')
	end
end
