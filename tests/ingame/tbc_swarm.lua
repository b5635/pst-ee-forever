-- SPDX-License-Identifier: GPL-2.0-or-later
-- Swarms ([tbc] swarm; swarm.h, director.h FormSwarm), Hive save 000000126, party AI on: cranium rats and a rat with
-- spells (SPELRAT, also called "Cranium Rat") appear by the Nameless One. Every tick:
--   1. who acts together are neighbours in the turn order, all plain rats, at most swarm_max, never the caster;
--   2. a swarm is as large as it can be: no plain rat that still waits stands right behind it (unless it is full);
--   3. nobody gets two turns in one round, and nobody else of the foes moves meanwhile;
--   4. at least once two of a swarm walk in the same tick (that is the point of it);
--   5. the last phase, swarm = 0 (the toggle check): one at a time again.
-- The rats' HP go up once the fight runs (the kind is given as a creature joins), so that the pack lasts.
--   tools\itest.ps1 -Save 000000126 -Lua tests\ingame\tbc_swarm.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_swarm: ok|TEST FAIL' -Timeout 500
-- Prefix `pstfSwarm = {cre = 'ZOMBIE', n = 6, caster = false}` for another creature.
local O = pstfSwarm or {}
local CRE, N, MAX = O.cre or 'RAT', O.n or 8, 4
local f, phase, lastSet, sets, big, both = 0, 'spawn', '', 0, 0, 0
local pos, acted, rats, mage, order0, t0 = {}, {}, {}, -1, nil, 0
local singles, offRound, spawnAt = 0, nil, {}
local function note(t) PSTF_Note('tbc_swarm: ' .. t) end
local function fail(t) PSTF_Note('TEST FAIL: tbc_swarm: ' .. t) pstfTestTick = nil end
local function hx(i) return string.format('%X', i) end
local before = {}
local function ids()
	local t = {}
	for i in string.gmatch(PSTF_ActorRefs(), '(%-?%d+),%-?%d+;') do t[tonumber(i)] = true end
	return t
end
local function acting()
	local t, s = {}, PSTF_Swarm()
	for i in string.gmatch(s, '%-?%d+') do t[#t + 1] = tonumber(i) end
	return t, s
end
local function order()
	local t = {}
	for i = 1, 40 do
		local id = PSTF_FightId(i)
		if id == -1 then break end
		t[#t + 1] = id
	end
	return t
end
local function checkSet(set, round)
	local ord, at = order(), {}
	for i, id in ipairs(ord) do at[id] = i end
	acted[round] = acted[round] or {}
	for _, id in ipairs(set) do
		if acted[round][id] then return fail(hx(id) .. ' has a second turn in round ' .. round) end
		acted[round][id] = true
	end
	if #set == 1 then return true end
	if #set > MAX then return fail(#set .. ' act at once') end
	for k, id in ipairs(set) do
		if not rats[id] then return fail(hx(id) .. ' is in a swarm: no plain ' .. CRE) end
		if k > 1 and at[id] ~= at[set[k - 1]] + 1 then return fail('a swarm with a gap in the turn order') end
	end
	local nxt = ord[at[set[#set]] + 1]
	if #set < MAX and nxt and rats[nxt] and not acted[round][nxt] and spawnAt[nxt] ~= round then
		local x, y = PSTF_SpritePos(set[1], 1)
		local a, b = PSTF_SpritePos(nxt, 1)
		if math.abs(a - x) < 300 and math.abs(b - y) < 200 then return fail(hx(nxt) .. ' was left out of the swarm before it') end
	end
	sets = sets + 1
	if #set > big then big = #set end
	note(string.format('round %d: %d act together, slots %d-%d of %d', round, #set, at[set[1]], at[set[#set]], #ord))
	return true
end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		before = ids()
		PSTF_Swarm(1, MAX)
		local x, y = PSTF_SpritePos(PSTF_PartyId(0), 1)
		for i = 1, N + (O.caster == false and 0 or 1) do
			local a = i / (N + 1) * 6.283
			local cre = i > N and 'SPELRAT' or CRE
			PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("%s",[%d.%d],0)', cre, math.floor(x + 170 * math.cos(a)), math.floor(y + 120 * math.sin(a))))
		end
		return
	end
	if f < 4 then return end
	if f > 14000 then return fail('timeout in phase ' .. phase) end
	if f < 400 and f % 5 == 0 then
		for id in pairs(ids()) do
			if not before[id] and not rats[id] and id ~= mage then
				if id == PSTF_FindActor('Spell_Rat') then mage = id else rats[id] = true end
				if O.foe then PSTF_EvalAs(id, 'Enemy()') end
			end
		end
	end
	local cur, round = PSTF_TbcCurrent()
	if cur == -1 then
		if phase ~= 'spawn' then return fail('the fight ended in phase ' .. phase) end
		return
	end
	if phase == 'spawn' then phase = 'on' t0 = f end
	if f % 10 == 0 then
		for i = 0, 7 do local p = PSTF_PartyId(i) if p ~= -1 then PSTF_SetHp(p, 300, 300) end end
		if f > t0 + 20 then
			for id in pairs(rats) do PSTF_SetHp(id, 200, 200) end
			if mage ~= -1 then PSTF_SetHp(mage, 200, 200) end
		end
	end
	local set, s = acting()
	local inSet = {}
	for _, id in ipairs(set) do inSet[id] = true end
	-- a new set: nobody of it acted a tick ago
	local fresh = true
	for _, id in ipairs(set) do if string.find(',' .. lastSet .. ',', ',' .. id .. ',', 1, true) then fresh = false end end
	if s ~= lastSet then
		if fresh then
			pos = {}
			if not checkSet(set, round) then return end
			if phase == 'off' and round > offRound then
				if #set > 1 then return fail('swarm = 0 and ' .. #set .. ' act at once') end
				singles = singles + 1
			end
		elseif #set > 1 and #set > select(2, string.gsub(lastSet, ',', ',')) + 1 then
			return fail('a swarm grew while it acted')
		end
		lastSet = s
	end
	local moving = 0
	for id in pairs(rats) do
		local x, y, _, _, _, walking = PSTF_SpritePos(id, 1)
		local p = pos[id]
		if p and x and (x ~= p[1] or y ~= p[2]) then
			if inSet[id] then moving = moving + 1
			elseif math.abs(x - p[1]) + math.abs(y - p[2]) > 6 then return fail(hx(id) .. ' moved outside its turn') end
		end
		if x and (inSet[id] or not p) then pos[id] = {x, y} end
	end
	if moving > 1 then both = both + 1 end
	if phase == 'on' and round >= 5 then
		if sets < 2 then return fail('only ' .. sets .. ' swarm(s) in 4 rounds') end
		if both < 5 then return fail('never two of a swarm walking at once (' .. both .. ' ticks)') end
		local _, _, _, n, turns, largest = PSTF_Swarm()
		note(string.format('4 rounds, %d ticks: %d swarms, largest %d, %d ticks with two or more walking; probe %d/%d/%d', f - t0, sets, big, both, n, turns, largest))
		PSTF_Swarm(0)
		phase, offRound, t0 = 'off', round, f
	end
	if phase == 'off' and round >= offRound + 3 then
		if singles < 10 then return fail('too few turns seen with swarm = 0: ' .. singles) end
		note(string.format('swarm = 0: %d turns in about 2 rounds, %d ticks, one at a time', singles, f - t0))
		note('ok')
		pstfTestTick = nil
	end
end
