-- SPDX-License-Identifier: GPL-2.0-or-later
-- Swarm mates walking at the same time do not get in each other's way (tbc_module.cpp MatesLift, MateSpots, SmartReattack):
-- 12 cranium rats (placed, one kind: nearly every foe turn is a swarm) against 3 in the Rat Warrens, save 000700077, party
-- AI on. Prefix `pstfDogs = true` + save 000700083 = the Starved Dogs of the Alley of Dangerous Angles as they are.
-- Per foe turn: feet walked, straight feet from its start to its end, the largest way back (how far it had got from its
-- start, less where it ended), and whether it stood beside a foe at the end with its action unused.
-- Fails on: a foe that ran back 10 ft or more, or one that ended its turn beside a foe without having attacked.
--   tools\itest.ps1 -Save 000700077 -Lua tests\ingame\tbc_swarm_path.lua -Env @{PSTF_TEST_TICK='1'; PSTF_TBC_AUTOPARTY='1'} -Until 'tbc_swarm_path: ok|TEST FAIL' -Timeout 500
local f, turns, done, bad, swarmTurns, idle, back = 0, {}, 0, {}, 0, 0, 0
local ROUNDS = 4
local JUMP = pstfDogs and {{1220,2100},{1270,2050},{1170,2140},{1310,2090}} or {{1350,2430},{1400,2480},{1390,2380}}
local RATS = pstfDogs and {} or {{1060,2400},{1100,2360},{1140,2320},{1180,2290},{1090,2440},{1130,2400},{1170,2360},{1210,2330},
	{1130,2470},{1170,2430},{1210,2400},{1240,2370}}
local function note(t) PSTF_Note('tbc_swarm_path: ' .. t) end
local function party() local t = {} for i = 0, 7 do local p = PSTF_PartyId(i) if p and p ~= -1 then t[#t + 1] = p end end return t end
local function ft(x1, y1, x2, y2) return math.sqrt(((x2 - x1) / 16) ^ 2 + ((y2 - y1) / 12) ^ 2) end
local function finish(id, t)
	done = done + 1
	if t.swarm then swarmTurns = swarmTurns + 1 end
	local net = ft(t.x0, t.y0, t.x, t.y)
	local near = 99
	for _, p in ipairs(party()) do
		local x, y = PSTF_SpritePos(p, 1)
		if x then near = math.min(near, math.max(math.abs(x - t.x) / 16, math.abs(y - t.y) / 12)) end
	end
	local s = string.format('%X%s walked %.1f ft, %.1f ft from its start, back %.1f ft, nearest foe %.1f cells, action %s', id,
		t.swarm and ' (swarm)' or '', t.walked, net, t.far - net, near, t.used and 'used' or 'unused')
	note(s)
	if t.far - net >= 10 then back = back + 1 bad[#bad + 1] = s end
	if not t.used and near <= 2.2 then idle = idle + 1 bad[#bad + 1] = s end
end
function pstfTestTick()
	f = f + 1
	if f == 2 then
		PSTF_Swarm(1, 4)
		for i, p in ipairs(party()) do
			if JUMP[i] then PSTF_EvalAs(p, string.format('JumpToPoint([%d.%d])', JUMP[i][1], JUMP[i][2]), 1) end
		end
	end
	if f == 30 then
		for _, o in ipairs(RATS) do PSTF_EvalAs(PSTF_PartyId(0), string.format('CreateCreature("RAT",[%d.%d],0)', o[1], o[2])) end
	end
	if f % 10 == 0 then for _, p in ipairs(party()) do PSTF_SetHp(p, 300, 300) end end
	if f > 14000 then pstfTestTick = nil return PSTF_Note('TEST FAIL: tbc_swarm_path: timeout') end
	local cur, round, _, used = PSTF_TbcCurrent()
	if cur == -1 and done == 0 then return end
	local set, n = {}, 0
	if cur ~= -1 then for i in string.gmatch(PSTF_Swarm(), '%-?%d+') do set[tonumber(i)] = true n = n + 1 end end
	for id, t in pairs(turns) do
		if not set[id] then finish(id, t) turns[id] = nil end
	end
	local mine = {}
	for _, p in ipairs(party()) do mine[p] = true end
	for id in pairs(set) do
		local x, y = PSTF_SpritePos(id, 1)
		if x and not mine[id] then
			local t = turns[id]
			if not t then t = {x0 = x, y0 = y, x = x, y = y, walked = 0, far = 0, swarm = n > 1} turns[id] = t PSTF_SetHp(id, 60, 60) end
			t.walked = t.walked + ft(t.x, t.y, x, y)
			t.x, t.y = x, y
			t.far = math.max(t.far, ft(t.x0, t.y0, x, y))
			-- the module's probe is per creature at hand; its action shows as the attack it runs
			local a = PSTF_Action(id, 1)
			if a == 3 or a == 105 or a == 134 or (id == cur and (used == 1 or used == true)) then t.used = true end
		end
	end
	if round >= ROUNDS + 1 or cur == -1 then
		pstfTestTick = nil
		note(string.format('%d foe turns, %d in swarms: %d ran back, %d stood beside a foe with the action unused', done, swarmTurns, back, idle))
		local _, rer, ends, arr = PSTF_SmartPath()
		note(string.format('smart paths: %d re-routes, %d ended where they stood, %d arrived', rer, ends, arr))
		if swarmTurns < 4 then return PSTF_Note('TEST FAIL: tbc_swarm_path: only ' .. swarmTurns .. ' swarm turns') end
		if #bad > 0 then return PSTF_Note('TEST FAIL: tbc_swarm_path: ' .. bad[1]) end
		note('ok')
	end
end
